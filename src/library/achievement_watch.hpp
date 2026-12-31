#pragma once
// Which achievements earned in a running game are new (src/app/achievement_toasts.cpp, achievement_sources.cpp), and
// where a game's come from. A list may arrive late with years of old unlocks (a Steam game's first run on a computer,
// a store that did not answer before), so their own times decide, not only what was known before.
#include "steam_achievements.hpp"

#include <set>

namespace achievement_watch {
enum class Source {
    none,
    local,    // A DRM-free game's saves on this computer (local_achievements.hpp).
    recomp,   // Recomp Achievements: RL_SESSION channel, recomplauncher.json lists, default.xex & ReXGlue .toml.
    steam,    // The Steam client's own file.
    aurelia,  // A game Aurelia runs without the Steam client: Steam's list, asked for.
    gog,      // comet says the name the moment it is earned; the list only gives its picture and description.
    epic, xbox, retro,
    trophies  // RPCS3 and shadPS4: their files, read by the achievements plugin.
};

// How often a list is asked for while the game runs; 0: once, at its start.
constexpr uint64_t every(Source source) {
    switch (source) {
    case Source::aurelia: return 20000;
    case Source::epic: case Source::xbox: case Source::retro: return 60000;
    case Source::trophies: return 10000;
    default: return 0;
    }
}
constexpr bool byList(Source source) { return source == Source::gog || every(source) != 0; }

// A store's clock against this computer's: once an earlier list is known, unlocks this much before the start count.
inline constexpr uint64_t clock_slack = 600;

// `known`: the ids seen at the last look; `since`: when the game started (Unix time). An unlock without a time
// is new only when the file was already there (`had_file`).
inline std::vector<const SteamAchievement*> fresh(const SteamAchievements& list, const std::set<std::string>& known, uint64_t since, bool had_file) {
    std::vector<const SteamAchievement*> result;
    for (const auto& item : list.items)
        if (item.achieved && !item.kept && !known.contains(item.id) && (item.unlocked_at ? item.unlocked_at >= since : had_file)) result.push_back(&item);
    return result;
}
}
