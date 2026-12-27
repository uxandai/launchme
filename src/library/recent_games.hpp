#pragma once
#include "../model/game.hpp"
#include <algorithm>
#include <map>
#include <vector>

namespace recent_games {
inline std::string historyKey(const Game& game, uint64_t steam_account, const std::string& gog_account, const std::string& epic_account = {}) {
    const auto key = gameKey(game);
    if (!isGame(game) || key.empty()) return {};
    if (game.source == GameSource::steam) return "steam-user:" + std::to_string(steam_account) + '/' + key;
    if (game.source == GameSource::gog && !gog_account.empty()) return "gog-user:" + gog_account + '/' + key;
    if (game.source == GameSource::epic) {
        const auto& id = !game.epic_player.empty() ? game.epic_player.get() :
                         !game.account_id.empty() ? game.account_id.get() : epic_account;
        if (!id.empty()) return "epic-user:" + id + '/' + key;
    }
    return "local/" + key;
}
inline void apply(std::vector<Game>& games, const std::map<std::string, uint64_t>& history, uint64_t steam_account, const std::string& gog_account,
                  const std::string& epic_account = {}, const std::map<std::string, std::vector<std::string>>& epic_owners = {}) {
    for (auto& game : games) {
        if (game.source == GameSource::epic) {
            if (const auto owners = epic_owners.find(game.source_id); owners != epic_owners.end()) {
                const auto key = gameKey(game);
                for (const auto& owner : owners->second) {
                    const auto played = history.find("epic-user:" + owner + '/' + key);
                    if (played != history.end()) game.last_played = std::max(game.last_played, played->second);
                }
                continue;
            }
        }
        const auto found = history.find(historyKey(game, steam_account, gog_account, epic_account));
        if (found != history.end()) game.last_played = std::max(game.last_played, found->second);
    }
}
}
