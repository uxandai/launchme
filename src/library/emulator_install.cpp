#include "emulator_install.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/zip_archive.hpp"
#ifdef __APPLE__
#include "mac_build.hpp"
#endif

#include <algorithm>

namespace emulator_install {
namespace fs = std::filesystem;
namespace {
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;
// Every file below was checked against the projects' releases in December 2026. Emulators of consoles still
// sold are not downloaded: the player names their own in Emulacja.
constexpr Source table[] = {
    {L"duckstation", "stenzek/duckstation", "duckstation-windows-x64-release.zip", "DuckStation-x64.AppImage", "duckstation-mac-release.zip", {}, {}, L"https://www.duckstation.org"},
    {L"pcsx2", "PCSX2/pcsx2", "pcsx2-*-windows-x64-Qt.7z", "pcsx2-*-linux-appimage-x64-Qt.AppImage", "pcsx2-*-macos-Qt.tar.xz", {}, {}, L"https://pcsx2.net"},
    {L"rpcs3", "RPCS3/rpcs3-binaries-win", "rpcs3-*_win64_msvc.7z", "rpcs3-*_linux64.AppImage", "rpcs3-*_macos*.7z", "RPCS3/rpcs3-binaries-linux",
     "RPCS3/rpcs3-binaries-mac-arm64", L"https://rpcs3.net"},
    {L"ppsspp", "hrydgard/ppsspp", "PPSSPP-*-Windows-x64.zip", "PPSSPP-*-anylinux-x86_64.AppImage", "PPSSPPSDL-macOS-*.zip", {}, {}, L"https://www.ppsspp.org"},
    {L"dolphin", {}, "Windows x64", "Linux x64 (AppImage)", "macOS (ARM/Intel Universal)", {}, {}, L"https://dolphin-emu.org"},
    {L"cemu", "cemu-project/Cemu", "cemu-*-windows-x64.zip", "Cemu-*-x86_64.AppImage", "cemu-*-macos-*.dmg", {}, {}, L"https://cemu.info"},
    {L"azahar", "azahar-emu/azahar", "azahar-windows-msvc-*.zip", "azahar.AppImage", "azahar-macos-universal-*.zip", {}, {}, L"https://azahar-emu.org"},
    {L"melonds", "melonDS-emu/melonDS", "melonDS-*-windows-x86_64.zip", "melonDS-*-appimage-x86_64.zip", "melonDS-*-macOS-universal.zip", {}, {}, L"https://melonds.kuribo64.net"},
    {L"vita3k", "Vita3K/Vita3K", "windows-latest.zip", "Vita3K-x86_64.AppImage", "macos-arm64-latest.dmg", {}, {}, L"https://vita3k.org"},
    {L"shadps4", "shadps4-emu/shadPS4", "shadps4-win64-sdl-*.zip", "shadps4-linux-sdl-*.zip", "shadps4-macos-sdl-*.zip", {}, {}, L"https://shadps4.net"},
    {L"xemu", "xemu-project/xemu", "xemu-*-windows-x86_64.zip", "xemu-*-x86_64.AppImage", "xemu-*-macos-universal.zip", {}, {}, L"https://xemu.app"},
    {L"xenia", "xenia-canary/xenia-canary-releases", "xenia_canary_windows*.zip", {}, {}, {}, {}, L"https://xenia.jp"},
    {L"retroarch", {}, "windows/x86_64/RetroArch.7z", "linux/x86_64/RetroArch.7z", "apple/osx/universal/RetroArch_Metal.dmg", {}, {}, L"https://www.retroarch.com"},
};
std::string_view patternOf(const Source& source, System system) { return system == System::windows ? source.windows : system == System::mac ? source.mac : source.gnu; }
std::string_view textOf(const HttpResponse& reply) { return {reinterpret_cast<const char*>(reply.body.data()), reply.body.size()}; }
std::string field(const json::Value& value, std::string_view name) { const auto* found = value.get(name); return found ? found->stringOr() : std::string{}; }
recomp::Build& buildOf(recomp::App& app, System system) { return system == System::windows ? app.windows : system == System::mac ? app.mac : app.gnu; }
std::string fileOf(std::string_view url) { return std::string(url.substr(url.rfind('/') + 1)); }

// "1.22.2" of a directory listing: the highest version in it.
std::string newestVersion(std::string_view listing) {
    std::string best;
    std::vector<int> best_parts;
    for (size_t at = 0; at < listing.size();) {
        if (listing[at] < '0' || listing[at] > '9') { ++at; continue; }
        size_t end = at;
        std::vector<int> parts(1, 0);
        bool good = true;
        for (; end < listing.size() && ((listing[end] >= '0' && listing[end] <= '9') || listing[end] == '.'); ++end) {
            if (listing[end] == '.') parts.push_back(0);
            else if (parts.back() < 100000) parts.back() = parts.back() * 10 + (listing[end] - '0');
            else good = false;
        }
        const bool folder = at > 0 && (listing[at - 1] == '/' || listing[at - 1] == '>') && end < listing.size() && (listing[end] == '/' || listing[end] == '<');
        if (good && folder && parts.size() == 3 && parts > best_parts) { best_parts = parts; best = std::string(listing.substr(at, end - at)); }
        at = end;
    }
    return best;
}
const wchar_t* coreExtension(System system) { return system == System::windows ? L".dll" : system == System::mac ? L".dylib" : L".so"; }
}

std::span<const Source> sources() { return table; }
const Source* find(std::wstring_view id) { for (const auto& source : table) if (source.id == id) return &source; return nullptr; }
bool available(std::wstring_view id, System system) { const auto* source = find(id); return source && !patternOf(*source, system).empty(); }

std::string pick(std::string_view pattern, const std::vector<std::string>& names) {
    std::string best;
    for (const auto& name : names) if (recomp::matches(pattern, name) && (best.empty() || name.size() < best.size())) best = name;
    return best;
}

std::optional<recomp::App> resolve(std::wstring_view id, System system, const std::function<HttpResponse(const std::wstring&)>& fetch) {
    const auto* source = find(id);
    const auto* info = emulators::find(id);
    if (!source || !info || !fetch) return {};
    const auto pattern = patternOf(*source, system);
    if (pattern.empty()) return {};
    recomp::App app;
    app.id = utf8Lenient(std::wstring(id));
    app.name = info->name;
    auto& build = buildOf(app, system);
    if (id == L"dolphin") { // The project's own update service.
        const auto reply = fetch(L"https://dolphin-emu.org/update/latest/beta/");
        const auto root = reply.status == 200 ? json::parse(textOf(reply), 1 << 20) : std::nullopt;
        const auto* artifacts = root ? root->get("artifacts") : nullptr;
        if (!artifacts) return {};
        for (const auto& artifact : artifacts->elements) {
            const auto url = field(artifact, "url");
            if (field(artifact, "system") != pattern || !url.starts_with("https://dl.dolphin-emu.org/")) continue;
            build.url = wideLenient(url); build.file = fileOf(url); build.tag = app.version = field(*root, "shortrev");
            return build.tag.empty() ? std::nullopt : std::optional(app);
        }
        return {};
    }
    if (id == L"retroarch") {
        const std::wstring base = L"https://buildbot.libretro.com/stable/";
        const auto reply = fetch(base);
        app.version = reply.status == 200 ? newestVersion(textOf(reply)) : std::string{};
        if (app.version.empty()) return {};
        build.url = base + wideLenient(app.version) + L"/" + wideLenient(pattern);
        build.file = fileOf(pattern); build.tag = app.version;
        return app;
    }
    app.repo = system == System::mac && !source->repo_mac.empty() ? source->repo_mac : system == System::gnu_linux && !source->repo_gnu.empty() ? source->repo_gnu : source->repo;
    const auto reply = fetch(L"https://api.github.com/repos/" + wideLenient(app.repo) + L"/releases/latest");
    const auto release = reply.status == 200 ? json::parse(textOf(reply), 16 << 20) : std::nullopt;
    const auto* assets = release ? release->get("assets") : nullptr;
    if (!assets) return {};
    std::vector<std::string> names;
    for (const auto& asset : assets->elements) names.push_back(field(asset, "name"));
    build.file = pick(pattern, names);
    build.tag = field(*release, "tag_name");
    if (build.file.empty() || build.tag.empty()) return {};
    for (const auto& asset : assets->elements) {
        if (field(asset, "name") != build.file) continue;
        if (const auto digest = field(asset, "digest"); digest.starts_with("sha256:") && digest.size() == 71) build.sha256 = ascii_text::lower(digest.substr(7));
        if (const auto* size = asset.get("size")) app.size = std::to_string(static_cast<uint64_t>(size->numeric / 1000000)) + " MB";
    }
    // DuckStation and Vita3K publish every version under one tag: the file's checksum tells them apart.
    if ((build.tag == "latest" || build.tag == "continuous") && !build.sha256.empty()) {
        build.url = L"https://github.com/" + wideLenient(app.repo) + L"/releases/download/" + wideLenient(build.tag) + L"/" + wideLenient(build.file);
        build.tag += "-" + build.sha256.substr(0, 12);
    }
    app.version = build.tag;
    return app;
}

fs::path programIn(const fs::path& folder, const emulators::Info& info, System system) {
    if (!file_io::isFolder(folder)) return {};
#ifdef __APPLE__
    if (system == System::mac) return mac_build::programIn(folder);
#endif
    std::vector<fs::path> files; // The folder's own and one below it.
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && files.size() < 20000; it.increment(ec)) {
        if (it.depth() > 1) { it.disable_recursion_pending(); continue; }
        std::error_code kind;
        if (it->is_regular_file(kind)) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.native().size() != b.native().size() ? a.native().size() < b.native().size() : a < b; });
    const auto named = [&](const auto& test) { for (const auto& file : files) if (test(ascii_text::lower(utf8Lenient(file.filename().wstring())))) return file; return fs::path{}; };
    if (system == System::windows) {
        for (const auto exe : info.exe_names)
            if (!exe.empty()) if (auto file = named([&](const std::string& name) { return name == ascii_text::lower(utf8Lenient(std::wstring(exe))); }); !file.empty()) return file;
        return {};
    }
    if (auto file = named([](const std::string& name) { return name.ends_with(".appimage"); }); !file.empty()) return file;
    for (const auto program : info.linux_names)
        if (!program.empty()) if (auto file = named([&](const std::string& name) { return name == ascii_text::lower(utf8Lenient(std::wstring(program))); }); !file.empty()) return file;
    return {};
}

std::wstring coreUrl(std::wstring_view core, System system, bool arm) {
    if (core.empty() || core.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789_-") != core.npos) return {};
    const std::wstring place = system == System::windows ? L"windows/x86_64" : system == System::mac ? (arm ? L"apple/osx/arm64" : L"apple/osx/x86_64") : L"linux/x86_64";
    return L"https://buildbot.libretro.com/nightly/" + place + L"/latest/" + std::wstring(core) + coreExtension(system) + L".zip";
}

bool installCore(std::wstring_view core, const fs::path& cores, System system, bool arm, const fs::path& temporary, const recomp::Services& services) {
    const auto url = coreUrl(core, system, arm);
    if (url.empty() || cores.empty() || !services.download) return false;
    const auto name = std::wstring(core) + coreExtension(system);
    if (file_io::isFile(cores / name)) return true;
    std::error_code ec;
    fs::create_directories(temporary, ec);
    fs::create_directories(cores, ec);
    const auto archive = temporary / (name + L".zip");
    fs::remove(archive, ec);
    bool good = services.download(url, archive, [](uint64_t) {});
    if (good) {
        zip_archive::Reader zip;
        const auto entry = zip.open(archive) ? zip.find(utf8Lenient(name)) : -1;
        good = entry >= 0 && zip.extract(entry, cores / name);
    }
    fs::remove(archive, ec);
    return good;
}

namespace {
// RetroArch's own folder: beside its program (Windows; an AppImage with its .home folder), else the user's.
fs::path retroArchData(const fs::path& program, const fs::path& home, System system) {
    if (system == System::windows) return program.parent_path();
    if (auto portable = program; !portable.empty()) {
        portable += L".home";
        if (file_io::isFolder(portable)) return portable / L".config" / L"retroarch";
    }
    return home / L".config" / L"retroarch";
}
}
fs::path retroArchCores(const fs::path& program, const fs::path& home, System system) {
    if (system == System::mac) return home / L"Library" / L"Application Support" / L"RetroArch" / L"cores";
    return retroArchData(program, home, system) / L"cores";
}
fs::path retroArchSystem(const fs::path& program, const fs::path& home, System system) {
    if (system == System::mac) return home / L"Documents" / L"RetroArch" / L"system";
    return retroArchData(program, home, system) / L"system";
}

recomp::Outcome install(const Request& request, const recomp::Services& services) {
    recomp::Outcome outcome;
    const auto* info = emulators::find(request.id);
    const auto app = resolve(request.id, request.system, services.fetch);
    if (!info || !app) { outcome.error = services.cancelled && services.cancelled() ? recomp::Error::cancelled : recomp::Error::unavailable; return outcome; }
    if (request.previous && !recomp::updateAvailable(*request.previous, *app) && file_io::isFile(request.previous->program)) { outcome.game = *request.previous; return outcome; }
    recomp::Request job;
    job.app = *app; job.system = request.system; job.root = request.root; job.config = request.config; job.previous = request.previous;
    outcome = recomp::install(job, services);
    // Which of the release's programs is the emulator is known here, not guessed.
    if (outcome.error == recomp::Error::none || outcome.error == recomp::Error::program) {
        outcome.game.program = programIn(outcome.game.folder, *info, request.system);
        outcome.error = outcome.game.program.empty() ? recomp::Error::program : recomp::Error::none;
        outcome.game.ready = outcome.ok();
    }
    return outcome;
}
}
