// "Zagraj w to" (the home screen's row "discovery"): games not played yet, from every store, each with the
// reason it is there (src/library/play_next.hpp). The game index is large, so the choice is made on a
// worker: once a day, and again while the index still knew too little to say why.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/play_next.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>
#include <unordered_map>

namespace {
constexpr uint64_t settle_ms = 4000;       // After the start: the library and the index come first.
constexpr uint64_t again_ms = 10 * 60000;  // The index grows in the background: another look for reasons.
}

void Launcher::tickPlayNext() {
    if (play_next_busy_ || !settings_.show_discovery_row || !game_index_ || !game_index_->loaded() || !runtime_started_ || scanning_ ||
        game_index_dirty_ || public_library_.empty()) return;
    const auto now = GetTickCount64();
    if (now < play_next_at_) return;
    if (!play_next_at_) { play_next_at_ = now + settle_ms; return; }
    const auto local = local_time_();
    const int day = local.wYear * 10000 + local.wMonth * 100 + local.wDay;
    const bool vague = std::count_if(play_next_.begin(), play_next_.end(), [](const auto& pick) { return pick.reason != play_next::Reason::unplayed; }) < 4;
    if (day == play_next_day_ && !vague) return;
    play_next_at_ = now + again_ms;
    std::vector<play_next::Candidate> candidates;
    std::vector<std::pair<uint64_t, std::string>> played;
    for (const auto& game : public_library_) {
        if (!isGame(game) || appEntry(game) || game.kind == GameKind::catalog || game.visibility != GameVisibility::public_game ||
            locallyHidden(game) || placeholderGameName(game.name)) continue;
        auto key = gameKey(game);
        if (key.empty()) continue;
        if (game.last_played) played.emplace_back(game.last_played, std::move(key));
        else if (!gamePlaytime(game).value_or(0)) candidates.push_back({std::move(key), game.installed});
    }
    if (candidates.empty()) { play_next_day_ = day; play_next_.clear(); return; }
    std::sort(played.begin(), played.end(), std::greater<>());
    std::vector<std::string> recent;
    for (size_t i = 0; i < played.size() && i < 4; ++i) recent.push_back(std::move(played[i].second));
    play_next_busy_ = true;
    runOnWorker([index = game_index_, candidates = std::move(candidates), recent = std::move(recent), day, seconds = unix_time::now()] {
        // More than the row shows: some leave it when they are played or hidden.
        return index->read([&](const game_index::Index& value) { return play_next::choose(value, candidates, recent, day, seconds, play_next::limit * 2); });
    }, [day](Launcher& app, std::optional<std::vector<play_next::Pick>> picks) {
        app.play_next_busy_ = false;
        if (!picks) return;
        app.play_next_day_ = day;
        if (*picks == app.play_next_) return;
        app.play_next_ = std::move(*picks);
        app.refreshRecentGames();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

std::vector<Game> Launcher::playNextGames() const {
    std::vector<Game> games;
    if (play_next_.empty()) { // Not chosen yet: the first ones in the library.
        if (!steam_rows_available_) return games;
        for (const auto& game : installed_library_)
            if (!locallyHidden(game) && !game.last_played && (game.installed || game.installation.active() || settings_.show_uninstalled) && games.size() < play_next::limit) games.push_back(game);
        return games;
    }
    std::unordered_map<std::string, const Game*> library;
    for (const auto& game : public_library_) if (isGame(game) && !game.last_played) library.emplace(gameKey(game), &game);
    for (const auto& pick : play_next_) {
        if (games.size() >= play_next::limit) break;
        if (const auto found = library.find(pick.key); found != library.end()) games.push_back(*found->second);
    }
    return games;
}

std::wstring Launcher::playNextReason(const Game& game) const {
    if (play_next_.empty() || category_ >= categories_.size() || categories_[category_].id != "discovery") return {};
    const auto key = gameKey(game);
    const auto found = std::find_if(play_next_.begin(), play_next_.end(), [&](const auto& pick) { return pick.key == key; });
    return found == play_next_.end() ? std::wstring{} : play_next::text(*found);
}
