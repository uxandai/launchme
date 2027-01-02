#pragma once
#include "../library/rawg.hpp"
#include "../library/metadata_sources.hpp"
#include "../library/identification_title.hpp"
#include <algorithm>

namespace rawg_identification {
inline int score(std::wstring_view title, const rawg::Candidate& game) {
    int best = metadata_sources::titleScore(title, game.name);
    for (const auto& alias : game.aliases)
        best = std::max(best, metadata_sources::titleScore(title, alias));
    return best;
}

// Reuse an unambiguous alias from previously identified games, including cached RAWG responses.
inline std::wstring titleFor(std::wstring_view input, const rawg::Map& games) {
    const auto title = identification::searchTitle(input);
    const auto wanted = ratings::normalizedTitle(title);
    if (wanted.empty()) return title;
    const rawg::Metadata* match = nullptr;
    for (const auto& [key, game] : games) {
        if (ratings::normalizedTitle(game.name) == wanted) return game.name;
        if (std::none_of(game.aliases.begin(), game.aliases.end(),
                         [&](const auto& alias) { return ratings::normalizedTitle(alias) == wanted; })) continue;
        if (match && match->id != game.id) return title;
        match = &game;
    }
    return match ? match->name : title;
}

// Only interactive lookups may consult details for an uncertain match. Limit the cost to two requests.
inline rawg::Search search(const std::wstring& title, const std::wstring& key, bool manual,
                           const rawg::Get& get = httpGetPrivate) {
    auto result = rawg::search(title, key, get);
    auto& games = result.games;
    if (manual && !games.empty() && std::none_of(games.begin(), games.end(),
            [&](const auto& game) { return score(title, game) >= 930; })) {
        for (size_t i = 0; i < std::min<size_t>(2, games.size()); ++i) {
            const auto details = rawg::fetch(games[i].id, key, get);
            if (!details.data) break;
            for (const auto& alias : details.data->aliases)
                if (std::find(games[i].aliases.begin(), games[i].aliases.end(), alias) == games[i].aliases.end())
                    games[i].aliases.push_back(alias);
            if (score(title, games[i]) >= 930) break;
        }
    }
    // Preserve RAWG's ranking except for strong title or alias matches.
    std::stable_partition(games.begin(), games.end(), [&](const auto& game) { return score(title, game) >= 930; });
    return result;
}
}
