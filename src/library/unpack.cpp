#include "unpack.hpp"
#include "mac_build.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/zip_archive.hpp"
#ifdef _WIN32
#include <Windows.h>
#else
#include "compat_tools.hpp"
#endif

#include <algorithm>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace unpack {
namespace fs = std::filesystem;
namespace {
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;

bool stopped(const Cancel& cancel) { return cancel && cancel(); }

// A relative path that stays below the folder it is appended to; nullopt for anything else.
std::optional<fs::path> inside(std::string_view name) {
#ifdef _WIN32
    if (!zip_archive::safeName(name)) return {};
#else
    if (name.empty() || name.size() > 4096 || name.front() == '/' || name.find('\0') != name.npos) return {};
#endif
    fs::path path;
    for (const auto& part : fs::path(wideLenient(name))) {
        if (part == "..") return {};
        if (!part.empty() && part != ".") path /= part;
    }
    if (path.empty()) return {};
    return path;
}

bool bundle(const fs::path& folder) {
    std::error_code ec;
    return fs::is_regular_file(folder / "Contents" / "Info.plist", ec);
}

#ifdef __APPLE__
// What a disk image holds, copied out of it (its shortcut to /Applications left behind).
bool diskImage(const fs::path& image, const fs::path& folder, const Cancel& cancel) {
    std::error_code ec;
    const auto mount = folder.parent_path() / (folder.filename().string() + ".disk");
    fs::create_directories(mount, ec);
    if (ec || !helper_process::run("/usr/bin/hdiutil", folder, {L"attach", image.wstring(), L"-readonly", L"-nobrowse", L"-noautoopen", L"-mountpoint", mount.wstring()}, {}, cancel).ok) {
        fs::remove(mount, ec);
        return false;
    }
    bool good = true, any = false;
    for (fs::directory_iterator it(mount, ec), end; !ec && it != end && good; it.increment(ec)) {
        std::error_code one;
        const auto name = it->path().filename().wstring();
        if (name.starts_with(L".") || it->is_symlink(one)) continue;
        good = helper_process::run("/usr/bin/ditto", folder, {it->path().wstring(), (folder / it->path().filename()).wstring()}, {}, cancel).ok;
        any = true;
    }
    if (!helper_process::run("/usr/bin/hdiutil", folder, {L"detach", mount.wstring()}, {}, {}).ok)
        helper_process::run("/usr/bin/hdiutil", folder, {L"detach", L"-force", mount.wstring()}, {}, {});
    fs::remove(mount, ec); // Only the empty folder: never what may still be mounted there.
    return good && any;
}
#endif
}

bool archive(const fs::path& file, const fs::path& folder, const Cancel& cancel) {
    const auto name = ascii_text::lower(utf8Lenient(file.filename().wstring()));
#ifdef _WIN32
    if (name.ends_with(".zip")) return zip(file, {}, folder, cancel);
    // Windows' own bsdtar (libarchive) reads .7z, .rar and .tar.*; it refuses names that leave the folder.
    wchar_t system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system, MAX_PATH)) return false;
    return helper_process::run(fs::path(system) / L"tar.exe", folder, {L"-xf", file.wstring(), L"-C", folder.wstring()}, {}, cancel).ok;
#elif defined(__APPLE__)
    if (name.ends_with(".dmg")) return diskImage(file, folder, cancel);
    // The system's own bsdtar reads every one of them, keeps links and permissions, and refuses names that leave the folder.
    return helper_process::run("/usr/bin/tar", folder, {L"-xf", file.wstring(), L"-C", folder.wstring()}, {}, cancel).ok;
#else
    if (name.ends_with(".zip")) return zip(file, {}, folder, cancel);
    if (name.find(".tar") != name.npos || name.ends_with(".tgz") || name.ends_with(".txz") || name.ends_with(".tbz2"))
        return compat_tools::extractArchive(file, folder, cancel, {}) == compat_tools::Error::none;
    for (const char* tool : {"/usr/bin/bsdtar", "/usr/local/bin/bsdtar"})
        if (file_io::isFile(tool)) return helper_process::run(tool, folder, {L"-xf", file.wstring(), L"-C", folder.wstring()}, {}, cancel).ok;
    for (const char* tool : {"/usr/bin/7z", "/usr/bin/7zz", "/usr/bin/7za"})
        if (file_io::isFile(tool)) return helper_process::run(tool, folder, {L"x", L"-y", L"-o" + folder.wstring(), file.wstring()}, {}, cancel).ok;
    return false;
#endif
}

bool zip(const fs::path& file, std::string_view prefix, const fs::path& folder, const Cancel& cancel) {
    zip_archive::Reader reader;
    if (!reader.open(file)) return false;
    const auto& entries = reader.entries();
    uint64_t total = 0;
    for (const auto& entry : entries) if (std::string_view(entry.name).starts_with(prefix)) total += entry.size;
    std::error_code ec;
    if (const auto space = fs::space(folder, ec); !ec && space.available < total) return false;
    std::vector<std::pair<fs::path, std::string>> links;
    bool any = false;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (stopped(cancel)) return false;
        const auto& entry = entries[i];
        std::string_view name = entry.name;
        if (!name.starts_with(prefix)) continue;
        name.remove_prefix(prefix.size());
        while (name.ends_with('/')) name.remove_suffix(1);
        if (name.empty()) continue;
        const auto relative = inside(name);
        if (!relative) return false;
        const auto target = folder / *relative;
        if (entry.folder) { fs::create_directories(target, ec); if (ec) return false; continue; }
        any = true;
        if (entry.link()) {
            auto to = reader.read(entry.name, 4096);
            if (!to || !inside((relative->parent_path() / fs::path(*to)).lexically_normal().generic_string()) || to->starts_with('/')) return false;
            links.emplace_back(target, std::move(*to));
            continue;
        }
        if (!reader.extract(static_cast<int>(i), target)) return false;
#ifndef _WIN32
        if (entry.mode & 0111) {
            fs::permissions(target, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
            if (ec) return false;
        }
#endif
    }
    // Links last: no file was written through one.
    for (const auto& [link, to] : links) {
        fs::create_directories(link.parent_path(), ec);
        fs::create_symlink(fs::path(to), link, ec);
        if (ec) return false;
    }
    return any;
}

bool applications(const fs::path& expanded, const fs::path& folder, const fs::path& name) {
    std::error_code ec;
    std::vector<fs::path> found;
    for (fs::recursive_directory_iterator it(expanded, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (it->is_symlink(one) || !it->is_directory(one)) continue;
        if (it.depth() > 8) { it.disable_recursion_pending(); continue; }
        if (bundle(it->path())) { found.push_back(it->path()); it.disable_recursion_pending(); }
    }
    if (ec || found.empty()) return false;
    for (const auto& application : found) {
        // GOG packs the application's inside in a folder called "payload".
        auto file = application.filename();
        if (ascii_text::lower(utf8Lenient(file.extension().wstring())) != ".app") {
            auto title = mac_build::property(application, "CFBundleName");
            if (title.empty() || title.find('/') != title.npos || title.front() == '.') title = name.string();
            file = title + ".app";
        }
        if (fs::exists(folder / file, ec)) continue; // The first one of a name: the game's own package.
        fs::rename(application, folder / file, ec);
        if (ec) return false;
    }
    return true;
}

bool package(const fs::path& file, const fs::path& folder, const Cancel& cancel) {
#ifdef __APPLE__
    // --expand-full also unpacks the payload and the scripts' archive. The folder must not exist yet.
    const auto expanded = folder.parent_path() / (folder.filename().string() + ".pkg");
    std::error_code ec;
    fs::remove_all(expanded, ec);
    const bool good = helper_process::run("/usr/sbin/pkgutil", folder, {L"--expand-full", file.wstring(), expanded.wstring()}, {}, cancel).ok &&
        !stopped(cancel) && applications(expanded, folder, file.stem());
    fs::remove_all(expanded, ec);
    return good;
#else
    (void)file; (void)folder; (void)cancel;
    return false;
#endif
}

#ifndef _WIN32
void markProgram(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    char head[4]{};
    if (!input.read(head, 4)) return;
    const auto starts = [&](std::string_view magic) { return std::string_view(head, magic.size()) == magic; };
    if (!starts("\x7f" "ELF") && !starts("#!") && !starts("\xCF\xFA\xED\xFE") && !starts("\xCA\xFE\xBA\xBE")) return;
    std::error_code ec;
    fs::permissions(file, fs::perms::owner_exec | fs::perms::group_exec, fs::perm_options::add, ec);
}
void markPrograms(const fs::path& folder) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (!it->is_symlink(one) && it->is_regular_file(one)) markProgram(it->path());
    }
}
#endif

bool merge(const fs::path& from, const fs::path& into) {
    std::error_code ec;
    fs::create_directories(into, ec);
    if (ec) return false;
    std::vector<fs::path> items;
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) items.push_back(it->path());
    if (ec) return false;
    for (const auto& item : items) {
        const auto target = into / item.filename();
        const auto there = fs::symlink_status(target, ec);
        if (fs::is_directory(there) && fs::is_directory(fs::symlink_status(item, ec))) {
            if (!merge(item, target)) return false;
            continue;
        }
        if (fs::is_directory(there)) return false; // A folder in place of a file: not this game's.
        if (fs::exists(there)) { fs::remove(target, ec); if (ec) return false; }
        fs::rename(item, target, ec);
        if (ec) return false;
    }
    return true;
}
}
