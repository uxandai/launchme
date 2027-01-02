#pragma once
// Native, offline, read-only save progress readers ("Gdzie skończyłeś"): loads declarative
// per-game JSON definitions (res/save_resume/games/*.json bundled into assets/save_resume/catalog.json,
// plus optional user overrides in <config>/save_resume/*.json), decodes local save files through
// generic engine/container decoders, and extracts the active mission or location, subtitle,
// compact stats row and structured narrative facts (for optional cached AI synopsis).
// Pure library code (no UI, no network); safe to call on worker threads.
#include "../model/game.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace save_resume {

struct Entry {
    std::string game_id;             // Slug from the game's JSON definition ("hollow_knight", "disco_elysium", ...).
    std::wstring title;              // Mission or area name.
    std::wstring detail;             // Optional shorter offline subtitle (e.g. active objective, day/time, Shade).
    std::vector<std::wstring> stats; // Compact stats row (e.g. level, currency, progress, HP, playtime).
    uint64_t saved_at = 0;           // Save file mtime as Unix seconds (0 if unknown).
    uint64_t save_size = 0;          // Save file size in bytes (part of AI synopsis cache key).
    std::wstring synopsis;           // Optional AI-generated 1-2 sentence story recap (cached per save).
    std::vector<std::wstring> facts; // Clean offline facts extracted from the save for the AI synopsis prompt.

    bool empty() const { return title.empty() && detail.empty() && synopsis.empty() && stats.empty(); }
    bool operator==(const Entry&) const = default;
};

struct SupportedGame {
    std::string id;
    std::wstring name;
    std::vector<uint32_t> steam_app_ids;
    std::vector<std::wstring> aliases;
    std::string format;

    uint32_t steamAppId() const { return steam_app_ids.empty() ? 0u : steam_app_ids.front(); }
};

// Every game in the active catalog (bundled catalog.json + optional user JSON overrides).
std::span<const SupportedGame> catalog();

// Reloads the catalog from an explicit bundled catalog.json or games/ directory and an optional
// user overrides directory (<config>/save_resume/). Pass empty paths to use default discovery.
void loadCatalog(const std::filesystem::path& bundled_path = {},
                 const std::filesystem::path& user_override_dir = {});

// Configures the user override directory (<config>/save_resume/) and reloads the catalog.
void setUserCatalogDirectory(const std::filesystem::path& user_override_dir);

// Which supported game (if any) this library entry corresponds to, by Steam AppID or title alias.
const SupportedGame* match(const Game& game);
const SupportedGame* findById(std::string_view id);

// Reads the newest save for the supported game on this computer; nullopt when absent or unreadable.
// Optional `roots` overrides default OS/Proton save folders (for tests).
std::optional<Entry> readForGame(std::string_view id, const std::vector<std::filesystem::path>& roots = {},
                                 std::optional<uint64_t> steam_account = std::nullopt);
std::optional<Entry> readForGame(const Game& game, const std::vector<std::filesystem::path>& roots = {});

// Direct single-file parser using the loaded JSON rule for `id` (exposed for unit tests & diagnostics).
std::optional<Entry> parseFileForGame(std::string_view id, const std::filesystem::path& file);

// Direct single-file helpers kept for unit tests and backwards compatibility.
std::optional<Entry> parseHollowKnightFile(const std::filesystem::path& file);
std::optional<Entry> parseSilksongFile(const std::filesystem::path& file);
std::optional<Entry> parseEsotericEbbFile(const std::filesystem::path& file);

// Low-level Team Cherry AES-256-ECB + .NET BinaryFormatter string helpers (also used by tests).
std::optional<std::string> decryptTeamCherrySave(std::string_view bytes);
std::string encryptTeamCherrySave(std::string_view json_utf8);

} // namespace save_resume
