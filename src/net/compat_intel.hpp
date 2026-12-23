#pragma once
// Linux compatibility intelligence:
// 1. Heroic community known-fixes.json: per-game env_variables, winetricks verbs, and run_in_prefix
//    redistributables (cached 24h atomically in <config>/cache/known_fixes.json).
// 2. AreWeAntiCheatYet database: anti-cheat status on Linux/Proton by Steam AppID, Epic namespace,
//    or normalized title, with single-player exceptions (e.g. GTA V story mode vs GTA Online).
#include "../model/game.hpp"
#include "http.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace compat_intel {

inline constexpr const wchar_t* known_fixes_url =
    L"https://raw.githubusercontent.com/Heroic-Games-Launcher/known-fixes/main/known_fixes.json";
inline constexpr const wchar_t* anticheat_url =
    L"https://raw.githubusercontent.com/Starz0r/AreWeAntiCheatYet/master/games.json";
inline constexpr uint64_t cache_ttl_seconds = 24ull * 3600;

struct KnownFix {
    std::string title;
    std::map<std::string, std::string> env_variables; // Booleans/numbers coerced to text.
    std::vector<std::string> winetricks;
    std::vector<std::string> run_in_prefix; // Safe relative paths inside the game install directory.
    std::string wiki_link;

    bool hasPrefixFixes() const { return !winetricks.empty() || !run_in_prefix.empty(); }
};

struct KnownFixesDb {
    std::map<std::string, KnownFix> epic;
    std::map<std::string, KnownFix> gog;
    std::map<std::string, KnownFix> amazon;

    static std::optional<KnownFixesDb> parse(std::string_view json_text);
    const KnownFix* find(GameSource source, std::string_view app_id) const;
};

enum class AntiCheatStatus { unknown, supported, running, planned, broken, denied };

struct AntiCheatInfo {
    std::string slug;
    std::wstring name;
    AntiCheatStatus status = AntiCheatStatus::unknown;
    std::vector<std::wstring> anticheats;
    std::wstring online_only; // Non-empty when story/offline mode still plays (e.g. "GTA Online").
    std::string reference;

    bool blocksLinuxPlay() const {
        return online_only.empty() && (status == AntiCheatStatus::broken || status == AntiCheatStatus::denied);
    }
};

struct AntiCheatQuery {
    uint32_t steam_app_id = 0;
    std::string epic_namespace;
    std::wstring title;
};

struct AntiCheatDb {
    struct Entry {
        AntiCheatInfo info;
        uint32_t steam_app_id = 0;
        std::string epic_namespace;
        std::string epic_slug;
        std::string normalized_title;
    };
    std::vector<Entry> entries;

    static std::optional<AntiCheatDb> parse(std::string_view json_text);
    std::optional<AntiCheatInfo> resolve(const AntiCheatQuery& query) const;
};

using Transport = std::function<HttpResponse(const std::wstring& url)>;

// Refreshes cached JSON atomically when missing or older than 24 h; returns parsed DB.
std::optional<KnownFixesDb> loadKnownFixes(const std::filesystem::path& cache_file, bool allow_network, Transport transport = nullptr);
std::optional<AntiCheatDb> loadAntiCheatDb(const std::filesystem::path& cache_file, bool allow_network, Transport transport = nullptr);

std::wstring statusBadgeLabel(const AntiCheatInfo& info);
inline bool blocked(const AntiCheatInfo& info) { return info.status == AntiCheatStatus::broken || info.status == AntiCheatStatus::denied; }

} // namespace compat_intel
