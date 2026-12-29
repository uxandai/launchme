// "Otwieraj kolekcje na ekranie głównym": a console's or a store's tile does not lead to the library but turns its own row
// into that list: a Back tile, the games, and at the end the way to the whole library. The row's category lends its
// place (its games are swapped and given back), so every layout draws it as any other row.
#include "launcher.hpp"
#include "launcher_internal.hpp"

#include <algorithm>

namespace {
constexpr size_t most_games = 24, most_on_blade = 300; // The rest: the last tile, the whole library.
std::string insideKey(const Game& tile) {
    if (tile.kind == GameKind::category) return "collection:" + tile.source_id;
    return tile.kind == GameKind::platform ? "platform:" + text_encoding::utf8Lenient(tile.platform) : "store:" + std::to_string(static_cast<int>(tile.source));
}
}

bool Launcher::homeInsideOpen() const { return !home_inside_.category.empty(); }

// The games behind the tile, in the row's order: the last played first, then the installed ones.
std::vector<Game> Launcher::homeInsideGames(const Game& tile) const {
    std::vector<Game> games;
    if (tile.kind == GameKind::platform) { if (const auto* found = consoleGames(tile.platform)) games = *found; }
    else if (tile.kind == GameKind::pc_platform) games = pcSourceGames(platformSource(tile.source));
    else if (tile.kind == GameKind::category) { if (const auto* found = findCategory(tile.source_id)) games = found->games; }
    std::erase_if(games, [&](const Game& game) { return !isGame(game) || locallyHidden(game); });
    std::stable_sort(games.begin(), games.end(), [](const Game& a, const Game& b) {
        return a.last_played != b.last_played ? a.last_played > b.last_played : a.installed && !b.installed;
    });
    const bool showcase = settings_.home_layout == AppSettings::HomeLayout::showcase; // One game at a time: a long row costs nothing.
    if (showcase) showcaseSort(games); // By date all of them, not the last played ones alone.
    const size_t most = showcase || settings_.home_layout == AppSettings::HomeLayout::blades ? most_on_blade : most_games;
    if (games.size() > most) games.resize(most);
    return games;
}

// Puts the list in the row's place; false: the row or the games are gone.
bool Launcher::homeInsideApply() {
    auto& inside = home_inside_;
    const auto category = std::find_if(categories_.begin(), categories_.end(), [&](const Category& one) { return one.id == inside.category; });
    if (category == categories_.end()) return false;
    const auto tile = std::find_if(category->games.begin(), category->games.end(), [&](const Game& game) { return game.kind == inside.tile.kind && insideKey(game) == insideKey(inside.tile); });
    if (tile == category->games.end()) return false;
    auto games = homeInsideGames(*tile);
    if (games.empty()) return false;
    inside.tile = *tile;
    inside.at = static_cast<size_t>(tile - category->games.begin());
    if (settings_.home_layout != AppSettings::HomeLayout::blades) { // Its blade closes by itself.
        Game back;
        back.kind = GameKind::back;
        back.name = tr(L"Wstecz");
        back.platform = category->title;
        games.insert(games.begin(), std::move(back));
        games.push_back(inside.tile); // The whole library.
    } else if (games.size() >= most_on_blade) games.push_back(inside.tile);
    inside.title = category->title;
    category->title = inside.tile.name;
    inside.games = std::exchange(category->games, std::move(games));
    return true;
}

bool Launcher::homeInsideEnter(GameKind kind, const std::wstring& platform, GameSource source) {
    if ((!settings_.home_inside && !bladesActive()) || homeInsideOpen() || desktop_mode_ || screen_ != ScreenMode::shelves || xmbActive() || snitchActive()) return false;
    const auto focused = selected_ < cards_.size() ? cards_[selected_].game : Game{};
    if (focused.kind != kind || (kind == GameKind::platform ? focused.platform != platform : kind == GameKind::pc_platform && focused.source != source)) return false; // Asked for from elsewhere.
    const auto row = std::find_if(categories_.begin(), categories_.end(), [&](const Category& one) {
        return std::any_of(one.games.begin(), one.games.end(), [&](const Game& game) { return game.kind == kind && insideKey(game) == insideKey(focused); });
    });
    if (row == categories_.end()) return false;
    home_inside_ = {};
    home_inside_.category = row->id;
    home_inside_.tile = focused;
    if (!homeInsideApply()) { home_inside_ = {}; return false; }
    homeInsideShow(static_cast<size_t>(row - categories_.begin()), bladesActive() ? 0 : 1); // The first game, right of Back.
    audio_.drawer();
    return true;
}

void Launcher::homeInsideRestore() {
    auto inside = std::exchange(home_inside_, {});
    for (auto& category : categories_)
        if (category.id == inside.category && !inside.games.empty()) {
            category.games = std::move(inside.games);
            category.title = std::move(inside.title);
            category.selected = std::min(inside.at, category.games.size() - 1);
        }
}

// Back to the tile it was opened from.
bool Launcher::homeInsideLeave() {
    if (!homeInsideOpen() || screen_ != ScreenMode::shelves) return false;
    const auto row = std::find_if(categories_.begin(), categories_.end(), [&](const Category& one) { return one.id == home_inside_.category; });
    if (row == categories_.end()) { home_inside_ = {}; return false; }
    const auto index = static_cast<size_t>(row - categories_.begin());
    const auto at = home_inside_.at;
    homeInsideRestore();
    homeInsideShow(index, at);
    return true;
}

void Launcher::homeInsideShow(size_t category, size_t tile) {
    categories_[category].selected = tile;
    if (!flixActive() && !metroActive()) category_ = category;
    category_titles_.clear();
    for (size_t i = 0; i < categories_.size(); ++i) category_titles_.push_back(i ? categories_[i].title : firstRowTitle());
    rebuildCards(true);
    if (flixActive()) {
        for (size_t row = 0; row < flix_rows_.size(); ++row) if (flix_rows_[row].category == category) { flixFocus(row, tile); break; }
    } else if (metroActive()) {
        for (const auto& page : metro_pages_) // Logo pages and an opened row show their tiles in the row's own order.
            if (page.category == category && page.count) { metroFocus(page.begin + std::min(tile, page.count - 1)); break; }
    } else focusCard(tile, false);
    InvalidateRect(hwnd_, nullptr, FALSE);
}
