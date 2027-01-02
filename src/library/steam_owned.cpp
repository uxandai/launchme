#include "steam_owned.hpp"
#include "collections.hpp"
#include "../platform/file_io.hpp"
#include "visibility.hpp"
#include "../model/library_time.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/system.hpp"
#ifdef _WIN32
#include <Windows.h>
#else
#include <cerrno>
#include <csignal>
#include <dlfcn.h>
#endif
#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace {
constexpr uint64_t steam_id_offset = 76561197960265728ULL;
std::vector<uint8_t> bytes(const std::filesystem::path& path, size_t limit) { return file_io::readBytes(path, limit); }
#if defined(_WIN32)
template<class Return, class... Args> Return invoke(void* object, size_t slot, Args... args) {
    using Method = Return(__thiscall*)(void*, Args...);
    return reinterpret_cast<Method>((*static_cast<void***>(object))[slot])(object, args...);
}
DWORD activeValue(const wchar_t* name) {
    DWORD value = 0, size = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", name, RRF_RT_REG_DWORD, nullptr, &value, &size);
    return value;
}
using Module = HMODULE;
void closeModule(Module module) { FreeLibrary(module); }
bool processRunning(uint32_t pid) {
    // The registry can retain the PID after Steam exits. Never try connecting then.
    const auto process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process) return false;
    const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
}
#else
// The Itanium C++ ABI passes `this` as the first argument; there is no __thiscall.
template<class Return, class... Args> Return invoke(void* object, size_t slot, Args... args) {
    using Method = Return(*)(void*, Args...);
    return reinterpret_cast<Method>((*static_cast<void***>(object))[slot])(object, args...);
}
// ~/.steam/registry.vdf mirrors the Windows registry: HKCU/Software/Valve/Steam/ActiveProcess.
uint32_t activeValue(const wchar_t* name) {
    const auto home = system_info::environment(L"HOME");
    if (!home) return 0;
    const auto data = bytes(std::filesystem::path(*home) / L".steam" / L"registry.vdf", 1024 * 1024);
    const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
    const std::string wanted = text_encoding::utf8(name);
    // Quoted tokens and braces; the path of keys leading to each value.
    std::vector<std::string> path;
    std::string pending;
    bool have_key = false;
    for (size_t at = 0; at < text.size(); ++at) {
        const char ch = text[at];
        if (ch == '{') { path.push_back(pending); have_key = false; }
        else if (ch == '}') { if (!path.empty()) path.pop_back(); have_key = false; }
        else if (ch == '"') {
            const auto end = text.find('"', at + 1);
            if (end == std::string_view::npos) return 0;
            std::string token(text.substr(at + 1, end - at - 1));
            at = end;
            if (!have_key) { pending = std::move(token); have_key = true; continue; }
            have_key = false;
            const bool active = path.size() >= 5 && path[path.size() - 1] == "ActiveProcess" && path[path.size() - 2] == "Steam";
            if (active && pending == wanted) {
                uint32_t value = 0;
                const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
                return parsed.ec == std::errc{} ? value : 0;
            }
        }
    }
    return 0;
}
using Module = void*;
void closeModule(Module module) { dlclose(module); }
bool processRunning(uint32_t pid) { return pid && (::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM); }
#endif
bool sameAccount(uint64_t account, uint32_t pid) {
    return pid && activeValue(L"pid") == pid && account > steam_id_offset &&
           account - steam_id_offset <= UINT32_MAX && activeValue(L"ActiveUser") == account - steam_id_offset;
}
struct Connection {
    Module module = nullptr;
    void* client = nullptr;
    int pipe = 0, user = 0;
    ~Connection() {
        if (client && pipe && user) invoke<void>(client, 4, pipe, user);
        if (client && pipe) invoke<bool>(client, 1, pipe);
        if (module) closeModule(module);
    }
};
bool gameType(std::string_view type) {
    return type == "Game" || type == "game" || type == "Demo" || type == "demo";
}
bool musicType(std::string_view type) {
    return type == "Music" || type == "music";
}
}

std::optional<std::vector<uint32_t>> steamAppInfoIds(std::span<const uint8_t> data) {
    // Valve appcache v27/v28/v29 (monolithic) and v30 (sharded).
    if (data.size() < 8) return {};
    const auto u32 = [&](size_t at) { uint32_t n; memcpy(&n, data.data() + at, 4); return n; };
    const auto magic = u32(0);
    if (magic == 0x0756442au) {
        if (data.size() < 44) return {};
        const auto count = u32(16);
        const auto idx_bytes = u32(20);
        const auto str_bytes = u32(28);
        const auto data_bytes = u32(32);
        if (count > 200000 || idx_bytes > data.size() - 44 || str_bytes > data.size() - 44 - idx_bytes ||
            data_bytes > data.size() - 44 - idx_bytes - str_bytes) return {};
        std::vector<uint32_t> ids;
        if (count == 0) return ids;
        if (idx_bytes % count != 0) return {};
        const size_t entry_size = idx_bytes / count;
        if (entry_size < 12) return {};
        ids.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            const auto id = u32(44 + static_cast<size_t>(i) * entry_size);
            if (id && id < 0x80000000u) ids.push_back(id);
        }
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        return ids;
    }
    if (magic != 0x07564427 && magic != 0x07564428 && magic != 0x07564429) return {};
    size_t cursor = 8, end = data.size();
    if (magic == 0x07564429) {
        if (data.size() < 16) return {};
        uint64_t table; memcpy(&table, data.data() + 8, 8);
        if (table < 20 || table > data.size()) return {};
        end = static_cast<size_t>(table); cursor = 16;
    }
    std::vector<uint32_t> ids;
    while (cursor <= end && end - cursor >= 4) {
        const auto id = u32(cursor); cursor += 4;
        if (!id) {
            if (cursor != end) return {};
            std::sort(ids.begin(), ids.end()); ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
            return ids;
        }
        if (end - cursor < 4 || ids.size() >= 200000) return {};
        const auto size = u32(cursor); cursor += 4;
        const size_t header = magic == 0x07564427 ? 40 : 60;
        if (size <= header || size > end - cursor) return {};
        if (id < 0x80000000u) ids.push_back(id);
        cursor += size;
    }
    return {}; // Torn/unknown cache must not erase a previous ownership snapshot.
}

namespace {
std::optional<std::vector<uint32_t>> readSteamAppInfoIds(const std::filesystem::path& root) {
    const auto legacy_path = root / L"appcache" / L"appinfo.vdf";
    std::error_code lec;
    const bool has_legacy = std::filesystem::is_regular_file(legacy_path, lec);
    const auto legacy_mtime = has_legacy ? std::filesystem::last_write_time(legacy_path, lec) : std::filesystem::file_time_type{};
    const auto shard_dir = root / L"appcache" / L"appinfo";
    std::error_code ec;
    std::vector<std::filesystem::path> shards;
    std::filesystem::file_time_type newest_shard{};
    if (std::filesystem::is_directory(shard_dir, ec)) {
        for (std::filesystem::directory_iterator it(shard_dir, std::filesystem::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const auto name = it->path().filename().wstring();
            if (!name.starts_with(L"appinfo_") || !name.ends_with(L".vdf")) continue;
            std::error_code fec;
            const auto mtime = std::filesystem::last_write_time(it->path(), fec);
            if (!fec && (shards.empty() || mtime > newest_shard)) newest_shard = mtime;
            shards.push_back(it->path());
        }
        std::sort(shards.begin(), shards.end());
    }
    const auto readShards = [&]() -> std::optional<std::vector<uint32_t>> {
        if (shards.empty()) return {};
        std::vector<uint32_t> all;
        bool parsed_any = false;
        for (const auto& path : shards) {
            if (auto shard = steamAppInfoIds(bytes(path, 64 * 1024 * 1024))) {
                parsed_any = true;
                all.insert(all.end(), shard->begin(), shard->end());
                if (all.size() >= 250000) break;
            }
        }
        if (!parsed_any) return {};
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        return all;
    };
    const auto readLegacy = [&]() -> std::optional<std::vector<uint32_t>> {
        if (!has_legacy) return {};
        return steamAppInfoIds(bytes(legacy_path, 128 * 1024 * 1024));
    };
    if (!shards.empty() && (!has_legacy || newest_shard >= legacy_mtime)) {
        if (auto sharded = readShards()) return sharded;
        return readLegacy();
    }
    if (auto legacy = readLegacy()) return legacy;
    return readShards();
}
}

std::optional<std::vector<Game>> clientSteamOwnedGames(const std::filesystem::path& root, uint64_t account) {
#if !(defined(_WIN32) && defined(_M_X64)) && !(defined(__linux__) && defined(__x86_64__))
    (void)root; (void)account; return {};
#else
    const auto pid = activeValue(L"pid");
    if (!root.is_absolute() || !sameAccount(account, pid) || activeSteamId(root) != account) return {};
    if (!processRunning(pid)) return {};
    auto candidates = readSteamAppInfoIds(root);
    if (!candidates) return {};
    // Also probe AppIDs from the account's Steam collections: a freshly added or in-memory
    // licensed app (e.g. Steam Family Sharing or deferred license publish) may not be flushed
    // to appinfo.vdf on disk yet.
    for (const auto& collection : readSteamCollections(root)) {
        for (const uint32_t id : collection.app_ids) {
            if (id && id < 0x80000000u && !steamShortcutId(id)) candidates->push_back(id);
        }
    }
    std::sort(candidates->begin(), candidates->end());
    candidates->erase(std::unique(candidates->begin(), candidates->end()), candidates->end());
    Connection connection;
#ifdef _WIN32
    connection.module = LoadLibraryExW((root / L"steamclient64.dll").c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!connection.module) return {};
    using Factory = void* (__cdecl*)(const char*, int*);
    const auto factory = reinterpret_cast<Factory>(GetProcAddress(connection.module, "CreateInterface"));
#else
    connection.module = dlopen((root / L"linux64" / L"steamclient.so").c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!connection.module) return {};
    using Factory = void* (*)(const char*, int*);
    const auto factory = reinterpret_cast<Factory>(dlsym(connection.module, "CreateInterface"));
#endif
    if (!factory || !(connection.client = factory("SteamClient021", nullptr))) return {};
    connection.pipe = invoke<int>(connection.client, 0);
    if (!connection.pipe) return {};
    connection.user = invoke<int>(connection.client, 2, connection.pipe);
    if (!connection.user) return {};
    auto* apps = invoke<void*>(connection.client, 15, connection.user, connection.pipe, "STEAMAPPS_INTERFACE_VERSION008");
    auto* metadata = invoke<void*>(connection.client, 15, connection.user, connection.pipe, "STEAMAPPS_INTERFACE_VERSION001");
    if (!apps || !metadata) return {};
    // Versioned public ABIs: ISteamApps008::BIsSubscribedApp (6),
    // GetEarliestPurchaseUnixTime (8), ISteamApps001::GetAppData (0).
    // No unversioned/private vtable slots.
    std::vector<Game> result;
    for (const auto id : *candidates) {
        if (id == 480 || !invoke<bool>(apps, 6, id)) continue;
        char type[64]{}, name[2048]{};
        const int type_size = invoke<int>(metadata, 0, id, "common/type", type, static_cast<int>(sizeof(type)));
        // Subscriptions also include depots/configuration stubs without common/type.
        if (type_size <= 0 || type_size >= static_cast<int>(sizeof(type))) continue;
        if (!gameType(type)) continue;
        const int name_size = invoke<int>(metadata, 0, id, "common/name", name, static_cast<int>(sizeof(name)));
        if (name_size <= 0 || name_size >= static_cast<int>(sizeof(name))) continue;
        Game game; game.app_id = id; game.name = text_encoding::wide(name); game.installed = false;
        game.added_at = library_time::seconds(invoke<uint32_t>(apps, 8, id));
        if (game.name.empty()) continue;
        if (!steamTool(game)) result.push_back(std::move(game));
    }
    if (!sameAccount(account, pid) || activeSteamId(root) != account) return {};
    return result;
#endif
}

std::optional<std::unordered_set<uint32_t>> clientSteamOwnedMusic(const std::filesystem::path& root, uint64_t account) {
#if !(defined(_WIN32) && defined(_M_X64)) && !(defined(__linux__) && defined(__x86_64__))
    (void)root; (void)account; return {};
#else
    const auto pid = activeValue(L"pid");
    if (!root.is_absolute() || !sameAccount(account, pid) || activeSteamId(root) != account) return {};
    if (!processRunning(pid)) return {};
    auto candidates = readSteamAppInfoIds(root);
    if (!candidates) return {};
    // Also probe AppIDs from the account's Steam collections: a freshly added or in-memory
    // licensed app (e.g. Steam Family Sharing or deferred license publish) may not be flushed
    // to appinfo.vdf on disk yet.
    for (const auto& collection : readSteamCollections(root)) {
        for (const uint32_t id : collection.app_ids) {
            if (id && id < 0x80000000u && !steamShortcutId(id)) candidates->push_back(id);
        }
    }
    std::sort(candidates->begin(), candidates->end());
    candidates->erase(std::unique(candidates->begin(), candidates->end()), candidates->end());
    Connection connection;
#ifdef _WIN32
    connection.module = LoadLibraryExW((root / L"steamclient64.dll").c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!connection.module) return {};
    using Factory = void* (__cdecl*)(const char*, int*);
    const auto factory = reinterpret_cast<Factory>(GetProcAddress(connection.module, "CreateInterface"));
#else
    connection.module = dlopen((root / L"linux64" / L"steamclient.so").c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!connection.module) return {};
    using Factory = void* (*)(const char*, int*);
    const auto factory = reinterpret_cast<Factory>(dlsym(connection.module, "CreateInterface"));
#endif
    if (!factory || !(connection.client = factory("SteamClient021", nullptr))) return {};
    connection.pipe = invoke<int>(connection.client, 0);
    if (!connection.pipe) return {};
    connection.user = invoke<int>(connection.client, 2, connection.pipe);
    if (!connection.user) return {};
    auto* apps = invoke<void*>(connection.client, 15, connection.user, connection.pipe, "STEAMAPPS_INTERFACE_VERSION008");
    auto* metadata = invoke<void*>(connection.client, 15, connection.user, connection.pipe, "STEAMAPPS_INTERFACE_VERSION001");
    if (!apps || !metadata) return {};
    std::unordered_set<uint32_t> result;
    for (const auto id : *candidates) {
        if (id == 480 || !invoke<bool>(apps, 6, id)) continue;
        char type[64]{};
        const int type_size = invoke<int>(metadata, 0, id, "common/type", type, static_cast<int>(sizeof(type)));
        if (type_size <= 0 || type_size >= static_cast<int>(sizeof(type))) continue;
        if (musicType(type)) result.insert(id);
    }
    if (!sameAccount(account, pid) || activeSteamId(root) != account) return {};
    return result;
#endif
}

std::unordered_set<uint32_t> loadCachedSteamOwnedMusic(const std::filesystem::path& cache_dir, uint64_t account) {
    std::unordered_set<uint32_t> ids;
    if (account <= steam_id_offset || cache_dir.empty()) return ids;
    const auto content = bytes(cache_dir / (L"music-" + std::to_wstring(account) + L".txt"), 1024 * 1024);
    std::istringstream input(std::string(content.begin(), content.end()));
    std::string line;
    if (!std::getline(input, line) || line != "steam-owned-music-v1 " + std::to_string(account)) return ids;
    while (std::getline(input, line)) {
        uint32_t id = 0;
        const auto [ptr, ec] = std::from_chars(line.data(), line.data() + line.size(), id);
        if (ec == std::errc{} && ptr == line.data() + line.size() && id && id < 0x80000000u) ids.insert(id);
    }
    return ids;
}

void saveCachedSteamOwnedMusic(const std::filesystem::path& cache_dir, uint64_t account, const std::unordered_set<uint32_t>& ids) {
    if (account <= steam_id_offset || cache_dir.empty()) return;
    std::vector<uint32_t> sorted(ids.begin(), ids.end());
    std::sort(sorted.begin(), sorted.end());
    std::string content = "steam-owned-music-v1 " + std::to_string(account) + '\n';
    for (const uint32_t id : sorted) content += std::to_string(id) + '\n';
    std::error_code ec;
    std::filesystem::create_directories(cache_dir, ec);
    atomic_file::write(cache_dir / (L"music-" + std::to_wstring(account) + L".txt"), content);
}

void mergeSteamOwnedGames(SteamLibrary& library, const std::vector<Game>& owned) {
    std::set<uint32_t> present;
    std::map<uint32_t, uint64_t> mine;
    for (const auto& game : owned) mine.emplace(game.app_id, game.added_at);
    for (auto* list : {&library.visible, &library.private_games})
        for (auto& game : *list) {
            present.insert(game.app_id);
            // Installed by another account, but this one owns it too: no account switch to play it.
            if (const auto found = mine.find(game.app_id); found != mine.end()) {
                game.steam_owner = 0;
                game.added_at = found->second;
            }
        }
    for (auto game : owned) {
        if (!game.app_id || steamTool(game) || !present.insert(game.app_id).second) continue;
        game.installed = false; game.installation = {};
        game.visibility = library.excluded.contains(game.app_id) ? GameVisibility::private_game : GameVisibility::public_game;
        (game.visibility == GameVisibility::public_game ? library.visible : library.private_games).push_back(std::move(game));
    }
    std::sort(library.visible.begin(), library.visible.end(), steamLibraryOrder);
    std::sort(library.private_games.begin(), library.private_games.end(), steamLibraryOrder);
}

const std::vector<Game>& SteamOwnedGames::read(uint64_t account, bool force) {
    const auto now = std::chrono::steady_clock::now();
    cached(account);
    if (account <= steam_id_offset || (!force && now < next_)) return games_;
    next_ = now + std::chrono::seconds(30);
    auto fresh = fetch_(root_, account);
    answered_ = fresh.has_value();
    if (fresh) {
        std::map<uint32_t, uint64_t> dates;
        for (const auto& game : games_) dates.emplace(game.app_id, game.added_at);
        for (auto& game : *fresh) if (!game.added_at)
            if (const auto found = dates.find(game.app_id); found != dates.end()) game.added_at = found->second;
        games_ = std::move(*fresh);
        std::string content = "steam-owned-v2 " + std::to_string(account) + '\n';
        for (const auto& game : games_) {
            const auto name = text_encoding::utf8(game.name);
            if (name.find_first_of("\r\n\t") == std::string::npos)
                content += std::to_string(game.app_id) + '\t' + std::to_string(game.added_at) + '\t' + name + '\n';
        }
        atomic_file::write(cache_ / (std::to_wstring(account) + L".txt"), content);
    }
    return games_;
}

const std::vector<Game>& SteamOwnedGames::cached(uint64_t account) {
    if (account_ != account) {
        account_ = account; games_.clear(); next_ = {}; answered_ = false;
        if (account > steam_id_offset) {
            const auto content = bytes(cache_ / (std::to_wstring(account) + L".txt"), 8 * 1024 * 1024);
            std::istringstream input(std::string(content.begin(), content.end()));
            std::string line;
            if (std::getline(input, line) && (line == "steam-owned-v1 " + std::to_string(account) || line == "steam-owned-v2 " + std::to_string(account))) {
                const bool dates = line.starts_with("steam-owned-v2 ");
                std::set<uint32_t> seen;
                while (std::getline(input, line)) {
                    const auto tab = line.find('\t');
                    if (tab == std::string::npos) continue;
                    uint32_t id = 0;
                    const auto parsed = std::from_chars(line.data(), line.data() + tab, id);
                    if (parsed.ec != std::errc{} || parsed.ptr != line.data() + tab || !id || id == 480 || id >= 0x80000000u) continue;
                    Game game; game.app_id = id; game.installed = false;
                    const auto name_at = dates ? line.find('\t', tab + 1) : tab;
                    if (name_at == std::string::npos) continue;
                    if (dates) game.added_at = library_time::seconds(std::string_view(line).substr(tab + 1, name_at - tab - 1));
                    game.name = text_encoding::wide(line.substr(name_at + 1));
                    if (!game.name.empty() && !steamTool(game) && seen.insert(id).second) games_.push_back(std::move(game));
                }
            }
        }
    }
    return games_;
}
