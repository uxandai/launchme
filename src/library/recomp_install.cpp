#include "recomp_install.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"
#include "../platform/zip_archive.hpp"
#include "drm_free.hpp"
#include "mac_build.hpp"
#include "nxnative.hpp"
#include "recomp_media.hpp"
#include "unpack.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <thread>

namespace recomp {
namespace fs = std::filesystem;
namespace {
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;
constexpr const wchar_t* marker = L".launchme-recomp"; // Names the port in the folder this module made.
constexpr size_t max_archive = static_cast<size_t>(16ull * 1024 * 1024 * 1024);

std::string extensionOf(const fs::path& path) {
    auto extension = ascii_text::lower(utf8Lenient(path.extension().wstring()));
    return extension.empty() ? extension : extension.substr(1);
}
std::string relativeName(const fs::path& path, const fs::path& base) { return utf8Lenient(path.lexically_relative(base).generic_wstring()); }
fs::path pathOf(std::string_view text) { return fs::path(wideLenient(text)); }

// Regular files below `folder`; nullopt when something in it points outside (a link) or cannot be read.
std::optional<std::vector<std::string>> filesOf(const fs::path& folder) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, ec), end; it != end; it.increment(ec)) {
        if (ec) return {};
        const auto status = it->symlink_status(ec);
        if (ec) return {};
        if (fs::is_symlink(status)) {
            const auto target = fs::read_symlink(it->path(), ec);
            const auto resolved = (it->path().parent_path() / target).lexically_normal().lexically_relative(folder.lexically_normal());
            if (ec || target.is_absolute() || resolved.empty() || *resolved.begin() == "..") return {};
            it.disable_recursion_pending();
            out.push_back(relativeName(it->path(), folder));
        } else if (fs::is_regular_file(status)) out.push_back(relativeName(it->path(), folder));
        else if (!fs::is_directory(status)) return {};
    }
    if (ec) return {};
    std::sort(out.begin(), out.end());
    return out;
}

bool move(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::rename(from, to, ec);
    return !ec;
}

bool copyInto(const fs::path& from, const fs::path& to, const std::function<bool()>& cancelled) {
    std::error_code ec;
    if (fs::equivalent(from, to, ec)) return true;
    ec.clear();
    if (fs::is_directory(from, ec)) {
        fs::create_directories(to, ec);
        for (fs::directory_iterator it(from, ec), end; it != end; it.increment(ec)) {
            if (ec || (cancelled && cancelled()) || !copyInto(it->path(), to / it->path().filename(), cancelled)) return false;
        }
        return !ec;
    }
    fs::create_directories(to.parent_path(), ec);
    auto incoming = to; incoming += L".copy";
    {
        std::ifstream input(from, std::ios::binary);
        std::ofstream output(incoming, std::ios::binary | std::ios::trunc);
        std::vector<char> buffer(4 << 20);
        while (input && output) {
            if (cancelled && cancelled()) { output.close(); fs::remove(incoming, ec); return false; }
            input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            output.write(buffer.data(), input.gcount());
        }
        if (!input.eof() || !output.flush()) { output.close(); fs::remove(incoming, ec); return false; }
    }
    return atomic_file::replace(incoming, to);
}

// A setup program rather than the game itself.
bool setupProgram(std::string_view file) {
    const auto name = ascii_text::lower(file);
    return name.ends_with(".msi") || (name.ends_with(".exe") && (name.find("setup") != name.npos || name.find("installer") != name.npos));
}
bool archiveName(const std::string& name) {
    const auto lower = ascii_text::lower(name);
    for (const char* end : {".zip", ".dmg", ".7z", ".rar", ".tar", ".tar.gz", ".tgz", ".tar.xz", ".txz", ".tar.zst", ".tar.bz2"}) if (lower.ends_with(end)) return true;
    return false;
}

json::Value textOf(std::wstring_view text) { return json::string(utf8Lenient(text)); }
json::Value pathText(const fs::path& path) { return json::string(utf8Lenient(path.wstring())); }
std::string str(const json::Value& value, std::string_view name) { const auto* found = value.get(name); return found ? found->stringOr() : std::string{}; }
std::wstring wstr(const json::Value& value, std::string_view name) { return wideLenient(str(value, name)); }

std::wstring lastWords(const std::vector<std::string>& lines) {
    std::wstring out;
    for (size_t i = lines.size() > 3 ? lines.size() - 3 : 0; i < lines.size(); ++i) out += (out.empty() ? L"" : L"\n") + wideLenient(lines[i]).substr(0, 300);
    return out;
}

helper_process::Environment environmentOf(const Command& command, const Context& context) {
    helper_process::Environment out{{L"RECOMPLAUNCHER", L"1"}, {L"RECOMPLAUNCHER_DATA", context.data().wstring()}};
    for (const auto& [name, value] : command.environment) if (const auto text = expand(value, context)) out.emplace_back(wideLenient(name), *text);
    return out;
}

// The asset's real name (and checksum) when the catalogue only knows its pattern.
bool resolveAsset(const App& app, Build& build, const Services& services) {
    if (!build.file.empty()) return true;
    if (!app.host.empty() && app.host != "github") return false;
    const auto page = projectUrl(app);
    if (page.empty() || build.tag.empty() || !services.fetch) return false;
    const auto reply = services.fetch(L"https://api.github.com/repos/" + wideLenient(app.repo) + L"/releases/tags/" + wideLenient(build.tag));
    if (reply.status != 200) return false;
    const auto release = json::parse(std::string_view(reinterpret_cast<const char*>(reply.body.data()), reply.body.size()), 16 * 1024 * 1024);
    const auto* assets = release ? release->get("assets") : nullptr;
    if (!assets) return false;
    for (const auto& asset : assets->elements) {
        const auto name = str(asset, "name");
        if (!matches(build.pattern, name)) continue;
        build.file = name;
        if (const auto digest = str(asset, "digest"); digest.starts_with("sha256:") && digest.size() == 71) build.sha256 = ascii_text::lower(digest.substr(7));
        return true;
    }
    return false;
}
}

Installed* State::find(const std::string& id) { for (auto& game : games) if (game.id == id) return &game; return nullptr; }
const Installed* State::find(const std::string& id) const { for (const auto& game : games) if (game.id == id) return &game; return nullptr; }
bool updateAvailable(const Installed& game, const App& app) {
    const auto& build = app.build(game.system);
    return build.present() && !build.tag.empty() && build.tag != game.tag;
}
fs::path gameFolder(const fs::path& root, const App& app) { return validId(app.id) ? root / wideLenient(app.id) : fs::path{}; }

State loadState(const fs::path& folder) {
    State state;
    const auto root = json::parse(file_io::readText(folder / L"installed.json", 16 * 1024 * 1024), 16 * 1024 * 1024);
    if (!root || root->type != json::Value::Type::object) return state;
    state.root = wstr(*root, "root"); state.switch_folder = wstr(*root, "switch_folder");
    const auto* games = root->get("games");
    if (games) for (const auto& item : games->elements) {
        Installed game;
        game.id = str(item, "id"); game.name = wstr(item, "name"); game.version = str(item, "version"); game.tag = str(item, "tag");
        game.origin = str(item, "origin"); game.title_id = str(item, "title_id"); game.achievements_folder = str(item, "achievements_folder");
        game.system = str(item, "system") == "linux" ? System::gnu_linux : str(item, "system") == "macos" ? System::mac : System::windows;
        game.folder = wstr(item, "folder"); game.program = wstr(item, "program"); game.arguments = wstr(item, "arguments");
        game.manifest = str(item, "manifest");
        if (const auto* at = item.get("installed")) game.installed_at = static_cast<int64_t>(at->numeric);
        if (const auto* ready = item.get("ready")) game.ready = ready->flag;
        if (const auto* foreign = item.get("foreign")) game.foreign = foreign->flag;
        if (const auto* map = item.get("inputs")) for (const auto& [id, value] : map->properties) game.inputs[id] = wideLenient(value.stringOr());
        if (const auto* map = item.get("environment")) for (const auto& [name, value] : map->properties) game.environment.emplace_back(wideLenient(name), wideLenient(value.stringOr()));
        if (const auto* map = item.get("library")) for (const auto& [id, value] : map->properties) game.library[id] = value.stringOr();
        if (const auto* list = item.get("options")) for (const auto& value : list->elements) game.options.insert(value.stringOr());
        if (const auto* list = item.get("files")) for (const auto& value : list->elements) game.files.push_back(value.stringOr());
        if (const auto* list = item.get("pack")) for (const auto& value : list->elements) game.games.emplace_back(str(value, "id"), wstr(value, "name"), wstr(value, "arguments"));
        if (validId(game.id) && !game.folder.empty() && !state.find(game.id)) state.games.push_back(std::move(game));
    }
    return state;
}
bool saveState(const State& state, const fs::path& folder) {
    auto root = json::object();
    root.properties["root"] = pathText(state.root);
    if (!state.switch_folder.empty()) root.properties["switch_folder"] = pathText(state.switch_folder);
    auto& games = root.properties["games"] = json::array();
    for (const auto& game : state.games) {
        auto item = json::object();
        auto& p = item.properties;
        p["id"] = json::string(game.id); p["name"] = textOf(game.name); p["version"] = json::string(game.version); p["tag"] = json::string(game.tag);
        if (!game.origin.empty()) p["origin"] = json::string(game.origin);
        if (!game.title_id.empty()) p["title_id"] = json::string(game.title_id);
        if (!game.achievements_folder.empty()) p["achievements_folder"] = json::string(game.achievements_folder);
        p["system"] = json::string(game.system == System::windows ? "windows" : game.system == System::mac ? "macos" : "linux");
        if (game.foreign) p["foreign"] = json::boolean(true);
        p["folder"] = pathText(game.folder); p["program"] = pathText(game.program); p["arguments"] = textOf(game.arguments);
        p["manifest"] = json::string(game.manifest);
        p["installed"] = json::number(static_cast<double>(game.installed_at)); p["ready"] = json::boolean(game.ready);
        auto& inputs = p["inputs"] = json::object(); for (const auto& [id, path] : game.inputs) inputs.properties[id] = pathText(path);
        auto& environment = p["environment"] = json::object(); for (const auto& [name, value] : game.environment) environment.properties[utf8Lenient(name)] = textOf(value);
        auto& library = p["library"] = json::object(); for (const auto& [id, value] : game.library) library.properties[id] = json::string(value);
        auto& options = p["options"] = json::array(); for (const auto& id : game.options) options.elements.push_back(json::string(id));
        auto& files = p["files"] = json::array(); for (const auto& name : game.files) files.elements.push_back(json::string(name));
        auto& pack = p["pack"] = json::array();
        for (const auto& [id, name, arguments] : game.games) {
            auto one = json::object();
            one.properties["id"] = json::string(id); one.properties["name"] = textOf(name); one.properties["arguments"] = textOf(arguments);
            pack.elements.push_back(std::move(one));
        }
        games.elements.push_back(std::move(item));
    }
    return atomic_file::writeDurable(folder / L"installed.json", json::serialize(root));
}

fs::path releaseRoot(const fs::path& unpacked) {
    auto root = unpacked;
    for (int depth = 0; depth < 3; ++depth) { // "Game-v1.2/Game/…": every lone folder is opened.
        std::error_code ec;
        fs::path only;
        int count = 0;
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) { ++count; if (it->is_directory(ec) && !it->is_symlink(ec)) only = it->path(); }
        if (count != 1 || only.empty() || extensionOf(only) == "app") break;
        root = only;
    }
    return root;
}

bool swapFiles(const fs::path& staging, const fs::path& folder, const fs::path& backup, const std::vector<std::string>& old,
               const std::set<std::string>& keep, std::vector<std::string>& files) {
    const auto incoming = filesOf(staging);
    if (!incoming || incoming->empty()) return false;
    std::vector<std::pair<fs::path, fs::path>> undo; // Where something is now → where it was.
    std::error_code ec;
    const auto fail = [&] {
        for (auto it = undo.rbegin(); it != undo.rend(); ++it) move(it->first, it->second);
        return false;
    };
    std::set<std::string> leaving(old.begin(), old.end());
    leaving.insert(incoming->begin(), incoming->end());
    for (const auto& name : leaving) {
        if (keep.contains(name) || !zip_archive::safeName(name)) continue;
        const auto place = folder / pathOf(name);
        const auto status = fs::symlink_status(place, ec);
        if (!fs::exists(status)) continue;
        if (fs::is_directory(status)) { // A folder the game made where the release has a file.
            if (std::find(incoming->begin(), incoming->end(), name) == incoming->end()) continue;
        }
        if (!move(place, backup / pathOf(name))) return fail();
        undo.emplace_back(backup / pathOf(name), place);
    }
    for (const auto& name : *incoming) {
        const auto place = folder / pathOf(name);
        if (keep.contains(name) && fs::exists(place, ec)) continue;
        if (!move(staging / pathOf(name), place)) return fail();
        undo.emplace_back(place, staging / pathOf(name));
    }
    files = *incoming;
    return true;
}

bool backupSaves(const Installed& game, const fs::path& config, int64_t now) {
    const auto manifest = parseManifest(game.manifest, game.system);
    if (!manifest || manifest->saves.empty() || !validId(game.id)) return true;
    Context context; context.install = game.folder;
    const auto store = config / L"saves" / wideLenient(game.id);
    const auto target = store / std::to_wstring(now);
    std::error_code ec;
    uint64_t total = 0;
    bool good = true, any = false;
    const auto take = [&](const fs::path& file, const fs::path& base) {
        const auto size = fs::file_size(file, ec);
        if (ec || size > 64ull * 1024 * 1024 || (total += size) > 1024ull * 1024 * 1024) { ec.clear(); return; }
        const auto place = target / file.lexically_relative(base);
        fs::create_directories(place.parent_path(), ec);
        fs::copy_file(file, place, fs::copy_options::overwrite_existing, ec);
        if (ec) good = false; else any = true;
        ec.clear();
    };
    for (const auto& save : manifest->saves) {
        const auto star = save.rfind('*');
        const auto path = insidePath(star == save.npos ? save : save.substr(0, save.find_last_of("/\\", star)), context);
        if (path.empty() || path == game.folder) continue;
        if (star != save.npos) {
            const auto pattern = save.substr(save.find_last_of("/\\") + 1);
            for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec))
                if (it->is_regular_file(ec) && matches(pattern, utf8Lenient(it->path().filename().wstring()))) take(it->path(), game.folder);
        } else if (fs::is_regular_file(path, ec)) take(path, game.folder);
        else for (fs::recursive_directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_directory(ec) && ascii_text::lower(utf8Lenient(it->path().filename().wstring())) == "cache") { it.disable_recursion_pending(); continue; }
            if (it->is_regular_file(ec) && !it->is_symlink(ec)) take(it->path(), game.folder);
        }
        ec.clear();
    }
    if (!any) return good;
    std::vector<fs::path> copies;
    for (fs::directory_iterator it(store, ec), end; !ec && it != end; it.increment(ec)) if (it->is_directory(ec)) copies.push_back(it->path());
    std::sort(copies.begin(), copies.end());
    for (size_t i = 0; i + 10 < copies.size(); ++i) fs::remove_all(copies[i], ec);
    return good;
}

bool uninstall(const Installed& game, const fs::path& config, int64_t now) {
    std::error_code ec;
    if (game.foreign || !fs::exists(game.folder, ec)) return true; // Not made here: only its entry goes.
    // Its own folder, by the mark this module left: never one the player pointed at.
    if (game.folder.filename() != fs::path(wideLenient(game.id)) || file_io::readText(game.folder / marker, 256) != game.id) return false;
    if (!backupSaves(game, config, now)) return false; // Saves come first: nothing is removed without them.
    fs::remove_all(game.folder, ec);
    return !ec;
}

Outcome install(const Request& request, const Services& services) {
    if (request.app.engine == nxnative::engine_name) return services.engine ? services.engine(request, services) : nxnative::build(request, services);
    Outcome outcome;
    const auto cancelled = [&] { return services.cancelled && services.cancelled(); };
    const auto report = [&](Progress progress) { if (services.progress) services.progress(progress); };
    const auto fail = [&](Error error, std::wstring detail = {}) { outcome.error = cancelled() ? Error::cancelled : error; outcome.detail = std::move(detail); return outcome; };
    const auto& app = request.app;
    auto build = app.build(request.system);
    std::error_code ec;
    const auto folder = request.previous ? request.previous->folder : gameFolder(request.root, app);
    if (folder.empty() || !folder.is_absolute()) return fail(Error::storage);
    if (blocked(build)) return fail(Error::blocked);
    const int64_t now = services.now ? services.now() : unix_time::now();
    auto& game = outcome.game;
    if (request.previous) game = *request.previous;
    game.id = app.id; game.name = app.title(); game.system = request.system; game.folder = folder;
    if (!app.origin.empty()) game.origin = app.origin;
    if (!app.title_id.empty()) game.title_id = app.title_id;
    if (!app.achievements_folder.empty()) game.achievements_folder = app.achievements_folder;
    game.inputs = request.inputs; game.options = request.options;
    const auto staging = folder.parent_path() / (L".launchme-" + wideLenient(app.id) + L".new"), backup = folder.parent_path() / (L".launchme-" + wideLenient(app.id) + L".old");
    struct Clean { fs::path a, b; ~Clean() { std::error_code ec; fs::remove_all(a, ec); fs::remove_all(b, ec); } };

    if (request.download || !request.previous) {
        if (!build.present()) return fail(Error::unavailable);
        fs::create_directories(folder.parent_path(), ec);
        if (ec) return fail(Error::storage);
        // A folder of that name this module did not make stays as it is.
        if (fs::exists(folder, ec) && !fs::is_empty(folder, ec) && file_io::readText(folder / marker, 256) != app.id) return fail(Error::storage);
        // An update that stopped halfway (a power cut) left the old files here: back they go first.
        if (fs::exists(backup, ec)) if (const auto kept = filesOf(backup)) for (const auto& name : *kept) if (!fs::exists(folder / pathOf(name), ec)) move(backup / pathOf(name), folder / pathOf(name));
        fs::remove_all(staging, ec); fs::remove_all(backup, ec);
        const Clean clean{staging, backup};
        report({Phase::download, 0, sizeBytes(app.size), true, {}});
        if (!resolveAsset(app, build, services)) return fail(Error::unavailable);
        const auto url = build.url.empty() ? downloadUrl(app, build, build.file) : build.url;
        if (url.empty()) return fail(Error::unavailable);
        const auto expected = sizeBytes(app.size);
        if (const auto space = fs::space(folder.parent_path(), ec); !ec && expected && space.available < expected * 3) return fail(Error::space);
        const auto archive = request.config / L"downloads" / (wideLenient(app.id) + L"-" + fs::path(wideLenient(build.tag)).filename().wstring() + L"-" + wideLenient(build.file));
        fs::create_directories(archive.parent_path(), ec);
        const auto drop = [&] { std::error_code gone; fs::remove(archive, gone); fs::remove(archive.wstring() + L".part", gone); };
        if (!file_io::isFile(archive) && !services.download(url, archive, [&](uint64_t done) { report({Phase::download, done, std::max(expected, done), true, {}}); }))
            return fail(Error::network);
        if (cancelled()) return fail(Error::cancelled);
        report({Phase::verify, 0, 0, false, {}});
        if (!build.sha256.empty()) {
            const auto digest = hashing::fileHex(hashing::Algorithm::sha256, archive, cancelled);
            if (digest != build.sha256) { if (!cancelled()) drop(); return fail(Error::checksum); }
        }
        const auto unpacked = staging / L"files";
        fs::create_directories(unpacked, ec);
        if (ec) return fail(Error::storage);
        report({Phase::unpack, 0, 0, false, {}});
        if (!archiveName(build.file)) { // The program itself, an AppImage or a setup.
            fs::copy_file(archive, unpacked / wideLenient(build.file), ec);
            if (ec) return fail(Error::storage);
            outcome.installer = setupProgram(build.file);
        } else if (extensionOf(archive) == "zip" && request.system != System::mac) { // A Mac application has links and permissions: unpack().
            zip_archive::Reader zip;
            if (!zip.open(archive)) { drop(); return fail(Error::archive); }
            const auto& entries = zip.entries();
            uint64_t total = 0, done = 0;
            for (const auto& entry : entries) total += entry.size;
            if (const auto space = fs::space(staging, ec); !ec && space.available < total) return fail(Error::space);
            for (size_t i = 0; i < entries.size(); ++i) {
                if (cancelled()) return fail(Error::cancelled);
                auto name = entries[i].name;
                if (entries[i].folder) { while (name.ends_with('/')) name.pop_back(); if (zip_archive::safeName(name)) fs::create_directories(unpacked / pathOf(name), ec); continue; }
                if (!zip_archive::safeName(name)) return fail(Error::archive);
                if (!zip.extract(static_cast<int>(i), unpacked / pathOf(name))) return fail(Error::archive);
                done += entries[i].size;
                report({Phase::unpack, done, total, false, {}});
            }
        } else if (!services.unpack || !services.unpack(archive, unpacked)) return fail(Error::archive);
        const auto root = releaseRoot(unpacked);
        if (!filesOf(root)) return fail(Error::archive); // Also: a link out of the folder.
        if (cancelled()) return fail(Error::cancelled);
        // The release's own manifest, else the catalogue's copy of it.
        auto manifest = file_io::readTextWithoutBom(root / L"recomplauncher.json", 1024 * 1024);
        if (manifest.empty() || !parseManifest(manifest, request.system)) manifest = build.manifest;
        std::set<std::string> keep;
        if (request.previous) {
            backupSaves(*request.previous, request.config, now);
            // The player's settings files stay; their missing keys are filled in below.
            Context context; context.install = folder;
            if (const auto parsed = parseManifest(manifest, request.system)) for (const auto& config : parsed->config)
                if (const auto file = configFile(config, context); !file.empty()) keep.insert(relativeName(file, folder));
        }
        fs::create_directories(folder, ec);
        if (ec || !atomic_file::write(folder / marker, app.id)) return fail(Error::storage);
        if (!swapFiles(root, folder, backup, game.files, keep, game.files)) return fail(Error::storage);
        game.manifest = manifest; game.version = app.version; game.tag = build.tag; game.installed_at = now;
        drop();
#ifndef _WIN32
        if (request.system != System::windows) for (const auto& name : game.files) unpack::markProgram(folder / pathOf(name));
#endif
    }

    // From here on the files are in place: a problem leaves the game installed, waiting for its setup.
    game.ready = false; game.games.clear();
    Context context; context.install = folder;
    fillUserFolders(context);
    std::optional<Manifest> manifest;
    if (!game.manifest.empty()) manifest = parseManifest(game.manifest, request.system);
    if (outcome.installer) return outcome;
    if (manifest) {
        fs::create_directories(context.data(), ec);
        if (!complete(*manifest, request.inputs)) { outcome.needs_inputs = true; return outcome; }
        report({Phase::files, 0, 0, false, {}});
        for (const auto& input : manifest->inputs) {
            const auto given = request.inputs.find(input.id);
            if (given == request.inputs.end() || given->second.empty()) continue;
            const auto checked = checkInput(input, given->second, cancelled);
            if (!checked.usable()) { outcome.input = input.id; return fail(Error::input, wideLenient(checked.found)); }
            context.inputs[input.id] = gamePath(input, given->second);
            if (input.into.empty()) continue;
            const auto into = insidePath(input.into, context);
            if (into.empty()) continue;
            const bool directory = file_io::isFolder(given->second);
            if (input.unpack && !directory) {
                const auto disc = XboxDisc::open(given->second);
                if (!disc) { outcome.input = input.id; return fail(Error::input); }
                if (!disc->extract(into, cancelled, [&](uint64_t done, uint64_t total) { report({Phase::files, done, total, false, input.label}); })) return fail(Error::storage);
            } else {
                const auto place = directory ? into : into / (input.name.empty() ? given->second.filename() : pathOf(input.name).filename());
                if (!copyInto(given->second, place, cancelled)) return fail(Error::storage);
            }
        }
        if (!writeConfigs(*manifest, context)) return fail(Error::storage);
        if (manifest->prepare) {
            const auto program = programOf(manifest->prepare, context, request.system);
            if (program.empty()) return fail(Error::program);
#ifndef _WIN32
            if (request.system == System::windows) return fail(Error::wrong_system);
#endif
            auto arguments = expandArguments(manifest->prepare.arguments, context);
            for (const auto& option : manifest->options)
                if (request.options.contains(option.id)) for (auto& extra : expandArguments(option.arguments, context)) arguments.push_back(std::move(extra));
            report({Phase::prepare, 0, 0, false, manifest->prepare.label});
            std::vector<std::string> lines;
            std::string wrong;
            const auto line = [&](std::string_view text) {
                text = ascii_text::trim(text);
                if (text.starts_with("progress ")) {
                    text.remove_prefix(9);
                    const auto space = std::min(text.find(' '), text.size());
                    double share = 0; try { share = std::stod(std::string(text.substr(0, space))); } catch (...) { return; }
                    report({Phase::prepare, static_cast<uint64_t>(std::clamp(share, 0.0, 1.0) * 1000), 1000, false, wideLenient(ascii_text::trim(text.substr(space))).substr(0, 200)});
                } else if (text.starts_with("wrong-input ")) {
                    text.remove_prefix(12);
                    const auto space = std::min(text.find(' '), text.size());
                    wrong = std::string(text.substr(0, space));
                    lines.emplace_back(ascii_text::trim(text.substr(space)));
                } else if (!text.empty()) { lines.emplace_back(text); if (lines.size() > 40) lines.erase(lines.begin()); }
            };
            const auto result = services.run(program, folder, arguments, environmentOf(manifest->prepare, context), line);
            if (cancelled()) return fail(Error::cancelled);
            if (!result.ok) {
                if (!wrong.empty() && manifest->input(wrong)) { outcome.input = wrong; return fail(Error::input, lastWords(lines)); }
                return fail(Error::prepare, lastWords(lines));
            }
            for (const auto& done : manifest->prepare.done)
                if (const auto path = insidePath(done, context); !path.empty() && !fs::exists(path, ec)) return fail(Error::prepare, lastWords(lines));
        }
        game.environment = environmentOf(manifest->start, context);
        const auto start = expandArguments(manifest->start.arguments, context);
        game.arguments = commandLine(start);
        for (const auto* one : playable(*manifest, request.inputs)) {
            auto arguments = start;
            for (auto& extra : expandArguments(one->arguments, context)) arguments.push_back(std::move(extra));
            game.games.emplace_back(one->id, one->name, commandLine(arguments));
        }
        game.program = programOf(manifest->start, context, request.system);
    }
    report({Phase::finish, 0, 0, false, {}});
    if (game.program.empty() || !file_io::isFile(game.program)) game.program = request.system == System::mac ? mac_build::programIn(folder) : fs::path{};
    if (game.program.empty()) game.program = drm_free::detect(folder, cancelled).executable;
    if (game.program.empty()) return fail(Error::program);
    game.ready = true;
    return outcome;
}

Services systemServices(std::function<bool()> cancelled, std::function<void(const Progress&)> progress) {
    Services services;
    services.cancelled = cancelled;
    services.progress = std::move(progress);
    services.now = [] { return static_cast<int64_t>(unix_time::now()); };
    services.fetch = [](const std::wstring& url) {
        return httpGet(url, L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n", 16 * 1024 * 1024);
    };
    services.download = [cancelled](const std::wstring& url, const fs::path& file, const std::function<void(uint64_t)>& progress) {
        // The transfer itself reports nothing: its growing .part file does, watched from beside it; the
        // same watcher turns the player's "Anuluj" into the request's own cancellation.
        std::atomic_bool stop{false}, done{false};
        const fs::path part = file.wstring() + L".part";
        std::thread watcher([&] {
            while (!done.load()) {
                if (cancelled && cancelled()) stop.store(true);
                std::error_code ec;
                if (const auto size = fs::file_size(part, ec); !ec) progress(size);
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
        });
        bool good = false;
        {
            const HttpCancellation cancellation(stop);
            for (int attempt = 0; attempt < 40 && !good && !stop.load(); ++attempt) { // Each resumes the last.
                std::error_code ec;
                const auto before = fs::file_size(part, ec);
                const auto reply = httpDownloadFile(url, L"", file, max_archive, 10 * 60 * 1000, false);
                good = reply.status == 200;
                if (good || (reply.status >= 400 && reply.status != 429 && reply.status < 500)) break;
                const auto after = fs::file_size(part, ec);
                if ((ec || after == before) && attempt >= 4) break; // Nothing more arrives.
                for (int i = 0; i < 10 && !stop.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
        done.store(true);
        watcher.join();
        return good && !stop.load();
    };
    services.unpack = [cancelled](const fs::path& archive, const fs::path& folder) { return unpack::archive(archive, folder, cancelled); };
    services.run = [cancelled](const fs::path& program, const fs::path& folder, const std::vector<std::wstring>& arguments,
                               const helper_process::Environment& environment, const std::function<void(std::string_view)>& line) {
        return helper_process::run(program, folder, arguments, environment, cancelled, line, line, 7000);
    };
    return services;
}
}
