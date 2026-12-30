// Szukaj in the TV mode (src/ui/finder_view.hpp, finder_renderer.cpp): the games of the library and, beside them, the
// collections and consoles, the launcher's own places, single settings, friends and the store. The games stay the
// cards of the screen (search_results_), so their menu, their launch and their details work as anywhere else; the
// rows here point at a card or at something of their own.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../friends/friend_networks.hpp"
#include "../library/search.hpp"
#include "../library/steam_stats.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>

using desktop_ui::QuickItem;
namespace glyph = desktop_ui::glyph;

namespace {
// How many of each show under Wszystko; its own chip shows them all.
constexpr std::array<size_t, finder::group_count> shown_of = {0, 5, 3, 3, 3, 3, 1};
constexpr const wchar_t* group_names[finder::group_count] = {L"Wszystko", L"Gry", L"Kolekcje", L"Miejsca", L"Ustawienia", L"Znajomi", L"Sklepy"};
constexpr float wheel_step = 92;
}

bool Launcher::finderShown() const { return screen_ == ScreenMode::search && !desktopActive(); }
finder::Layout Launcher::finderLayout() const {
    const auto view = renderer_.viewport();
    finder::Layout layout{view.width, view.height};
    if (settings_.search_look == AppSettings::SearchLook::covers) {
        layout.aspect = finderAspect();
        layout.covers = finder_.covers;
    }
    return layout;
}
float Launcher::finderAspect() const { return libraryGridLandscape() ? landscape_grid::aspect : libraryGridPosters() ? 2.0f / 3.0f : 1.0f; }
// The focused row, when it is not a game.
const QuickItem* Launcher::finderItem() const {
    if (!finderShown() || recentSearchesShown() || finder_.focus < 0 || finder_.focus >= static_cast<int>(finder_.rows.size())) return nullptr;
    const auto& row = finder_.rows[static_cast<size_t>(finder_.focus)];
    return row.item >= 0 ? &finder_.items[static_cast<size_t>(row.item)] : nullptr;
}
bool Launcher::finderActions() const { return finderShown() && finder_.action >= 0 && finderLayout().hasPreview(); }

void Launcher::finderOpened() {
    finder_ = {};
    quick_hits_.clear(); // Values and the language may have changed since: indexed again on the first letters.
    if (runtime_started_ && friends_.friends.empty() && profileAllows(profiles::Action::friends)) loadFriends();
}

// What matches besides the games, best first within each group.
// `alike`: names typed with mistakes too.
std::vector<QuickItem> Launcher::finderItems(const std::wstring& typed, bool alike) {
    std::vector<QuickItem> items;
    const auto words = title_finder::query(typed);
    const auto& query = words.text;
    if (query.empty()) return items;
    struct Found { int score; QuickItem item; };
    std::vector<Found> found;
    const auto matched = [&](const std::wstring& title) {
        const auto folded = foldGameTitle(title);
        if (const int score = titleMatch(folded, query)) return score;
        return alike && title_finder::similar(folded, title_finder::letters(folded), words, 1) ? 1 : 0;
    };
    const auto offer = [&](QuickItem::Kind kind, const std::wstring& title, std::wstring detail, wchar_t icon, std::string target) {
        const int score = matched(title);
        if (!score || std::any_of(found.begin(), found.end(), [&](const Found& one) { return one.item.target == target; })) return;
        QuickItem item;
        item.kind = kind; item.title = title; item.detail = std::move(detail); item.icon = icon; item.target = std::move(target);
        found.push_back({score, std::move(item)});
    };
    const auto flush = [&] {
        std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.score > b.score; });
        for (auto& one : found) items.push_back(std::move(one.item));
        found.clear();
    };
    // Collections, and the consoles, stores and studios which are tiles of a category.
    for (const auto& category : categories_) {
        const bool own = std::any_of(settings_collections_.begin(), settings_collections_.end(), [&](const auto& one) { return one.id == category.id; });
        if (own) offer(QuickItem::Kind::section, category.title, gamesLabel(category.games.size()), glyph::folder, "category:" + category.id);
        for (const auto& tile : category.games) {
            if (tile.kind == GameKind::category) offer(QuickItem::Kind::section, tile.name, tr(L"Kolekcja"), glyph::folder, "category:" + tile.source_id);
            else if (tile.kind == GameKind::platform) {
                const auto* games = consoleGames(tile.platform);
                offer(QuickItem::Kind::section, tile.name, games ? gamesLabel(games->size()) : std::wstring{}, category.id == "emulation" ? glyph::tv : glyph::tag, "platform:" + text_encoding::utf8(tile.platform));
            } else if (tile.kind == GameKind::pc_platform)
                offer(QuickItem::Kind::section, tile.name, tr(L"Platforma"), glyph::monitor, "pc:" + std::to_string(static_cast<int>(tile.source)));
        }
    }
    flush();
    // The launcher's own places, those of this profile.
    using places::Id;
    const struct { Id id; const wchar_t* title; const wchar_t* text; wchar_t icon; bool open; } own[] = {
        {Id::library, L"Wszystkie gry", L"Cała biblioteka", glyph::library, true},
        {Id::stores, L"Sklepy", L"Gry i promocje", glyph::shop, storeTabCount() > 0 && profileAllows(profiles::Action::stores)},
        {Id::downloads, L"Pobierania", L"Co się pobiera i instaluje", glyph::download, profileAllows(profiles::Action::install)},
        {Id::screenshots, L"Zrzuty ekranu", L"Zdjęcia z gier", glyph::picture, profileAllows(profiles::Action::screenshots)},
        {Id::glance, L"Glance", L"Newsy i premiery", glyph::info, settings_.glance},
        {Id::friends, L"Znajomi", L"Kto gra i w co", glyph::people, profileAllows(profiles::Action::friends)},
        {Id::music, L"Muzyka", L"Ścieżki dźwiękowe", glyph::music, true},
        {Id::profile, L"Profil", L"Twoje gry i osiągnięcia", glyph::profile, true},
        {Id::settings, L"Ustawienia", L"Wygląd, sklepy, dźwięk i cała reszta", glyph::settings, profileAllows(profiles::Action::settings)},
        {Id::power, L"Zasilanie", L"Uśpij, uruchom ponownie, wyłącz", glyph::power, true},
    };
    for (const auto& place : own) if (place.open) offer(QuickItem::Kind::action, tr(place.title), tr(place.text), place.icon, "place:" + std::to_string(static_cast<int>(place.id)));
    flush();
    // Settings: the categories by name, then single rows as Szukaj w ustawieniach finds them.
    if (profileAllows(profiles::Action::settings)) {
        for (size_t i = 0; i < settings_ui::categories.size(); ++i)
            if (settings_ui::categoryOpen(static_cast<int>(i))) offer(QuickItem::Kind::setting, tr(settings_ui::categories[i].title), tr(L"Ustawienia"), glyph::settings, std::to_string(i));
        flush();
        for (const auto& [index, hit] : quickSettings(typed, 12)) {
            QuickItem item;
            item.kind = QuickItem::Kind::setting; item.title = hit->title; item.detail = hit->where; item.icon = glyph::settings; item.target = "hit:" + std::to_string(index);
            items.push_back(std::move(item));
        }
    }
    if (profileAllows(profiles::Action::friends)) {
        for (const auto& person : friends_.friends) {
            const int score = matched(person.name);
            if (!score) continue;
            QuickItem item;
            item.kind = QuickItem::Kind::person; item.title = person.name; item.detail = friend_networks::statusText(person); item.icon = glyph::people; item.target = std::to_string(person.id);
            found.push_back({score + (person.status > 0 ? 1 : 0), std::move(item)});
        }
        flush();
    }
    if (storeEnabled() && profileAllows(profiles::Action::stores)) {
        QuickItem item;
        item.kind = QuickItem::Kind::store; item.title = std::wstring(tr(L"Szukaj w sklepie: ")) + typed; item.detail = tr(L"Gry, których jeszcze nie masz"); item.icon = glyph::shop;
        items.push_back(std::move(item));
    }
    return items;
}

// Single settings with these words, best first: Ctrl+K's index, made on the first typed letters.
std::vector<std::pair<size_t, const Launcher::SettingsHit*>> Launcher::quickSettings(const std::wstring& typed, size_t most) {
    std::vector<std::pair<size_t, const SettingsHit*>> list;
    if (typed.size() < 2) return list;
    if (quick_hits_.empty()) {
        auto kept = std::move(settings_hits_); // An open Settings search keeps its own list.
        buildSettingsSearchIndex();
        quick_hits_ = std::move(settings_hits_);
        settings_hits_ = std::move(kept);
    }
    const auto words = settingsSearchWords(typed);
    std::vector<std::pair<int, size_t>> hits;
    for (size_t i = 0; i < quick_hits_.size(); ++i)
        if (const int match = settingsHitMatch(quick_hits_[i], words)) hits.push_back({match, i});
    std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = 0; i < hits.size() && i < most; ++i) list.push_back({hits[i].second, &quick_hits_[hits[i].second]});
    return list;
}

namespace {
int groupOf(QuickItem::Kind kind) {
    switch (kind) {
    case QuickItem::Kind::game: return finder::games;
    case QuickItem::Kind::section: return finder::collections;
    case QuickItem::Kind::action: return finder::places;
    case QuickItem::Kind::setting: return finder::settings;
    case QuickItem::Kind::person: return finder::people;
    case QuickItem::Kind::store: return finder::stores;
    }
    return finder::everything;
}
}

// The rows of the chosen group. A typed change starts at the best match; anything else keeps the focused thing.
void Launcher::finderBuild() {
    if (!finderShown()) return;
    const bool typed = finder_.query != search_shown_query_;
    std::string kept;
    if (const auto* item = finderItem()) kept = item->target;
    const bool had = !finder_.rows.empty() && !typed;
    finder_.query = search_shown_query_;
    finder_.items = finderItems(search_shown_query_, false);
    const auto found = [&] { return std::count_if(finder_.items.begin(), finder_.items.end(), [](const QuickItem& item) { return item.kind != QuickItem::Kind::store; }); };
    if (cards_.empty() && !found()) finder_.items = finderItems(search_shown_query_, true); // Nothing at all: a mistake in the name of a place, a collection or a friend.
    finder_.counts = {};
    finder_.counts[finder::games] = static_cast<int>(cards_.size()); // Those listed; search_total_ may be more.
    for (const auto& item : finder_.items) ++finder_.counts[static_cast<size_t>(groupOf(item.kind))];
    for (int i = 1; i < finder::group_count; ++i) finder_.counts[0] += finder_.counts[static_cast<size_t>(i)];
    if (finder_.group && !finder_.counts[static_cast<size_t>(finder_.group)]) finder_.group = 0;
    finder_.rows.clear();
    std::array<size_t, finder::group_count> taken{};
    const bool only = std::count_if(finder_.counts.begin() + 1, finder_.counts.end(), [](int count) { return count > 0; }) < 2; // One group: nothing to leave room for.
    // Okładki: two rows of them. Their number belongs to the layout, which is asked how many stand in a row.
    const bool covers = settings_.search_look == AppSettings::SearchLook::covers;
    finder_.covers = 0;
    auto shown = shown_of;
    if (covers) shown[finder::games] = static_cast<size_t>(finderLayout().columns()) * 2;
    const auto room = [&](int group) { return finder_.group == group || (!finder_.group && only) || (!finder_.group && taken[static_cast<size_t>(group)]++ < shown[static_cast<size_t>(group)]); };
    for (size_t i = 0; i < cards_.size() && room(finder::games); ++i) finder_.rows.push_back({static_cast<int>(i), -1});
    if (covers) finder_.covers = static_cast<int>(finder_.rows.size());
    for (size_t i = 0; i < finder_.items.size(); ++i) if (room(groupOf(finder_.items[i].kind))) finder_.rows.push_back({-1, static_cast<int>(i)});
    if (!had) { finder_.focus = 0; finder_.action = -1; finder_.scroll = finder_.scroll_target = 0; }
    else for (size_t i = 0; i < finder_.rows.size(); ++i) {
        const auto& row = finder_.rows[i];
        if (kept.empty() ? row.card == static_cast<int>(selected_) : row.item >= 0 && finder_.items[static_cast<size_t>(row.item)].target == kept) finder_.focus = static_cast<int>(i);
    }
    finderFocus(finder_.focus, false);
}

void Launcher::finderFocus(int row, bool sound) {
    const int count = static_cast<int>(finder_.rows.size());
    finder_.focus = std::clamp(row, 0, std::max(0, count - 1));
    if (count) {
        const int card = finder_.rows[static_cast<size_t>(finder_.focus)].card;
        if (card >= 0 && static_cast<size_t>(card) < cards_.size() && static_cast<size_t>(card) != selected_) focusCard(static_cast<size_t>(card));
    }
    finder_.action = std::min(finder_.action, static_cast<int>(finderActionList().size()) - 1);
    const auto layout = finderLayout();
    finder_.scroll_target = layout.reveal(finder_.focus, count, finder_.scroll_target);
    if (sound) audio_.navigate();
    requestVisibleArt();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Another list position from outside (the way back from Szczegóły): the row of that game.
void Launcher::finderFollowCard() {
    for (size_t i = 0; i < finder_.rows.size(); ++i) if (finder_.rows[i].card == static_cast<int>(selected_)) { finderFocus(static_cast<int>(i), false); return; }
    if (selected_ >= cards_.size()) return;
    finder_.group = finder::games; // Past the few which Wszystko shows.
    finder_.query = search_shown_query_;
    finderBuild();
}

std::vector<finder::Act> Launcher::finderActionList() const {
    using finder::Act;
    if (!finderShown() || recentSearchesShown() || finder_.rows.empty() || !finderLayout().hasPreview()) return {};
    if (finderItem()) return {Act::open};
    std::vector<Act> list{Act::play, Act::details};
    if (profileAllows(profiles::Action::edit_collections)) list.push_back(Act::collection);
    if (favoritesShown()) list.push_back(Act::favourite);
    return list;
}

void Launcher::toggleFinderInstalled() {
    const bool next_installed_only = settings_.show_uninstalled;
    settings_.show_uninstalled = !next_installed_only;
    settings_.desktop_installed = next_installed_only;
    if (!next_installed_only) library_controls_.options.installed_only = false;
    settingsChanged();
    buildShelves();
    updateSearch(false);
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::finderMove(int amount) {
    const int count = static_cast<int>(finder_.rows.size());
    const int step = amount < 0 ? -1 : 1;
    const auto layout = finderLayout();
    if (finderActions()) { // Two actions per row under the list preview.
        const int next = finder_.action + 2 * step, actions = static_cast<int>(finderActionList().size());
        if (next < 0 || next >= actions) { navigationBoundary(); return; }
        finder_.action = next; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (grid_back_focus_ || finder_.installed_focus) {
        if (step > 0 && count) { grid_back_focus_ = false; finder_.installed_focus = false; finderFocus(0, true); } else navigationBoundary();
        return;
    }
    if (!count) {
        if (step < 0) { finder_.installed_focus = true; grid_back_focus_ = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        else navigationBoundary();
        return;
    }
    if (layout.grid() && finder_.focus <= finder_.covers && finder_.covers) { // Up and down the rows of covers, and to the rows under them.
        const int columns = layout.columns(), at = finder_.focus;
        int next = at + step;
        if (at == finder_.covers) { if (step < 0) next = (finder_.covers - 1) / columns * columns; }
        else if (step < 0) next = at < columns ? -1 : at - columns;
        else if (at / columns == (finder_.covers - 1) / columns) next = finder_.covers;
        else next = std::min(at + columns, finder_.covers - 1);
        if (next < 0) { finder_.installed_focus = true; grid_back_focus_ = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        else if (next >= count) navigationBoundary();
        else finderFocus(next, true);
        return;
    }
    if (step < 0 && finder_.focus <= 0) { finder_.installed_focus = true; grid_back_focus_ = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (step > 0 && finder_.focus + 1 >= count) { navigationBoundary(); return; }
    finderFocus(finder_.focus + step, true);
}

void Launcher::finderSide(int amount) {
    if (finder_.installed_focus) {
        if (amount < 0) { finder_.installed_focus = false; grid_back_focus_ = true; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        else navigationBoundary();
        return;
    }
    if (grid_back_focus_) {
        if (amount > 0) { finder_.installed_focus = true; grid_back_focus_ = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        else navigationBoundary();
        return;
    }
    if (finder_.rows.empty()) {
        if (amount > 0) { finder_.installed_focus = true; grid_back_focus_ = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        else if (amount < 0) { grid_back_focus_ = true; finder_.installed_focus = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    const auto layout = finderLayout();
    if (layout.grid()) {
        if (grid_back_focus_ || !layout.cover(finder_.focus)) { navigationBoundary(); return; }
        const int next = finder_.focus + (amount < 0 ? -1 : 1);
        if (!layout.cover(next) || next / layout.columns() != finder_.focus / layout.columns()) { navigationBoundary(); return; }
        finderFocus(next, true);
        return;
    }
    const int actions = static_cast<int>(finderActionList().size());
    int next = finder_.action;
    if (finder_.action < 0) next = amount > 0 && actions && !grid_back_focus_ ? 0 : -2;
    else if (amount < 0) next = finder_.action % 2 ? finder_.action - 1 : -1;
    else next = finder_.action % 2 == 0 && finder_.action + 1 < actions ? finder_.action + 1 : -2;
    if (next == -2) { navigationBoundary(); return; }
    finder_.action = next;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::finderGroup(int group) {
    if (group == finder_.group || group < 0 || group >= finder::group_count || (group && !finder_.counts[static_cast<size_t>(group)])) return;
    finder_.group = group;
    finder_.rows.clear(); // From the top of the group.
    grid_back_focus_ = false;
    finderBuild();
    audio_.drawer();
}
void Launcher::finderGroupStep(int amount) {
    for (int next = finder_.group + amount; next >= 0 && next < finder::group_count; next += amount)
        if (!next || finder_.counts[static_cast<size_t>(next)]) { finderGroup(next); return; }
    navigationBoundary();
}

// A, Enter or a click. False: the focused game's own way (launch(), or its details as Interfejs says).
bool Launcher::finderAccept() {
    if (!finderShown() || friends_open_ || menu_open_ || quick_open_) return false;
    if (finder_.installed_focus) { toggleFinderInstalled(); return true; }
    if (recentSearchesShown() || grid_back_focus_) return false;
    const auto actions = finderActionList();
    if (finder_.action >= 0 && finder_.action < static_cast<int>(actions.size())) { finderAct(actions[static_cast<size_t>(finder_.action)]); return true; }
    if (!finderItem()) return false;
    finderAct(finder::Act::open);
    return true;
}

void Launcher::finderAct(finder::Act act) {
    if (act == finder::Act::open) {
        if (const auto* item = finderItem()) { const auto copy = *item; finderRun(copy); }
        return;
    }
    if (selected_ >= cards_.size()) return;
    const Game game = cards_[selected_].game;
    switch (act) {
    case finder::Act::play: rememberSearch(); finder_.action = -1; launch(); break;
    case finder::Act::details: openDetails(game); break;
    case finder::Act::collection: openCollectionManager(game); break;
    case finder::Act::favourite: toggleFavorite(game); InvalidateRect(hwnd_, nullptr, FALSE); break;
    default: break;
    }
}

void Launcher::finderRun(const QuickItem& item) {
    rememberSearch();
    const auto after = [&](std::string_view head) { return item.target.substr(head.size()); };
    switch (item.kind) {
    case QuickItem::Kind::section:
        if (item.target.starts_with("category:")) openCategoryLibrary(after("category:"));
        else if (item.target.starts_with("platform:")) openPlatform(text_encoding::wide(after("platform:")));
        else if (item.target.starts_with("pc:")) openPcLibrary(static_cast<GameSource>(std::stoi(after("pc:"))));
        break;
    case QuickItem::Kind::action: placeRun(static_cast<places::Id>(std::stoi(after("place:")))); break;
    case QuickItem::Kind::setting: {
        std::optional<SettingsHit> hit; // Opening Ustawienia drops the index.
        if (item.target.starts_with("hit:")) {
            const auto at = static_cast<size_t>(std::stoul(after("hit:")));
            if (at < quick_hits_.size()) hit = quick_hits_[at];
        }
        openSettings();
        if (!settingsOpen()) return;
        if (hit) { settingsJumpTo(*hit); return; }
        if (item.target.starts_with("hit:")) return;
        settings_state_.selectCategory(std::stoi(item.target));
        buildSettingsRows();
        settingsPreviewFocus();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    }
    case QuickItem::Kind::person: friendsPersonOpen(std::stoull(item.target)); break;
    case QuickItem::Kind::store: {
        const auto typed = search_query_;
        openStore();
        if (screen_ != ScreenMode::store) return;
        search_query_ = typed; search_after_ = 0;
        searchStore();
        break;
    }
    default: break;
    }
}

bool Launcher::finderClick(float x, float y, bool double_click) {
    if (!finderShown() || menu_open_) return false;
    const auto layout = finderLayout();
    if (layout.back().contains(x, y)) { back(); return true; }
    if (!double_click && layout.installedToggle().contains(x, y)) { toggleFinderInstalled(); return true; }
    if (recentSearchesShown() || double_click) return false;
    if (layout.field().contains(x, y)) {
        if (!search_query_.empty() && x > layout.field().right - 52) { search_query_.clear(); search_after_ = 0; updateSearch(true); }
        return true;
    }
    if (const int chip = renderer_.finderChip(x, y); chip >= 0) { finderGroup(chip); return true; }
    const auto actions = finderActionList();
    if (const int action = layout.hitAction(x, y, static_cast<int>(actions.size())); action >= 0) {
        grid_back_focus_ = false; finder_.installed_focus = false; finder_.action = action;
        finderAct(actions[static_cast<size_t>(action)]);
        return true;
    }
    if (const int row = layout.hitRow(x, y, static_cast<int>(finder_.rows.size()), finder_.scroll); row >= 0) {
        // As the tiles: the first click picks, one on the picked row opens it.
        const bool same = row == finder_.focus && finder_.action < 0 && !grid_back_focus_ && !finder_.installed_focus;
        grid_back_focus_ = false; finder_.installed_focus = false; finder_.action = -1;
        if (same) accept(); else finderFocus(row, true);
        return true;
    }
    return true; // Nothing of the cards stands anywhere else.
}
bool Launcher::finderHit(float x, float y) const {
    if (!finderShown() || menu_open_) return false;
    const auto layout = finderLayout();
    if (layout.back().contains(x, y) || layout.installedToggle().contains(x, y)) return true;
    if (recentSearchesShown()) return false;
    return renderer_.finderChip(x, y) >= 0 || layout.field().contains(x, y) || layout.hitAction(x, y, static_cast<int>(finderActionList().size())) >= 0 ||
           layout.hitRow(x, y, static_cast<int>(finder_.rows.size()), finder_.scroll) >= 0;
}
void Launcher::finderWheel(int amount) {
    finder_.scroll_target = std::clamp(finder_.scroll_target + static_cast<float>(amount) * wheel_step, 0.0f, finderLayout().maxScroll(static_cast<int>(finder_.rows.size())));
    requestVisibleArt();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
bool Launcher::tickFinder(float dt) {
    if (!finderShown() || std::abs(finder_.scroll - finder_.scroll_target) < 0.05f) return false;
    finder_.scroll += (finder_.scroll_target - finder_.scroll) * ease(dt, 14.0f);
    if (std::abs(finder_.scroll - finder_.scroll_target) < 0.4f) finder_.scroll = finder_.scroll_target;
    return true;
}

// The cards whose pictures the list needs now.
std::pair<size_t, size_t> Launcher::finderCards() const {
    const auto layout = finderLayout();
    size_t first = SIZE_MAX, end = 0;
    for (size_t i = 0; i < finder_.rows.size(); ++i) {
        const auto& row = finder_.rows[i];
        if (row.card < 0) continue;
        const auto r = layout.row(static_cast<int>(i), finder_.scroll_target);
        if (r.bottom < layout.listTop() - 200 || r.top > layout.listBottom() + 200) continue;
        first = std::min(first, static_cast<size_t>(row.card)); end = std::max(end, static_cast<size_t>(row.card) + 1);
    }
    return first == SIZE_MAX ? std::pair<size_t, size_t>{0, 0} : std::pair{first, std::min(end, cards_.size())};
}
std::pair<size_t, size_t> Launcher::gridCards() const {
    if (finderShown()) return finderCards();
    const auto view = renderer_.viewport();
    return library_layout::visibleRange(libraryView(), cards_.size(), view.width, view.height, grid_scroll_, libraryPresentation());
}
// The cards that can stand under the pointer: a long library steps those near the screen only (tick).
std::pair<size_t, size_t> Launcher::cardSpan() const {
    if (desktopActive()) return {0, cards_.size()};
    const size_t end = std::min(grid_near_.second, cards_.size());
    return {std::min(grid_near_.first, end), end};
}
// Whether a card's installation moves (its ring turns). Looked up four times a second: the walk is long in a large library.
const Launcher::CardsInstalling& Launcher::cardsInstalling() {
    const auto now = GetTickCount64();
    if (now < cards_installing_.next && cards_installing_.cards == cards_.size()) return cards_installing_;
    cards_installing_ = {now + 250, cards_.size()};
    for (const auto& card : cards_) {
        const auto& installation = card.game.installation;
        if (!installation.active()) continue;
        cards_installing_.moving |= installation.moving();
        cards_installing_.waiting |= !installation.percent();
    }
    return cards_installing_;
}
// Where a card stands: its picture in the row (the game's menu and its launch start from it).
void Launcher::finderTarget(size_t card, float& x, float& y, float& size, float& aspect) const {
    const auto layout = finderLayout();
    aspect = finderAspect();
    const auto row = std::find_if(finder_.rows.begin(), finder_.rows.end(), [&](const auto& one) { return one.card == static_cast<int>(card); });
    const auto art = layout.art(row == finder_.rows.end() ? static_cast<int>(card) : static_cast<int>(row - finder_.rows.begin()), finder_.scroll, aspect, std::max(1.0f, aspect));
    x = art.left; y = art.top; size = art.bottom - art.top;
}

void Launcher::finderContext(ViewContext& context) {
    if (!finderShown()) return;
    using finder::Act;
    auto& view = finder_.view;
    view = {};
    context.finder = &view;
    view.query = search_query_; view.placeholder = tr(L"Gra, kolekcja, ustawienie, znajomy…"); view.caret = searchCaret();
    view.back = grid_back_focus_ && !finder_.installed_focus;
    view.installed_only = !settings_.show_uninstalled;
    view.installed_focus = finder_.installed_focus;
    if (!recentSearchesShown() && !search_shown_query_.empty()) {
        for (int i = 0; i < finder::group_count; ++i) view.groups.push_back({tr(group_names[i]), finder_.counts[static_cast<size_t>(i)], i <= finder::games && search_total_ > cards_.size()});
        view.group = finder_.group; view.focus = (grid_back_focus_ || finder_.installed_focus) ? -1 : finder_.focus; view.action = finderActions() ? finder_.action : -1; view.scroll = finder_.scroll;
        view.aspect = finderAspect();
        const auto facts = [&](const Game& game) {
            std::wstring text = activePlatformName(game);
            const auto add = [&](const std::wstring& part) { if (!part.empty()) text += (text.empty() ? L"" : L"  ·  ") + part; };
            if (!game.installed && !appEntry(game)) add(game.giveaway_ends ? tr(L"Za darmo") : tr(L"Niezainstalowana"));
            if (const auto minutes = gamePlaytime(game); minutes && *minutes) add(formatPlaytime(*minutes));
            return text;
        };
        const auto layout = finderLayout();
        view.covers = layout.covers;
        for (size_t i = 0; i < finder_.rows.size(); ++i) {
            const auto& row = finder_.rows[i];
            finder::Row shown;
            const auto r = layout.row(static_cast<int>(i), finder_.scroll);
            if (r.bottom < layout.listTop() - 10 || r.top > layout.listBottom()) { view.rows.push_back(std::move(shown)); continue; } // Out of sight: only its place.
            if (row.card >= 0) {
                const auto& game = cards_[static_cast<size_t>(row.card)].game;
                shown.title = game.name; if (!layout.grid()) shown.text = facts(game); shown.card = row.card; shown.icon = glyph::game; shown.kind = searchNote(game);
            } else {
                const auto& item = finder_.items[static_cast<size_t>(row.item)];
                shown.title = item.title; shown.text = item.detail; shown.icon = item.icon;
                switch (item.kind) {
                case QuickItem::Kind::section: shown.kind = tr(L"Kolekcja"); if (item.target.starts_with("platform:") || item.target.starts_with("pc:")) shown.kind = tr(L"Platforma"); break;
                case QuickItem::Kind::action: shown.kind = tr(L"Miejsce"); break;
                case QuickItem::Kind::setting: shown.kind = tr(L"Ustawienie"); break;
                case QuickItem::Kind::person: shown.kind = tr(L"Znajomy"); shown.person = std::stoull(item.target); break;
                case QuickItem::Kind::store: shown.kind = tr(L"Sklep"); break;
                default: break;
                }
            }
            view.rows.push_back(std::move(shown));
        }
        if (!layout.hasPreview()) return;
        auto& preview = view.preview;
        for (const auto act : finderActionList()) switch (act) {
        case Act::open: preview.actions.push_back({tr(L"Otwórz"), glyph::open}); break;
        case Act::play: {
            const bool here = selected_ < cards_.size() && cards_[selected_].game.installed;
            preview.actions.push_back({selected_ < cards_.size() ? actionLabel(cards_[selected_].game) : std::wstring(tr(L"Graj")), here ? glyph::play : glyph::download});
            break;
        }
        case Act::details: preview.actions.push_back({tr(L"Szczegóły"), glyph::info}); break;
        case Act::collection: preview.actions.push_back({tr(L"Do kolekcji"), glyph::add}); break;
        case Act::favourite: {
            const bool own = selected_ < cards_.size() && isFavorite(cards_[selected_].game);
            preview.actions.push_back({tr(L"Ulubione"), own ? glyph::star_fill : glyph::star, own});
            break;
        }
        }
        if (const auto* item = finderItem()) {
            preview.title = item->title; preview.facts = item->detail; preview.icon = item->icon;
            if (item->kind == QuickItem::Kind::setting && item->target.starts_with("hit:")) {
                const auto at = static_cast<size_t>(std::stoul(item->target.substr(4)));
                if (at < quick_hits_.size()) { preview.text = quick_hits_[at].description; if (!quick_hits_[at].value.empty()) preview.facts += L"  ·  " + quick_hits_[at].value; }
            }
            if (item->kind == QuickItem::Kind::person) preview.person = std::stoull(item->target);
        } else if (selected_ < cards_.size() && !finder_.rows.empty()) {
            const auto& game = cards_[selected_].game;
            preview.card = static_cast<int>(selected_);
            preview.title = game.name;
            const auto* details = context.preview;
            const auto add = [&](const std::wstring& part) { if (!part.empty()) preview.facts += (preview.facts.empty() ? L"" : L"  ·  ") + part; };
            if (details) { add(gameReleaseYear(details->release_date)); add(details->genres.substr(0, details->genres.find(L','))); }
            add(facts(game));
            preview.text = gameSummary(game);
        }
    }
}
