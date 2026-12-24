#include "storage.hpp"
#include "../net/url_encoding.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <shellapi.h>
#else
#include "xdg_paths.hpp"
#include "../i18n/i18n.hpp"
#include <chrono>
#include <ctime>
#include <mutex>
#include <sys/stat.h>
#ifdef __APPLE__
#include <sys/mount.h>
#else
#include <mntent.h>
#endif
#include <unistd.h>
#endif

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cwctype>
#include <fstream>
#include <map>
#include <sstream>

namespace storage {
namespace {

constexpr const wchar_t* const artwork_folders[] = {L"covers", L"logos", L"heroes", L"posters", L"landscapes", L"stores"};

bool parseU64(std::string_view text, uint64_t& out) {
    if (text.empty()) return false;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
    return ec == std::errc{} && ptr == text.data() + text.size();
}

void measureTree(const std::filesystem::path& root, const std::atomic_bool& cancel,
                 uint64_t& bytes, size_t& files, bool skip_manual_focus = false, size_t max_entries = 250000) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(root, ec);
    if (ec || std::filesystem::is_symlink(status)) return;
    if (std::filesystem::is_regular_file(status)) {
        const auto sz = std::filesystem::file_size(root, ec);
        if (!ec) { bytes += sz; ++files; }
        return;
    }
    if (!std::filesystem::is_directory(status)) return;
    size_t visited = 0;
    for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (cancel.load(std::memory_order_relaxed) || ++visited > max_entries) break;
        if (it->is_symlink(ec)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            ec.clear();
            continue;
        }
#ifdef _WIN32
        // Skip NTFS junctions/reparse points so we never loop or double-count linked directories.
        const DWORD attrs = GetFileAttributesW(it->path().c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) it.disable_recursion_pending();
            continue;
        }
#endif
        if (!it->is_regular_file(ec)) { ec.clear(); continue; }
        if (skip_manual_focus && it->path().extension() == L".manual-focus") continue;
        const auto sz = it->file_size(ec);
        if (!ec) { bytes += sz; ++files; }
        ec.clear();
    }
}

void clearTree(const std::filesystem::path& root, bool keep_manual_focus = false) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(root, ec);
    if (ec || std::filesystem::is_symlink(status) || !std::filesystem::is_directory(status)) return;
    if (!keep_manual_focus) {
        for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code rm_ec;
            std::filesystem::remove_all(it->path(), rm_ec);
        }
        return;
    }
    // Keep *.manual-focus files and their paired image files intact.
    std::vector<std::filesystem::path> remove_list;
    for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it->is_symlink(ec)) { if (it->is_directory(ec)) it.disable_recursion_pending(); ec.clear(); continue; }
        if (!it->is_regular_file(ec)) { ec.clear(); continue; }
        const auto p = it->path();
        if (p.extension() == L".manual-focus") continue;
        auto focus = p;
        focus += L".manual-focus";
        std::error_code f_ec;
        if (std::filesystem::exists(focus, f_ec)) continue;
        remove_list.push_back(p);
    }
    for (const auto& file : remove_list) {
        std::error_code rm_ec;
        std::filesystem::remove(file, rm_ec);
    }
}

} // namespace

std::string pathKey(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::wstring norm = path.lexically_normal().wstring();
    while (norm.size() > 3 && (norm.back() == L'\\' || norm.back() == L'/')) norm.pop_back();
#ifdef _WIN32
    for (wchar_t& ch : norm) {
        if (ch == L'/') ch = L'\\';
        else if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
#endif
    return text_encoding::utf8Lenient(norm);
}

std::filesystem::path gamePath(const Game& game) {
    if (!game.install_directory.empty()) return game.install_directory;
    if (!game.rom.empty()) return game.rom;
    if (!game.executable.empty()) {
        std::error_code ec;
        if (std::filesystem::is_directory(game.executable, ec)) return game.executable;
        if (game.executable.has_parent_path()) return game.executable.parent_path();
        return game.executable;
    }
    if (!game.play_action->working_directory.empty()) {
        std::error_code ec;
        if (std::filesystem::is_directory(game.play_action->working_directory, ec)) return game.play_action->working_directory;
    }
    if (!game.play_action->target.empty()) {
        std::filesystem::path target(game.play_action->target);
        std::error_code ec;
        if (target.is_absolute() && std::filesystem::exists(target, ec)) {
            if (std::filesystem::is_directory(target, ec)) return target;
            if (target.has_parent_path()) return target.parent_path();
        }
    }
    return {};
}

std::filesystem::path gameFile(const Game& game) {
    if (!game.rom.empty()) return game.rom;
    if (!game.executable.empty()) return game.executable;
    if (!game.install_directory.empty()) return game.install_directory;
    const std::filesystem::path target(game.play_action->target);
    std::error_code ec;
    return target.is_absolute() && std::filesystem::exists(target, ec) ? target : std::filesystem::path{};
}

namespace {
std::wstring folded(const std::filesystem::path& path) {
    auto text = path.lexically_normal().generic_wstring();
    while (text.size() > 1 && text.back() == L'/') text.pop_back();
    for (auto& ch : text) ch = static_cast<wchar_t>(std::towlower(ch));
    return text;
}
bool under(const std::wstring& path, const std::wstring& folder) { // Both folded; a folder is under itself.
    return !folder.empty() && path.starts_with(folder) && (path.size() == folder.size() || folder.back() == L'/' || path[folder.size()] == L'/');
}
}

bool ownFolder(const std::filesystem::path& folder, const std::filesystem::path& home, const std::vector<std::filesystem::path>& others) {
    if (!folder.is_absolute() || !folder.lexically_normal().has_relative_path()) return false;
    const auto path = folded(folder), user = folded(home);
    if (!home.empty() && under(user, path)) return false; // The user's own folder, or one above it.
#ifdef _WIN32
    const auto system = system_info::environment(L"SystemRoot").value_or(L"C:\\Windows");
    if (under(path, folded(system))) return false;
#else
    if (path == folded(driveRoot(folder)) || path.find(L'/', 1) == path.npos) return false; // A whole drive, /opt, /Applications.
    for (const auto* system : {L"/system", L"/usr", L"/bin", L"/sbin", L"/etc", L"/library", L"/var/lib", L"/dev", L"/proc", L"/sys", L"/boot"})
        if (under(path, system) && !under(path, L"/usr/local/games")) return false;
#endif
    static constexpr std::wstring_view shared[]{L"windows", L"program files", L"program files (x86)", L"programdata", L"users", L"steam", L"steamapps", L"common", L"games", L"epic games",
        L"gog games", L"xboxgames", L"roms", L"gry", L"applications", L"desktop", L"downloads"};
    const auto leaf = path.substr(path.rfind(L'/') + 1);
    if (std::find(std::begin(shared), std::end(shared), leaf) != std::end(shared)) return false;
    static constexpr std::wstring_view personal[]{L"documents", L"pictures", L"music", L"videos", L"movies", L"public", L"library", L"library/application support", L"appdata", L"appdata/local",
        L"appdata/roaming", L"onedrive", L".config", L".local", L".local/share", L".cache", L".steam", L".var", L".var/app", L".wine"};
    for (const auto name : personal) if (path == user + L"/" + std::wstring(name)) return false;
    return std::none_of(others.begin(), others.end(), [&](const auto& other) { return under(folded(other), path); }); // Another game lives there too.
}

std::filesystem::path trashTarget(const Game& game, const std::filesystem::path& home, const std::vector<std::filesystem::path>& others) {
    const auto own = [&](const std::filesystem::path& folder) { return ownFolder(folder, home, others); };
    if (!game.rom.empty()) {
        // Unpacked Switch/Switch2 (<game>/exefs/main) or PS3/Vita (<game>/PS3_GAME/USRDIR/EBOOT.BIN):
        // the unpacked game folder rather than just the inner program.
        const auto name = folded(game.rom.filename());
        const auto parent = game.rom.parent_path();
        if (name == L"main" && parent.filename() == L"exefs" && own(parent.parent_path())) return parent.parent_path();
        if (name == L"eboot.bin" && parent.filename() == L"USRDIR" && parent.parent_path().filename() == L"PS3_GAME" && own(parent.parent_path().parent_path())) return parent.parent_path().parent_path();
        return game.rom;
    }
    auto file = game.executable.is_absolute() ? game.executable.get() : std::filesystem::path{};
    // A Mac application goes whole.
    for (auto part = file; part.has_relative_path(); part = part.parent_path()) if (folded(part.extension()) == L".app") file = part;
    if (folded(file.extension()) == L".app") return own(file) ? file : std::filesystem::path{};
    if (!game.install_directory.empty() && own(game.install_directory)) return game.install_directory;
    if (const auto folder = gamePath(game); !folder.empty() && own(folder)) return folder;
    // No folder of its own: the program alone, unless the system owns it.
    return !file.empty() && own(file) ? file : std::filesystem::path{};
}

uint64_t pathStamp(const std::filesystem::path& path) {
    if (path.empty()) return 0;
    std::error_code ec;
    const auto stamp = std::filesystem::last_write_time(path, ec);
    if (ec) return 0;
    return static_cast<uint64_t>(stamp.time_since_epoch().count());
}

std::wstring driveRoot(const std::filesystem::path& path) {
    if (path.empty()) return {};
#ifdef _WIN32
    std::wstring s = path.lexically_normal().wstring();
    for (wchar_t& ch : s) if (ch == L'/') ch = L'\\';
    // Strip Win32 extended-length prefix (\\?\K:\... -> K:\...) so K: never duplicates.
    if (s.starts_with(L"\\\\?\\") && s.size() >= 6 && s[5] == L':') s.erase(0, 4);
    else if (s.starts_with(L"\\\\.\\") && s.size() >= 6 && s[5] == L':') s.erase(0, 4);
    if (s.size() >= 2 && s[1] == L':') {
        wchar_t letter = s[0];
        if (letter >= L'a' && letter <= L'z') letter = static_cast<wchar_t>(letter - L'a' + L'A');
        if (letter >= L'A' && letter <= L'Z') {
            std::wstring out;
            out.push_back(letter);
            out += L":\\";
            return out;
        }
    }
    const auto root = path.root_path().wstring();
    return root;
#else
    static std::mutex guard;
    static std::vector<Mount> known;
    static std::chrono::steady_clock::time_point read_at;
    const std::lock_guard lock(guard);
    if (const auto now = std::chrono::steady_clock::now(); known.empty() || now - read_at > std::chrono::seconds(2)) { known = mounts(); read_at = now; }
    return mountOf(path, known).wstring();
#endif
}

#ifndef _WIN32
std::vector<Mount> mounts() {
    std::vector<Mount> found;
#ifdef __APPLE__
    struct statfs* list = nullptr;
    for (int i = 0, count = ::getmntinfo(&list, MNT_NOWAIT); i < count; ++i) {
        const std::string point = list[i].f_mntonname;
        if (point == "/" || !(list[i].f_flags & MNT_DONTBROWSE)) found.push_back({point, list[i].f_mntfromname}); // The system's hidden volumes belong to "/".
    }
#else
    if (FILE* file = ::setmntent("/proc/self/mounts", "r")) {
        mntent entry{};
        char text[8192];
        while (::getmntent_r(file, &entry, text, sizeof(text)))
            if (std::string_view(entry.mnt_fsname).starts_with('/') || std::string_view(entry.mnt_fsname).find(':') != std::string_view::npos || std::string_view(entry.mnt_dir) == "/")
                found.push_back({entry.mnt_dir, entry.mnt_fsname}); // Disks and network shares.
        ::endmntent(file);
    }
#endif
    return found;
}

std::filesystem::path mountOf(const std::filesystem::path& path, const std::vector<Mount>& mounts) {
    const auto text = path.lexically_normal().string();
    const Mount* best = nullptr;
    for (const auto& mount : mounts) {
        const auto point = mount.point.string();
        if (point == "/" || (text.starts_with(point) && (text.size() == point.size() || text[point.size()] == '/')))
            if (!best || point.size() >= best->point.string().size()) best = &mount;
    }
    if (!best) return path.root_path();
    // Btrfs mounts one disk at several places (/ and /home): the shortest speaks for it.
    const Mount* shown = best;
    for (const auto& mount : mounts) if (mount.source == best->source && mount.point.string().size() < shown->point.string().size()) shown = &mount;
    return shown->point;
}
#endif

std::wstring driveLabel(const std::wstring& root) {
#ifdef _WIN32
    if (root.empty()) return {};
    wchar_t name[MAX_PATH + 1]{};
    if (GetVolumeInformationW(root.c_str(), name, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0))
        return name;
#else
    const std::filesystem::path point(root);
    if (point.has_filename()) return point.filename().wstring(); // /Volumes/Games, /run/media/deck/SD.
#ifdef __APPLE__
    std::error_code ec; // The start-up disk: /Volumes has a link of its name to "/".
    for (std::filesystem::directory_iterator it("/Volumes", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code unread;
        if (std::filesystem::read_symlink(it->path(), unread) == "/") return it->path().filename().wstring();
    }
#endif
    if (!root.empty()) return tr(L"Dysk systemowy");
#endif
    return {};
}

Cache loadCache(const std::filesystem::path& file) {
    Cache cache;
    cache.loaded = true;
    std::ifstream input(file, std::ios::binary);
    if (!input) return cache;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t t1 = line.find('\t');
        if (t1 == std::string::npos || t1 == 0) continue;
        const size_t t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos) continue;
        const size_t t3 = line.find('\t', t2 + 1);
        if (t3 == std::string::npos) continue;
        CacheEntry entry;
        if (!parseU64(std::string_view(line).substr(t1 + 1, t2 - t1 - 1), entry.mtime)) continue;
        if (!parseU64(std::string_view(line).substr(t2 + 1, t3 - t2 - 1), entry.bytes)) continue;
        if (!parseU64(std::string_view(line).substr(t3 + 1), entry.measured_at)) continue;
        cache.entries[line.substr(0, t1)] = entry;
    }
    return cache;
}

bool saveCache(const Cache& cache, const std::filesystem::path& file) {
    std::ostringstream out;
    out << "# launchme storage-cache v1\n";
    for (const auto& [key, entry] : cache.entries) {
        if (key.empty() || key.find_first_of("\t\r\n") != std::string::npos) continue;
        out << key << '\t' << entry.mtime << '\t' << entry.bytes << '\t' << entry.measured_at << '\n';
    }
    return atomic_file::writeDurable(file, out.str());
}

uint64_t fastGameSize(const Game& game, const Cache& cache) {
    if (!game.installed) return 0;
    if (game.size_bytes > 0) return game.size_bytes;
    if (!game.rom.empty()) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(game.rom, ec)) {
            const auto sz = std::filesystem::file_size(game.rom, ec);
            if (!ec && sz > 0) return sz;
        }
    }
    const auto p = gamePath(game);
    if (p.empty()) return 0;
    const auto key = pathKey(p);
    if (const auto found = cache.entries.find(key); found != cache.entries.end())
        return found->second.bytes;
    return 0;
}

uint64_t measurePath(const std::filesystem::path& path, const std::atomic_bool& cancel, size_t max_entries) {
    uint64_t bytes = 0;
    size_t files = 0;
    measureTree(path, cancel, bytes, files, false, max_entries);
    return bytes;
}

uint64_t resolveGameSize(const Game& game, Cache& cache, bool force, const std::atomic_bool& cancel, bool* measured_disk) {
    if (measured_disk) *measured_disk = false;
    if (!game.installed) return 0;
    // Manifest size (Steam ACF SizeOnDisk, Epic installed.json install_size): authoritative & zero extra I/O.
    if (game.size_bytes > 0) return game.size_bytes;

    // Single ROM file: instant stat, no folder walk needed.
    if (!game.rom.empty()) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(game.rom, ec)) {
            const auto sz = std::filesystem::file_size(game.rom, ec);
            if (!ec && sz > 0) return sz;
        }
    }

    const auto p = gamePath(game);
    if (p.empty()) return 0;
    const auto key = pathKey(p);
    const uint64_t stamp = pathStamp(p);
    if (!force && stamp != 0) {
        if (const auto found = cache.entries.find(key); found != cache.entries.end() && found->second.mtime == stamp && found->second.bytes > 0)
            return found->second.bytes;
    }
    if (cancel.load(std::memory_order_relaxed)) return 0;
    const uint64_t bytes = measurePath(p, cancel);
    if (cancel.load(std::memory_order_relaxed)) return 0;
    if (measured_disk) *measured_disk = true;
    if (bytes > 0) {
        cache.entries[key] = CacheEntry{stamp, bytes, unix_time::now()};
        cache.dirty = true;
    }
    return bytes;
}

std::vector<DriveInfo> buildDrives(const std::vector<GameSizeEntry>& games, const std::filesystem::path& config_dir) {
    std::map<std::wstring, DriveInfo> by_root;
    const auto ensureDrive = [&](const std::wstring& root) {
        if (root.empty() || by_root.contains(root)) return;
        DriveInfo info;
        info.root = root;
        info.label = driveLabel(root);
        std::error_code ec;
        const auto sp = std::filesystem::space(std::filesystem::path(root), ec);
        if (!ec) {
            info.capacity = sp.capacity;
            info.free = sp.available;
        }
        by_root.emplace(root, std::move(info));
    };
    ensureDrive(driveRoot(config_dir));
    for (const auto& game : games) {
        if (game.drive.empty()) continue;
        ensureDrive(game.drive);
        auto& info = by_root[game.drive];
        info.games_bytes += game.bytes;
        ++info.game_count;
    }
    std::vector<DriveInfo> result;
    result.reserve(by_root.size());
    for (auto& [_, info] : by_root) result.push_back(std::move(info));
    std::sort(result.begin(), result.end(), [](const DriveInfo& a, const DriveInfo& b) {
        return a.root < b.root;
    });
    return result;
}

std::vector<CacheBucket> measureCaches(const std::filesystem::path& config_dir, const std::filesystem::path& video_dir,
                                       const std::atomic_bool& cancel) {
    std::vector<CacheBucket> buckets;
    buckets.reserve(4);
    {
        CacheBucket b{CacheKind::artwork};
        for (const auto* folder : artwork_folders) {
            if (cancel.load(std::memory_order_relaxed)) break;
            measureTree(config_dir / folder, cancel, b.bytes, b.files, true);
        }
        buckets.push_back(b);
    }
    {
        CacheBucket b{CacheKind::trailers};
        const auto vdir = video_dir.empty() ? (config_dir / L"media") : video_dir;
        measureTree(vdir / L"steam" / L"videos", cancel, b.bytes, b.files);
        if (!cancel.load(std::memory_order_relaxed)) measureTree(vdir / L"nintendo" / L"videos", cancel, b.bytes, b.files);
        buckets.push_back(b);
    }
    {
        CacheBucket b{CacheKind::mods};
        measureTree(config_dir / L"mods" / L"cache", cancel, b.bytes, b.files);
        buckets.push_back(b);
    }
    {
        CacheBucket b{CacheKind::logs};
        measureTree(config_dir / L"logs", cancel, b.bytes, b.files);
        if (!cancel.load(std::memory_order_relaxed)) measureTree(config_dir / L"crashes", cancel, b.bytes, b.files);
        buckets.push_back(b);
    }
    return buckets;
}

bool clearCache(CacheKind kind, const std::filesystem::path& config_dir, const std::filesystem::path& video_dir) {
    switch (kind) {
    case CacheKind::artwork:
        for (const auto* folder : artwork_folders) clearTree(config_dir / folder, true);
        return true;
    case CacheKind::trailers: {
        const auto vdir = video_dir.empty() ? (config_dir / L"media") : video_dir;
        clearTree(vdir / L"steam" / L"videos");
        clearTree(vdir / L"nintendo" / L"videos");
        return true;
    }
    case CacheKind::mods:
        clearTree(config_dir / L"mods" / L"cache");
        return true;
    case CacheKind::logs:
        clearTree(config_dir / L"logs");
        clearTree(config_dir / L"crashes");
        return true;
    }
    return false;
}

bool movePathToTrash(const std::filesystem::path& path) {
    if (path.empty()) return false;
    std::error_code ec;
    const auto norm = path.lexically_normal();
    if (!std::filesystem::exists(norm, ec) || ec) return false;
    // Safety guard: never allow trashing a drive root or top-level OS directory.
    if (!norm.has_relative_path() || norm == norm.root_path()) return false;
    int depth = 0;
    for (const auto& part : norm.relative_path()) if (!part.empty() && part != L"." && part != L"..") ++depth;
    if (depth < 1) return false;
#ifdef _WIN32
    std::wstring wide = norm.wstring();
    while (wide.size() > 3 && (wide.back() == L'\\' || wide.back() == L'/')) wide.pop_back();
    wide.push_back(L'\0');
    wide.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = wide.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted && !std::filesystem::exists(norm, ec);
#else
#ifdef __APPLE__
    return moveToMacTrash(norm);
#else
    const auto data = xdg_paths::dataHome();
    return !data.empty() && moveToFreedesktopTrash(norm, data);
#endif
#endif
}

#ifndef _WIN32
bool moveToFreedesktopTrash(const std::filesystem::path& path, const std::filesystem::path& data) {
    std::error_code ec;
    struct stat item{}, home{};
    if (::lstat(path.c_str(), &item) != 0) return false;
    std::filesystem::create_directories(data, ec);
    auto trash = data / "Trash";
    std::string recorded = path.string(); // In a drive's own Trash: from its top folder.
    if (::stat(data.c_str(), &home) != 0 || home.st_dev != item.st_dev) {
        auto top = path.parent_path();
        for (struct stat above{}; top.has_relative_path() && ::stat(top.parent_path().c_str(), &above) == 0 && above.st_dev == item.st_dev;) top = top.parent_path();
        if (top == path) return false; // The drive itself.
        trash = top / (".Trash-" + std::to_string(::getuid()));
        recorded = path.lexically_relative(top).string();
    }
    const auto files = trash / "files", infos = trash / "info";
    std::filesystem::create_directories(files, ec);
    if (!ec) std::filesystem::create_directories(infos, ec);
    if (ec) return false;
    const auto name = path.filename().string();
    auto dest = files / name, info = infos / (name + ".trashinfo");
    for (int n = 1; n <= 9999 && (std::filesystem::exists(std::filesystem::symlink_status(dest, ec)) || std::filesystem::exists(info, ec)); ++n) {
        const auto other = name + "_" + std::to_string(n);
        dest = files / other;
        info = infos / (other + ".trashinfo");
    }
    const auto now = static_cast<std::time_t>(unix_time::now());
    std::tm local{};
    localtime_r(&now, &local);
    char date[32]{};
    std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &local);
    std::string encoded;
    size_t at = 0;
    while (at <= recorded.size()) { // The slashes stay.
        const auto end = std::min(recorded.find('/', at), recorded.size());
        encoded += text_encoding::utf8(url_encoding::component(std::string_view(recorded).substr(at, end - at)));
        if (end < recorded.size()) encoded += '/';
        at = end + 1;
    }
    if (!atomic_file::writeDurable(info, "[Trash Info]\nPath=" + encoded + "\nDeletionDate=" + date + "\n")) return false;
    std::filesystem::rename(path, dest, ec);
    if (!ec) return true;
    std::error_code ignored;
    std::filesystem::remove(info, ignored); // Nothing went there.
    return false;
}
#endif


} // namespace storage
