#pragma once
// Local support for Recomp Achievements (Recomp Achievements License v1.1 section 3):
// - Xbox 360 / ReXGlue achievement lists from the player's own default.xex and unlocks from
//   ReXGlue's achievements/<TITLE_ID>.toml files,
// - SPEC v1 achievement lists shipped in recomplauncher.json or <config>/recomps/lists/<id>.json,
// - SPEC v1 RL_SESSION NDJSON messages (hello, native_list, native, event, unlock, quiet, list),
// - Local persistent unlock & native_list store (<config>/recomps/achievements-store.json).
#include "recomp_manifest.hpp"
#include "steam_achievements.hpp"
#include "xex_achievements.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace recomp_achievements {
inline constexpr uint32_t x360_added_from = 100001; // Extra developer achievements added on top of Xbox 360's own.
inline constexpr uint32_t native_id_max = 65535;

// Converts a Windows FILETIME (100 ns intervals since 1601-01-01) to Unix seconds.
uint64_t filetimeToUnix(uint64_t filetime);
// Converts Xbox 360 Gamerscore onto the 5 / 10 / 25 / 50 point scale.
uint32_t gamerscorePoints(uint32_t gamerscore);
// Validates an 8-hex Xbox 360 Title ID and returns it uppercased (empty if invalid).
std::string normalizeTitleId(std::string_view text);

// Parses ReXGlue's achievements/<TITLE_ID>.toml (`[unlocked.<id>]` + `filetime = ...`).
std::map<uint32_t, uint64_t> parseUnlockToml(std::string_view text);
// Standard OS folders where ReXGlue games keep user data (AppData, Saved Games, Documents, ~/.local/share…).
std::vector<std::filesystem::path> defaultUserRoots();
// Finds matching achievements/<TITLE_ID>.toml files for a game.
std::vector<std::filesystem::path> findUnlockFiles(const std::filesystem::path& install_folder, std::string_view catalog_folder,
                                                   std::string_view title_id, bool search_user_roots = true,
                                                   const std::vector<std::filesystem::path>& extra_roots = {});
// Reads and merges unlocks from all matched .toml files (keeping the earliest non-zero unlock time).
std::map<uint32_t, uint64_t> readRexUnlocks(const std::vector<std::filesystem::path>& files);

// Persistent local store of unlocks and game-reported native achievement lists.
struct Unlock {
    uint64_t at = 0;    // Unix seconds; 0 unknown.
    std::string source; // "native", "event", "memory", "rexglue".
};
struct GameStore {
    std::map<std::string, Unlock> unlocks;           // Achievement key ("21", "native:21" or "event:foo") → unlock.
    std::vector<xex_achievements::Achievement> native_list; // Last native_list reported by the game.
};
struct Store {
    std::map<std::string, GameStore> games;          // Recomp id or game key → state.
};

Store loadStore(const std::filesystem::path& file);
bool saveStore(const Store& store, const std::filesystem::path& file);
// Records an unlock; returns true when it was not previously recorded.
bool recordUnlock(Store& store, const std::string& game_id, const std::string& ach_key, uint64_t at, std::string_view source);
// Updates cached native_list entries; returns true when the list changed.
bool setNativeList(Store& store, const std::string& game_id, std::vector<xex_achievements::Achievement> entries);

// SPEC v1 RL_SESSION channel messages.
struct Message {
    enum class Type { unknown, hello, native_list, native, event, unlock, progress, save_loaded, casual, presence, list_ok, broken };
    Type type = Type::unknown;
    uint32_t id = 0;
    std::string name; // event name, game id, casual reason, or presence text.
    std::string console, version;
    bool memory = false, earlier = false;
    std::vector<xex_achievements::Achievement> native_list;
};
std::optional<Message> parseMessage(std::string_view json_line);
std::string buildQuietMessage();
// Builds the SPEC v1 {"t":"list",...} message with memory triggers (and optional rich presence).
// Returns empty string when no memory triggers or rich presence exist.
std::string buildListMessage(const std::vector<recomp::Achievement>& achievements, const std::set<uint32_t>& unlocked,
                             std::string_view rich_presence = {});

// Complete resolution of a recomp game's achievements for UI, toasts and RL_SESSION.
struct Target {
    std::string game_id;
    std::string pack_id;
    // Keep single-game records compatible. A shared install can contain independent schemas.
    std::string storeKey() const {
        return pack_id.empty() ? game_id : "pack:" + std::to_string(game_id.size()) + ":" + game_id + ":" + pack_id;
    }
    std::string origin;
    std::string title_id;
    std::string achievements_folder;
    std::filesystem::path install_folder;
    std::vector<std::filesystem::path> input_paths;
    std::string manifest_json;
    recomp::System system = recomp::hostSystem();
    std::filesystem::path config_dir; // <config>/recomps (holds lists/, xex-cache/, achievements-store.json).
    std::string language = "english";
    bool search_user_roots = true;
    std::vector<std::filesystem::path> extra_roots;
};

struct Resolved {
    bool found = false;
    std::string title_id;
    std::vector<recomp::Achievement> definitions;
    std::string rich_presence;
    std::vector<std::filesystem::path> unlock_files;
    SteamAchievements achievements;
};

// Resolve native engine IDs and named events into schema IDs. Memory IDs are already canonical.
std::string schemaKey(const std::vector<recomp::Achievement>& defs, const std::string& key, std::string_view source);
Resolved resolve(const Target& target, const Store* store = nullptr);
} // namespace recomp_achievements
