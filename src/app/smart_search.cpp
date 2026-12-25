// What a typed text finds among games, the same in every field: Szukaj (finder.cpp), the library's and the desktop
// window's own fields, Ctrl+K and the phone. Titles first, in any word order; then what the game index knows (another
// title, the series, genres and tags, the studio); titles typed with mistakes when little or nothing else answers.
#include "launcher.hpp"

#include <algorithm>

namespace {
// Lower is nearer.
constexpr int title_rank = 0, series_rank = 10, label_rank = 11, studio_rank = 12, similar_rank = 20;
constexpr int few = 3;           // With fewer real answers, titles one mistake away stand below them.
constexpr size_t longest_note = 30;

std::wstring shortened(std::wstring text) {
    if (text.size() <= longest_note) return text;
    text.resize(longest_note - 1);
    while (!text.empty() && text.back() == L' ') text.pop_back();
    return text + L'…';
}
}

std::unordered_map<std::string, game_index::Reason> Launcher::searchReasons(const std::wstring& typed) const {
    if (!game_index_) return {};
    return game_index_->read([&](const game_index::Index& index) { return index.reasons(typed); });
}

Launcher::FoundGames Launcher::findGames(const std::wstring& typed, std::span<const Game> games, const std::function<bool(const Game&)>& offered, size_t most, bool recent_first) const {
    FoundGames out;
    const auto query = title_finder::query(typed);
    if (query.empty()) return out;
    titles_used_ = GetTickCount64();
    auto reasons = searchReasons(typed);
    struct Hit { int rank; size_t index; };
    std::vector<Hit> hits;
    int titled = 0;
    for (size_t i = 0; i < games.size(); ++i) {
        const auto& game = games[i];
        if (!offered(game)) continue;
        const auto title = folded_titles_.at(i, game.name);
        int rank = -1;
        if (const int score = title_finder::match(title.text, title.bits, query)) rank = title_rank + (4 - score) * 2;
        if (rank < 0 && !reasons.empty())
            if (const auto reason = reasons.find(gameKey(game)); reason != reasons.end()) {
                using By = game_index::Because;
                rank = reason->second.by == By::alias ? title_rank + (4 - reason->second.score) * 2 + 1 :
                       reason->second.by == By::series ? series_rank : reason->second.by == By::label ? label_rank : studio_rank;
                out.reasons.emplace(reason->first, std::move(reason->second));
            }
        if (rank < 0) continue;
        if (rank < series_rank) ++titled;
        hits.push_back({rank, i});
    }
    if (titled < few && query.compact.size() >= 4) {
        // Nothing answers: any title alike. A few do: only what is one mistake away.
        std::vector<Hit> alike;
        int nearest = hits.empty() ? title_finder::nearness(2, title_finder::kinds) : title_finder::nearness(1, 2);
        for (size_t i = 0; i < games.size(); ++i) {
            if (!offered(games[i])) continue;
            const auto title = folded_titles_.at(i, games[i].name);
            const int closeness = title_finder::similar(title.text, title.bits, query, title_finder::mistakesIn(nearest));
            if (!closeness || closeness > nearest || (!hits.empty() && title_finder::match(title.text, title.bits, query))) continue;
            // Two mistakes are of no interest next to one.
            nearest = std::min(nearest, title_finder::nearness(title_finder::mistakesIn(closeness), title_finder::kinds));
            alike.push_back({closeness, i});
        }
        for (const auto& one : alike) {
            if (one.rank > nearest || out.reasons.contains(gameKey(games[one.index]))) continue;
            out.similar.insert(gameKey(games[one.index]));
            hits.push_back({similar_rank + one.rank, one.index});
        }
    }
    out.total = hits.size();
    const size_t shown = std::min(hits.size(), most);
    std::partial_sort(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(shown), hits.end(), [&](const Hit& a, const Hit& b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        const auto &first = games[a.index], &second = games[b.index];
        if (recent_first && first.last_played != second.last_played) return first.last_played > second.last_played;
        if (a.rank > similar_rank && first.name.size() != second.name.size()) return first.name.size() < second.name.size(); // "Final Fantasy" before its collections.
        const int order = compareTitles(first.name, second.name);
        return order ? order < 0 : a.index < b.index;
    });
    out.games.reserve(shown);
    for (size_t i = 0; i < shown; ++i) out.games.push_back(&games[hits[i].index]);
    return out;
}

// A field over a list: what answers stays, in the list's own order.
void Launcher::keepFound(std::vector<Game>& games, const std::wstring& typed) const {
    const auto query = title_finder::query(typed);
    if (query.empty()) return;
    titles_used_ = GetTickCount64();
    const auto reasons = searchReasons(typed);
    std::vector<int> closeness(games.size());
    bool any = false;
    for (size_t i = 0; i < games.size(); ++i) {
        const auto title = folded_titles_.at(i, games[i].name);
        closeness[i] = title_finder::match(title.text, title.bits, query) || reasons.contains(gameKey(games[i])) ? 1 : 0;
        any = any || closeness[i];
    }
    if (!any) {
        int nearest = title_finder::nearness(2, title_finder::kinds);
        for (size_t i = 0; i < games.size(); ++i) {
            const auto title = folded_titles_.at(i, games[i].name);
            closeness[i] = title_finder::similar(title.text, title.bits, query, title_finder::mistakesIn(nearest));
            if (closeness[i]) nearest = std::min(nearest, title_finder::nearness(title_finder::mistakesIn(closeness[i]), title_finder::kinds));
        }
        for (auto& one : closeness) if (one > nearest) one = 0;
    }
    size_t at = 0;
    std::erase_if(games, [&](const Game&) { return !closeness[at++]; });
}

// Why a game stands in the results, when its title does not show it.
std::wstring Launcher::searchNote(const Game& game) const {
    const auto key = gameKey(game);
    if (search_similar_.contains(key)) return tr(L"Podobny tytuł");
    const auto found = search_reasons_.find(key);
    if (found == search_reasons_.end()) return {};
    using By = game_index::Because;
    const auto& name = found->second.name;
    switch (found->second.by) {
    case By::alias: return shortened(name);
    case By::series: return shortened(std::wstring(tr(L"Z serii: ")) + name);
    case By::studio: return shortened(name);
    case By::label: break;
    }
    std::wstring text;
    for (size_t from = 0; from <= name.size();) { // " · " between them.
        const auto end = std::min(name.find(L" · ", from), name.size());
        text += (text.empty() ? L"" : L" · ") + game_index::genreLabel(name.substr(from, end - from), i18n::english());
        from = end + 3;
    }
    return shortened(text);
}

void Launcher::updateSearch(bool typed) {
    search_dirty_ = false;
    // Another letter over the same library: its tiles are as they were.
    if (!typed || !search_library_ready_) {
        indexVersions();
        grouped_library_ = collapsedLibrary();
        search_library_ = {};
        if (appsShown()) { // The apps are found too, though Wszystkie gry leaves them out.
            search_library_ = grouped_library_;
            for (const auto& game : public_library_) if (appEntry(game)) search_library_.push_back(game);
        }
        search_library_ready_ = true;
    }
    auto found = findGames(search_query_, search_library_.empty() ? grouped_library_ : search_library_, [&](const Game& game) { return isGame(game) && (private_shelf_ || game.visibility == GameVisibility::public_game); }, search_most);
    search_results_.clear();
    search_results_.reserve(found.games.size());
    for (const auto* game : found.games) search_results_.push_back(*game);
    search_total_ = found.total;
    search_reasons_ = std::move(found.reasons);
    search_similar_ = std::move(found.similar);
    // A typed change starts from the top; a rebuild in the background (scans, resolved names, art)
    // keeps the cards, the scroll and the focus on its game (rebuildCards keys them by the query).
    if (search_query_ != search_shown_query_) grid_scroll_ = 0;
    search_shown_query_ = search_query_;
    rebuildCards(false);
    finderBuild();
}

// The search is over: nothing of it stays in memory.
void Launcher::releaseSearch() {
    if (folded_titles_.size() && GetTickCount64() - titles_used_ > 20000) folded_titles_.clear();
    if (screen_ == ScreenMode::search || !search_library_ready_ || screen_ == ScreenMode::details) return;
    search_library_ = {}; search_library_ready_ = false;
}
