// nxnative.hpp: what this Mac has for a build, and the build itself. Worker threads only; outside effects
// go through recomp::Services, as in recomp_install.cpp.
#include "nxnative.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"
#include "mac_build.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <set>

namespace nxnative {
namespace fs = std::filesystem;
namespace {
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;
constexpr const wchar_t* marker = L".launchme-recomp"; // As recomp_install's: the folder is this module's.
constexpr int python_minor = 12;
constexpr uint64_t gigabyte = 1024ull * 1024 * 1024;

std::string str(const json::Value& value, std::string_view name) {
    const auto* found = value.get(name);
    return found && found->type == json::Value::Type::string && found->text.size() <= 16384 ? found->text : std::string{};
}
double number(const json::Value& value, std::string_view name, double fallback) {
    const auto* found = value.get(name);
    return found && found->type == json::Value::Type::number ? found->numeric : fallback;
}
}

namespace {
Run runner(const Run& own) {
    return own ? own : Run([](const fs::path& program, const std::vector<std::wstring>& arguments, const helper_process::Environment& environment) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        return helper_process::run(program, "/", arguments, environment, [until] { return std::chrono::steady_clock::now() > until; });
    });
}
}

std::vector<Setting> loadSettings(const fs::path& app, const Run& own) {
    auto all = parseSettings(file_io::readText(app / L"Contents" / L"Resources" / L"dm" / L"launcher.json", 2 * 1024 * 1024));
    const auto domain = mac_build::property(app, "CFBundleIdentifier");
    if (all.empty() || domain.empty()) return {};
    applyChoices(all, runner(own)("/usr/bin/defaults", {L"export", wideLenient(domain), L"-"}, {}).output);
    return all;
}
bool saveSettings(const fs::path& app, const std::vector<Setting>& all, const Run& own) {
    const auto domain = mac_build::property(app, "CFBundleIdentifier");
    if (domain.empty() || domain.starts_with('-')) return false;
    const auto run = runner(own);
    auto before = all; // As kept now: only what changed is written.
    for (auto& one : before) one.value = one.fallback;
    applyChoices(before, run("/usr/bin/defaults", {L"export", wideLenient(domain), L"-"}, {}).output);
    bool good = true;
    for (size_t i = 0; i < all.size(); ++i) {
        const auto& one = all[i];
        if (one.value == before[i].value) continue;
        const auto key = L"launcher." + wideLenient(one.env);
        good &= (one.value == one.fallback ? run("/usr/bin/defaults", {L"delete", wideLenient(domain), key}, {}) : run("/usr/bin/defaults", {L"write", wideLenient(domain), key, L"-string", wideLenient(one.value)}, {})).ok;
    }
    return good;
}

Machine inspect(const Run& own) {
    Machine machine;
    machine.known = true;
#ifdef __APPLE__
    const Run run = runner(own);
    const auto answer = [&](const fs::path& program, const std::vector<std::wstring>& arguments, const helper_process::Environment& environment = {}) {
        const auto result = run(program, arguments, environment);
        return result.ok ? std::string(ascii_text::trim(result.output)) : std::string{};
    };
    machine.apple_silicon = answer("/usr/sbin/sysctl", {L"-n", L"hw.optional.arm64"}) == "1";
    machine.system = answer("/usr/bin/sw_vers", {L"-productVersion"});
    // Every Xcode in Applications, whichever is selected: the build names its own with DEVELOPER_DIR.
    std::error_code ec;
    for (fs::directory_iterator it("/Applications", ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (!name.starts_with("Xcode") || !name.ends_with(".app")) continue;
        const auto version = mac_build::property(it->path(), "CFBundleShortVersionString");
        int major = 0, minor = 0;
        std::sscanf(version.c_str(), "%d.%d", &major, &minor);
        if (!version.empty() && (machine.xcode_version.empty() || !atLeast(machine.xcode_version, major, minor))) { machine.xcode_version = version; machine.xcode = it->path() / "Contents" / "Developer"; }
    }
    if (!machine.xcode.empty()) machine.metal = !answer("/usr/bin/xcrun", {L"metal", L"--version"}, {{L"DEVELOPER_DIR", machine.xcode.wstring()}}).empty();
    for (const auto* file : {"/opt/homebrew/bin/brew", "/usr/local/bin/brew"}) if (machine.brew.empty() && file_io::isFile(file)) machine.brew = file;
    for (const auto& [program, package] : {std::pair{"xcodegen", "xcodegen"}, {"zstd", "zstd"}, {"glslang", "glslang"}})
        if (!file_io::isFile(fs::path("/opt/homebrew/bin") / program) && !file_io::isFile(fs::path("/usr/local/bin") / program)) machine.packages.emplace_back(package);
    std::vector<fs::path> pythons;
    for (const auto* folder : {"/opt/homebrew/bin", "/usr/local/bin", "/Library/Frameworks/Python.framework/Versions/Current/bin"})
        for (const auto* name : {"python3", "python3.14", "python3.13", "python3.12"}) pythons.push_back(fs::path(folder) / name);
    for (const auto& python : pythons) {
        if (!fs::exists(python, ec)) continue;
        const auto said = answer(python, {L"-I", L"-c", L"import sys,platform;print('%d.%d'%sys.version_info[:2],platform.machine())"});
        if (said.ends_with(" arm64") && atLeast(said, 3, python_minor)) { machine.python = python; break; }
    }
    if (machine.python.empty()) machine.packages.emplace_back("python@3.13");
#else
    (void)own;
#endif
    return machine;
}

// ---- A build ------------------------------------------------------------------------------------

bool Follow::line(std::string_view text) {
    text = ascii_text::trim(text);
    if (!text.starts_with('{')) return false;
    const auto event = json::parse(text, 256 * 1024);
    if (!event) return false;
    const auto kind = str(*event, "ev");
    const auto stageOf = [&] {
        if (const int k = static_cast<int>(number(*event, "k", 0)); k > 0) stage = k;
        if (const int n = static_cast<int>(number(*event, "n", 0)); n > 0) stages = n;
        if (auto value = str(*event, "name"); !value.empty()) name = std::move(value);
    };
    if (kind == "stage" || kind == "step") { stageOf(); step = str(*event, "step"); note.clear(); share = eta = -1; return true; }
    if (kind == "progress") {
        stageOf(); step = str(*event, "step"); note = str(*event, "note");
        share = number(*event, "frac", -1); eta = number(*event, "eta", -1);
        return true;
    }
    if (kind == "game") { icon = str(*event, "icon"); version = str(*event, "version"); return false; }
    if (kind == "say") { const auto message = str(*event, "msg"); if (message.starts_with("[RED] ")) error = message.substr(6); }
    return false;
}
recomp::Progress Follow::progress() const {
    recomp::Progress out;
    out.phase = recomp::Phase::prepare;
    if (share >= 0) { out.total = 1000; out.done = static_cast<uint64_t>(std::clamp(share, 0.0, 1.0) * 1000); }
    std::string text = stages > 0 ? std::to_string(stage) + "/" + std::to_string(stages) : std::string{};
    for (const auto* part : {&name, &step}) if (!part->empty() && (part != &step || step != name)) text += (text.empty() ? "" : "  \xC2\xB7  ") + *part;
    if (eta >= 0) text += "  \xC2\xB7  ~" + (eta >= 90 ? std::to_string(static_cast<int>(std::ceil(eta / 60))) + " min" : std::to_string(static_cast<int>(eta)) + " s");
    out.text = wideLenient(text).substr(0, 200);
    return out;
}

namespace {
std::wstring titleIdOf(std::string_view id) { // "nx-0100…" → "0100…", as nxnative writes it.
    auto text = wideLenient(id.substr(3));
    for (auto& c : text) if (c >= L'a' && c <= L'f') c = static_cast<wchar_t>(c - 32);
    return text;
}
// Programs an application started from Finder does not have on its PATH.
helper_process::Environment toolsEnvironment(const Machine& machine, const fs::path& python) {
    helper_process::Environment environment;
    std::wstring path = python.empty() ? L"" : python.parent_path().wstring() + L":";
    if (!machine.brew.empty()) path += machine.brew.parent_path().wstring() + L":";
    environment.emplace_back(L"PATH", path + L"/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin");
    if (!machine.xcode.empty()) environment.emplace_back(L"DEVELOPER_DIR", machine.xcode.wstring());
    environment.emplace_back(L"PYTHONUNBUFFERED", L"1");
    environment.emplace_back(L"HOMEBREW_NO_AUTO_UPDATE", L"1");
    environment.emplace_back(L"HOMEBREW_NO_ENV_HINTS", L"1");
    return environment;
}
std::wstring bundleName(const recomp::App& app) { // As a file: no separators, nothing hidden.
    std::wstring name;
    for (const wchar_t c : app.title()) name += c < 32 || c == L'/' || c == L':' || c == L'\\' ? L' ' : c;
    while (!name.empty() && (name.front() == L'.' || name.front() == L' ')) name.erase(0, 1);
    while (!name.empty() && name.back() == L' ') name.pop_back();
    return (name.empty() ? wideLenient(app.id) : name.substr(0, 100)) + L".app";
}
uint64_t bytesOf(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_directory(path, ec)) { const auto size = fs::file_size(path, ec); return ec ? 0 : size; }
    uint64_t total = 0;
    for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (it->is_regular_file(one)) if (const auto size = it->file_size(one); !one) total += size;
    }
    return total;
}
std::wstring lastWords(const std::vector<std::string>& lines) {
    std::wstring out;
    for (size_t i = lines.size() > 3 ? lines.size() - 3 : 0; i < lines.size(); ++i) out += (out.empty() ? L"" : L"\n") + wideLenient(lines[i]).substr(0, 300);
    return out;
}
// One folder with links to the player's files: nothing of theirs is copied, moved or written beside.
// Of a folder only what is this game's, or does not say whose it is.
bool gather(const std::map<std::string, fs::path>& inputs, const std::wstring& title, const fs::path& folder) {
    std::error_code ec;
    fs::remove_all(folder, ec);
    fs::create_directories(folder, ec);
    if (ec) return false;
    std::set<std::wstring> names;
    std::set<fs::path> known;
    const auto wanted = utf8Lenient(title);
    const auto link = [&](const fs::path& file) {
        if (!known.insert(file.lexically_normal()).second) return true; // Given twice.
        auto name = file.filename().wstring();
        for (int n = 2; !names.insert(name).second; ++n) name = file.stem().wstring() + L" (" + std::to_wstring(n) + L")" + file.extension().wstring();
        fs::create_symlink(file, folder / name, ec);
        return !ec;
    };
    for (const char* id : {"game", "update", "dlc"}) {
        const auto given = inputs.find(id);
        if (given == inputs.end() || given->second.empty()) continue;
        if (!fs::is_directory(given->second, ec)) { if (!link(given->second)) return false; continue; }
        for (const auto& file : gameFiles(given->second)) {
            const auto ids = titleIds(file);
            if (!ids.empty() && std::none_of(ids.begin(), ids.end(), [&](const auto& one) { return sameGame(one, wanted); })) continue;
            if (!link(file)) return false;
        }
    }
    return !names.empty();
}
}

Plan plan(const recomp::Request& request, const Machine& machine, const fs::path& scripts, const fs::path& python, const fs::path& source, const fs::path& work, const fs::path& app) {
    Plan plan;
    plan.arguments = {(scripts / L"scripts" / L"build_ipa_from_nsp.py").wstring(), source.wstring(), L"--platform", L"mac-app", L"--progress", L"json",
                      L"--work-dir", work.wstring(), L"-o", app.wstring()};
    if (const auto keys = request.inputs.find("keys"); keys != request.inputs.end() && !keys->second.empty()) { plan.arguments.push_back(L"-k"); plan.arguments.push_back(keys->second.wstring()); }
    if (request.app.id.starts_with("nx-")) { plan.arguments.push_back(L"--expect-title-id"); plan.arguments.push_back(titleIdOf(request.app.id)); }
    if (request.options.contains("fast")) plan.arguments.push_back(L"--no-prebake");
    plan.environment = toolsEnvironment(machine, python);
    return plan;
}

recomp::Outcome build(const recomp::Request& request, const recomp::Services& services) { return build(request, services, inspect()); }

recomp::Outcome build(const recomp::Request& request, const recomp::Services& services, const Machine& before) {
    using recomp::Error;
    using recomp::Phase;
    recomp::Outcome outcome;
    auto machine = before;
    const auto cancelled = [&] { return services.cancelled && services.cancelled(); };
    const auto report = [&](recomp::Progress progress) { if (services.progress) services.progress(progress); };
    const auto fail = [&](Error error, std::wstring detail = {}) { outcome.error = cancelled() ? Error::cancelled : error; outcome.detail = std::move(detail); return outcome; };
    const auto& app = request.app;
    if (request.previous) outcome.game = *request.previous;
    if (!recomp::validId(app.id) || !request.root.is_absolute()) return fail(Error::storage);
    if (!able(machine)) return fail(Error::needs);
    const auto manifest = recomp::parseManifest(app.mac.manifest, recomp::System::mac);
    if (!manifest || !recomp::complete(*manifest, request.inputs)) { outcome.input = "game"; return fail(Error::input); }
    std::error_code ec;
    const auto folder = request.previous && !request.previous->foreign ? request.previous->folder : request.root / wideLenient(app.id);
    if (fs::exists(folder, ec) && !fs::is_empty(folder, ec) && file_io::readText(folder / marker, 256) != app.id) return fail(Error::storage); // Someone else's.
    fs::create_directories(folder, ec);
    if (ec || !atomic_file::write(folder / marker, app.id)) return fail(Error::storage);
    for (const auto& input : manifest->inputs) if (const auto given = request.inputs.find(input.id); given != request.inputs.end() && !given->second.empty())
        if (const auto checked = recomp::checkInput(input, given->second, cancelled); !checked.usable()) { outcome.input = input.id; return fail(Error::input, wideLenient(checked.found)); }
    const auto game = request.inputs.at("game");
    const auto work = folder / L"build", source = folder / L"source";
    const auto parts = [&](const char* id) { const auto given = request.inputs.find(id); return given == request.inputs.end() || given->second.empty() ? uint64_t{0} : bytesOf(given->second); };
    const auto left = [&]() -> std::optional<uint64_t> {
        if (services.free_space) return services.free_space(folder);
        const auto space = fs::space(folder, ec);
        return ec ? std::nullopt : std::optional<uint64_t>(space.available);
    }();
    if (left && !fs::exists(work, ec) && *left < (parts("game") + parts("update") + parts("dlc")) * 2 + 10 * gigabyte) return fail(Error::space);
    ec.clear();

    // nxnative itself: the newest release's sources; without a network the one at hand.
    const auto home = request.config / L"nxnative";
    const auto script = [](const fs::path& scripts) { return file_io::isFile(scripts / L"scripts" / L"build_ipa_from_nsp.py"); };
    fs::path scripts;
    std::string tag;
    report({Phase::download, 0, 0, false, {}});
    if (services.fetch) {
        const auto reply = services.fetch(L"https://api.github.com/repos/" + wideLenient(repository) + L"/releases/latest");
        if (reply.status == 200) if (const auto release = json::parse(std::string_view(reinterpret_cast<const char*>(reply.body.data()), reply.body.size()), 16 * 1024 * 1024)) tag = str(*release, "tag_name");
        if (tag.size() > 80 || !recomp::validId(tag)) tag.clear();
    }
    if (cancelled()) return fail(Error::cancelled);
    if (!tag.empty() && !script(home / (L"engine-" + wideLenient(tag)))) {
        const auto archive = home / (wideLenient(tag) + L".tar.gz"), unpacked = home / L"engine.new";
        fs::create_directories(home, ec);
        fs::remove_all(unpacked, ec);
        if (services.download(L"https://codeload.github.com/" + wideLenient(repository) + L"/tar.gz/refs/tags/" + wideLenient(tag), archive, [&](uint64_t done) { report({Phase::download, done, 0, true, {}}); })) {
            report({Phase::unpack, 0, 0, false, {}});
            fs::create_directories(unpacked, ec);
            if (services.unpack && services.unpack(archive, unpacked)) if (const auto root = recomp::releaseRoot(unpacked); script(root)) {
                fs::remove_all(home / (L"engine-" + wideLenient(tag)), ec);
                fs::rename(root, home / (L"engine-" + wideLenient(tag)), ec);
            }
        }
        fs::remove(archive, ec); fs::remove_all(unpacked, ec);
        if (cancelled()) return fail(Error::cancelled);
    }
    if (!tag.empty() && script(home / (L"engine-" + wideLenient(tag)))) scripts = home / (L"engine-" + wideLenient(tag));
    std::vector<fs::path> older;
    for (fs::directory_iterator it(home, ec), end; !ec && it != end; it.increment(ec)) if (it->path().filename().wstring().starts_with(L"engine-") && it->path() != scripts && script(it->path())) older.push_back(it->path());
    std::sort(older.begin(), older.end());
    if (scripts.empty()) { if (older.empty()) return fail(Error::network); scripts = older.back(); tag = utf8Lenient(scripts.filename().wstring()).substr(7); }
    else for (const auto& old : older) fs::remove_all(old, ec);

    // The tools: Homebrew's, Python packages in an environment of their own, Xcode's Metal compiler.
    std::vector<std::string> lines;
    const auto tool = [&](const fs::path& program, const std::vector<std::wstring>& arguments, const wchar_t* text, const helper_process::Environment& environment) {
        lines.clear();
        report({Phase::files, 0, 0, false, text});
        return services.run(program, home, arguments, environment, [&](std::string_view line) {
            line = ascii_text::trim(line);
            if (!line.empty()) { lines.emplace_back(line); if (lines.size() > 40) lines.erase(lines.begin()); }
        }).ok;
    };
    if (!machine.packages.empty()) {
        std::vector<std::wstring> arguments{L"install", L"--formula"};
        for (const auto& package : machine.packages) arguments.push_back(wideLenient(package));
        if (!tool(machine.brew, arguments, L"Homebrew", toolsEnvironment(machine, {}))) return fail(Error::prepare, lastWords(lines));
        if (machine.python.empty()) machine.python = machine.brew.parent_path() / "python3.13";
    }
    if (!machine.metal && !tool("/usr/bin/xcodebuild", {L"-downloadComponent", L"MetalToolchain"}, L"Metal Toolchain", toolsEnvironment(machine, {}))) return fail(Error::prepare, lastWords(lines));
    const auto python = home / L"python" / L"bin" / L"python3";
    constexpr std::string_view wanted = "lz4 capstone>=5,<6 fonttools nsz zbic backports.zstd";
    if (file_io::readText(home / L"python" / L"launchme.txt", 256) != wanted || !fs::exists(python, ec)) {
        fs::remove_all(home / L"python", ec);
        if (!tool(machine.python, {L"-m", L"venv", (home / L"python").wstring()}, L"Python", toolsEnvironment(machine, {})) ||
            !tool(python, {L"-m", L"pip", L"install", L"--disable-pip-version-check", L"--no-input", L"lz4", L"capstone>=5,<6", L"fonttools", L"nsz", L"zbic", L"backports.zstd; python_version < '3.14'"}, L"Python", toolsEnvironment(machine, python)))
            return fail(Error::prepare, lastWords(lines));
        atomic_file::write(home / L"python" / L"launchme.txt", wanted);
    }

    // The build. Its folder stays after a failure: the next attempt goes on from there.
    const bool single = dump(game) || ascii_text::lower(utf8Lenient(game.extension().wstring())) == ".nup";
    if (!single && !gather(request.inputs, titleIdOf(app.id), source)) return fail(Error::storage);
    const auto name = bundleName(app);
    const auto fresh = folder / L"new" / name;
    fs::remove_all(folder / L"new", ec);
    fs::create_directories(folder / L"new", ec);
    const auto steps = plan(request, machine, scripts, python, single ? game : source, work, fresh);
    Follow follow;
    lines.clear();
    report({Phase::prepare, 0, 0, false, {}});
    const auto result = services.run(python, scripts, steps.arguments, steps.environment, [&](std::string_view line) {
        if (follow.line(line)) { report(follow.progress()); return; }
        line = ascii_text::trim(line);
        if (!line.empty() && !line.starts_with('{')) { lines.emplace_back(line); if (lines.size() > 40) lines.erase(lines.begin()); } // The error stream.
    });
    fs::remove_all(source, ec);
    if (cancelled() || !result.ok) { fs::remove_all(folder / L"new", ec); return fail(Error::prepare, follow.error.empty() ? lastWords(lines) : wideLenient(follow.error).substr(0, 600)); }
    if (mac_build::programOf(fresh).empty()) { fs::remove_all(folder / L"new", ec); return fail(Error::program); }

    // The new application in the old one's place.
    report({Phase::finish, 0, 0, false, {}});
    if (const fs::path icon(wideLenient(follow.icon)); icon.is_absolute()) fs::copy_file(icon, folder / L"icon.jpg", fs::copy_options::overwrite_existing, ec);
    const auto place = folder / name, old = folder / L"old.app";
    ec.clear();
    fs::remove_all(old, ec);
    if (fs::exists(place, ec)) { fs::rename(place, old, ec); if (ec) return fail(Error::storage); }
    fs::rename(fresh, place, ec);
    if (ec) { std::error_code back; fs::rename(old, place, back); return fail(Error::storage); }
    fs::remove_all(old, ec); fs::remove_all(folder / L"new", ec);
    if (!request.options.contains("keep")) fs::remove_all(work, ec);

    auto& done = outcome.game;
    const auto library = done.library; // Its entry in Moje gry stays the same one.
    done = {};
    done.library = library;
    done.id = app.id; done.name = app.title(); done.version = follow.version.empty() ? app.version : follow.version; done.tag = tag;
    done.system = recomp::System::mac; done.folder = folder; done.program = mac_build::programOf(place);
    done.environment = {{L"DM_LAUNCHER", L"0"}}; // Straight to the game; its settings window has a button of its own.
    done.inputs = request.inputs; done.options = request.options; done.files = {utf8Lenient(name)};
    done.manifest = app.mac.manifest;
    done.installed_at = services.now ? services.now() : unix_time::now();
    done.ready = true;
    return outcome;
}
}
