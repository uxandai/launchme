#pragma once
// Native, offline, read-only save progress readers ("Gdzie skończyłeś"): extracts the active
// mission or location, an optional short subtitle and a compact row of stats straight from local
// save files. Pure library code (no UI, no network); safe to call on worker threads.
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
    std::string game_id;             // "hollow_knight", "silksong", "esoteric_ebb"
    std::wstring title;              // Mission or area name.
    std::wstring detail;             // Optional shorter subtitle (e.g. day/time, active objective, Shade).
    std::vector<std::wstring> stats; // Compact stats row (e.g. level, currency, progress, HP, playtime).
    uint64_t saved_at = 0;           // Save file mtime as Unix seconds (0 if unknown).

    bool empty() const { return title.empty() && detail.empty() && stats.empty(); }
    bool operator==(const Entry&) const = default;
};

struct SupportedGame {
    const char* id = "";
    const wchar_t* name = L"";
    uint32_t steam_app_id = 0;
};

// Every game with a built-in native save reader.
std::span<const SupportedGame> catalog();

// Which supported game (if any) this library entry corresponds to, by Steam AppID or title.
const SupportedGame* match(const Game& game);
const SupportedGame* findById(std::string_view id);

// Reads the newest save for the supported game on this computer; nullopt when absent or unreadable.
// Optional `roots` overrides default OS/Proton save folders (for tests).
std::optional<Entry> readForGame(std::string_view id, const std::vector<std::filesystem::path>& roots = {});
std::optional<Entry> readForGame(const Game& game, const std::vector<std::filesystem::path>& roots = {});

// Direct single-file parsers (exposed for unit tests and diagnostics).
std::optional<Entry> parseHollowKnightFile(const std::filesystem::path& file);
std::optional<Entry> parseSilksongFile(const std::filesystem::path& file);
std::optional<Entry> parseEsotericEbbFile(const std::filesystem::path& file);

// Low-level Team Cherry AES-256-ECB + .NET BinaryFormatter string helpers (also used by tests).
std::optional<std::string> decryptTeamCherrySave(std::string_view bytes);
std::string encryptTeamCherrySave(std::string_view json_utf8);

} // namespace save_resume
