#pragma once
// Which achievements of a running Steam game are new (src/app/achievement_toasts.cpp). The client's file may
// arrive late with years of old unlocks (the first run on a computer), so their own times decide, not only
// what was known before.
#include "steam_achievements.hpp"

#include <set>

namespace achievement_watch {
// `known`: the ids seen at the last look; `since`: when the game started (Unix time). An unlock without a time
// is new only when the file was already there (`had_file`).
inline std::vector<const SteamAchievement*> fresh(const SteamAchievements& list, const std::set<std::string>& known, uint64_t since, bool had_file) {
    std::vector<const SteamAchievement*> result;
    for (const auto& item : list.items)
        if (item.achieved && !known.contains(item.id) && (item.unlocked_at ? item.unlocked_at >= since : had_file)) result.push_back(&item);
    return result;
}
}
