// Ctrl+K in the desktop window: one field over the library finding games, its sections, the pages of
// Ustawienia and their single settings, the window's actions and the plugins' menu entries. Enter shows
// a game in the library (Ctrl+Enter plays it; Tab goes through its buttons: play, details, a collection, the
// favourites), opens a section, page or setting, writes to a friend, or runs the action;
// Esc or a click outside closes it.
#include "launcher.hpp"
#include "../library/search.hpp"
#include "../ui/brand_icons.hpp"
#include "../platform/text_encoding.hpp"
#include "../friends/friend_networks.hpp"

#include <algorithm>
#include <cwctype>
#include <optional>

using namespace desktop_ui;

namespace {
// The library's own matching (library/search.hpp): the same accents, punctuation and word
// order rules as every other search field. `query` is already folded.
std::wstring lower(const std::wstring& text) { return foldGameTitle(text); }
int matchScore(const std::wstring& text, const std::wstring& query) {
    return query.empty() ? 1 : titleMatch(foldGameTitle(text), query);
}
constexpr size_t max_games = 6, max_sections = 4, max_settings = 3, max_setting_hits = 4, max_people = 3;
} // namespace

void Launcher::desktopQuickOpen() {
    if (!desktopActive()) return;
    desktopCloseMenu();
    desktop_downloads_open_ = false;
    desktopSearchFocus(false);
    desktop_quick_ = {};
    desktop_quick_.open = true;
    quick_hits_.clear(); // Settings may have changed since: indexed again on the first letter.
    desktopQuickUpdate();
}

void Launcher::desktopQuickClose() {
    if (!desktop_quick_.open) return;
    desktop_quick_ = {};
    quick_hits_.clear();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::desktopQuickUpdate() {
    auto& quick = desktop_quick_;
    const auto query = lower(quick.query);
    std::vector<QuickItem> items;
    // Games: the best matches (most recently played first among equals); with no query, the latest played.
    // Even with "Tylko zainstalowane" on, Ctrl+K finds owned uninstalled games so the player can jump to them.
    std::vector<Game> owned_pool;
    const auto& pool = !query.empty() && !settings_.show_uninstalled ? (owned_pool = allOwnedLibrary()) : grouped_library_;
    std::vector<const Game*> games;
    const auto offered = [&](const Game& game) { return isGame(game) && (game.visibility == GameVisibility::public_game || private_shelf_); };
    if (query.empty()) {
        for (const auto& game : grouped_library_) if (game.last_played && offered(game)) games.push_back(&game);
        const size_t shown = std::min(games.size(), size_t{4});
        std::partial_sort(games.begin(), games.begin() + static_cast<std::ptrdiff_t>(shown), games.end(), [](const Game* a, const Game* b) {
            return a->last_played != b->last_played ? a->last_played > b->last_played : a < b; // Same vector: the library's order for ties.
        });
        games.resize(shown);
    } else games = findGames(quick.query, pool, offered, max_games, true).games;
    for (const auto* found : games) {
        const auto& game = *found;
        QuickItem item;
        item.kind = QuickItem::Kind::game;
        item.title = game.name;
        item.detail = game.installed ? activePlatformName(game) : std::wstring(game.giveaway_ends ? tr(L"Za darmo") : tr(L"Niezainstalowana"));
        if (item.detail.empty()) item.detail = tr(L"Gra");
        item.icon = glyph::game;
        item.brand = std::string(brand_icons::gameKey(game));
        item.target = gameKey(game);
        item.favourite = isFavorite(game);
        items.push_back(std::move(item));
    }
    if (!query.empty()) {
        // The sidebar's sections and collections.
        size_t sections = 0;
        for (const auto& entry : desktop_entries_) {
            if (sections >= max_sections || actionEntry(entry.kind) || !matchScore(entry.title, query)) continue;
            QuickItem item;
            item.kind = QuickItem::Kind::section;
            item.title = entry.title;
            item.detail = entry.kind == EntryKind::collection ? std::wstring(tr(L"Kolekcja")) :
                          entry.group == Group::publishers ? std::wstring(tr(L"Wydawca")) : entry.group == Group::developers ? std::wstring(tr(L"Developer")) :
                          std::wstring(tr(L"Biblioteka"));
            item.icon = entry.icon;
            item.brand = entry.brand;
            item.target = entry.id;
            items.push_back(std::move(item));
            ++sections;
        }
        // Who made them, with a logo or not: every game of that developer or publisher (the search field).
        const auto studios_found = studioSearch(quick.query);
        size_t studios_shown = 0;
        for (const auto& [name, count] : studios_found) {
            if (studios_shown >= max_sections) break;
            if (std::any_of(items.begin(), items.end(), [&](const QuickItem& item) { return item.kind == QuickItem::Kind::section && lower(item.title) == lower(name); })) continue;
            items.push_back({QuickItem::Kind::section, name, tr(L"Wydawca lub developer") + std::wstring(L" · ") + std::to_wstring(count), glyph::tag, {},
                             "studio:" + text_encoding::utf8(name)});
            ++studios_shown;
        }
        // The pages of Ustawienia (by their own name, or all of them for "ustawienia").
        const bool all_settings = matchScore(tr(L"Ustawienia"), query) != 0;
        size_t pages = 0;
        for (size_t i = 0; i < settings_ui::categories.size() && pages < max_settings; ++i) {
            if (!settings_ui::categoryOpen(static_cast<int>(i))) continue;
            const std::wstring title = tr(settings_ui::categories[i].title);
            if (!all_settings && !matchScore(title, query)) continue;
            items.push_back({QuickItem::Kind::setting, title, tr(L"Ustawienia"), glyph::settings, {}, std::to_string(i)});
            ++pages;
        }
        // Single settings, as Szukaj w ustawieniach finds them (titles first), from two letters on.
        for (const auto& [index, hit] : quickSettings(quick.query, max_setting_hits)) // src/app/finder.cpp.
            items.push_back({QuickItem::Kind::setting, hit->title, hit->where, glyph::settings, {}, "hit:" + std::to_string(index)});
        size_t people = 0;
        if (profileAllows(profiles::Action::friends)) for (const auto& person : friends_.friends) {
            if (people >= max_people || !matchScore(person.name, query)) continue;
            items.push_back({QuickItem::Kind::person, person.name, friend_networks::statusText(person), glyph::people, {}, std::to_string(person.id)});
            ++people;
        }
    }
    // The window's actions.
    const struct { const char* name; const wchar_t* title; wchar_t icon; } actions[] = {
        {"add", L"Dodaj grę z dysku", glyph::add},
        {"refresh", L"Odśwież biblioteki", glyph::refresh},
        {"downloads", L"Pobierania", glyph::download},
        {"store", L"Sklepy", glyph::shop},
        {"glance", L"Glance", glyph::info},
        {"friends", L"Znajomi", glyph::people},
        {"profile", L"Profil", glyph::profile},
        {"widgets", L"Widżety", glyph::people},
        {"settings", L"Ustawienia", glyph::settings},
        {"tv", L"Przejdź do trybu TV", glyph::tv},
        {"power", L"Zasilanie", glyph::power},
    };
    for (const auto& action : actions) {
        const std::wstring title = tr(action.title);
        if (!query.empty() && !matchScore(title, query)) continue;
        items.push_back({QuickItem::Kind::action, title, tr(L"Polecenie"), action.icon, {}, action.name});
    }
    // The plugins' own menu entries (the Stores tabs they add).
    for (size_t i = 0; i < plugin_menu_.size(); ++i) {
        const std::wstring title = plugin_menu_[i].item.title.localized();
        if (title.empty() || (!query.empty() && !matchScore(title, query))) continue;
        items.push_back({QuickItem::Kind::action, title, tr(L"Plugin"), glyph::shop, {}, "plugin:" + std::to_string(i)});
    }
    if (items.size() > static_cast<size_t>(quick_rows)) items.resize(static_cast<size_t>(quick_rows));
    quick.items = std::move(items);
    quick.action = quick.action_hover = -1;
    quick.selected = std::clamp(quick.selected, 0, std::max(0, static_cast<int>(quick.items.size()) - 1));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::desktopQuickRun(int index, bool play) {
    if (index < 0 || static_cast<size_t>(index) >= desktop_quick_.items.size()) return;
    const auto item = desktop_quick_.items[static_cast<size_t>(index)];
    std::optional<SettingsHit> hit; // Closing drops Ctrl+K's index, and opening Settings clears the other one.
    if (item.target.starts_with("hit:")) {
        const auto at = static_cast<size_t>(std::stoul(item.target.substr(4)));
        if (item.kind == QuickItem::Kind::setting && at < quick_hits_.size()) hit = quick_hits_[at];
    }
    desktopQuickClose();
    switch (item.kind) {
    case QuickItem::Kind::person: friendsPersonOpen(std::stoull(item.target)); return;
    case QuickItem::Kind::store: return; // Only in the TV mode's Szukaj.
    case QuickItem::Kind::game: {
        const auto shown = [&]() -> std::optional<size_t> {
            for (size_t i = 0; i < cards_.size(); ++i) if (gameKey(cards_[i].game) == item.target) return i;
            return std::nullopt;
        };
        auto at = shown();
        if (!at) { // Not in this section or filter: Wszystkie gry, unfiltered.
            if (!desktop_query_.empty()) { desktop_query_.clear(); desktop_caret_ = 0; desktopApplyQuery(); }
            desktopShowSection("all");
            at = shown();
        }
        if (!at && desktopFiltered()) {
            // A game the filters hide (one to install while only installed ones show, one without the
            // checked modes): they give way, as "Wyczyść filtry" would, instead of Enter doing nothing.
            settings_.desktop_filters = 0; desktop_rules_.clear();
            if (desktopInstalledOnly()) setDesktopInstalledOnly(false);
            else { settings_dirty_ = true; settings_edited_ = std::chrono::steady_clock::now(); rebuildCards(true); }
            at = shown();
        }
        if (!at) return;
        desktopFocus(*at);
        if (play) launchGame(cards_[*at].game);
        return;
    }
    case QuickItem::Kind::section:
        if (item.target.starts_with("studio:")) { desktopFilterStudio(text_encoding::wide(item.target.substr(7))); return; }
        desktopShowSection(item.target); return;
    case QuickItem::Kind::setting: {
        if (item.target.starts_with("hit:")) {
            if (!hit) return;
            if (!settingsOpen()) openSettings();
            if (settingsOpen()) settingsJumpTo(*hit);
            return;
        }
        openSettings();
        if (!settingsOpen()) return;
        settings_state_.selectCategory(std::stoi(item.target));
        buildSettingsRows();
        settingsPreviewFocus();
        desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    case QuickItem::Kind::action:
        if (item.target == "add") openCustomEditor({});
        else if (item.target == "refresh") desktopRefreshLibraries();
        else if (item.target == "downloads") openDownloads();
        else if (item.target == "store") desktopToolPick(Tool::store);
        else if (item.target == "glance") openGlance();
        else if (item.target == "friends") desktopOpenFriends();
        else if (item.target == "profile") openProfile();
        else if (item.target == "widgets") toggleFriendsDrawer();
        else if (item.target == "settings") openSettings();
        else if (item.target == "tv") setDesktopMode(false);
        else if (item.target == "power") openPowerMenu();
        else if (item.target.starts_with("plugin:")) {
            const auto plugin = static_cast<size_t>(std::stoul(item.target.substr(7)));
            if (plugin >= plugin_menu_.size()) return;
            store_tab_ = storeHubTabs() + static_cast<int>(plugin);
            openStores();
        }
        return;
    }
}

// Graj, Szczegóły, Do kolekcji, Ulubione of the selected game, without leaving the list for the last one.
void Launcher::desktopQuickAct(int index, int action) {
    if (index < 0 || static_cast<size_t>(index) >= desktop_quick_.items.size() || desktop_quick_.items[static_cast<size_t>(index)].kind != QuickItem::Kind::game) return;
    const auto key = desktop_quick_.items[static_cast<size_t>(index)].target;
    auto found = std::find_if(grouped_library_.begin(), grouped_library_.end(), [&](const Game& game) { return gameKey(game) == key; });
    std::vector<Game> owned_pool;
    if (found == grouped_library_.end() && !settings_.show_uninstalled) {
        owned_pool = allOwnedLibrary();
        found = std::find_if(owned_pool.begin(), owned_pool.end(), [&](const Game& game) { return gameKey(game) == key; });
        if (found == owned_pool.end()) return;
    } else if (found == grouped_library_.end()) return;
    const Game game = *found;
    switch (action) {
    case 0: desktopQuickRun(index, true); return;
    case 1: desktopQuickClose(); openDetails(game); return;
    case 2: desktopQuickClose(); openCollectionManager(game); return;
    case 3: {
        toggleFavorite(game);
        const int kept = desktop_quick_.action;
        desktopQuickUpdate();
        desktop_quick_.action = kept;
        return;
    }
    default: return;
    }
}

bool Launcher::desktopQuickKey(WPARAM key) {
    auto& quick = desktop_quick_;
    const int count = static_cast<int>(quick.items.size());
    quick.caret = std::min(quick.caret, quick.query.size());
    switch (key) {
    case VK_ESCAPE: desktopQuickClose(); return true;
    case VK_RETURN:
        if (quick.action >= 0) desktopQuickAct(quick.selected, quick.action); else desktopQuickRun(quick.selected, GetKeyState(VK_CONTROL) < 0);
        return true;
    case VK_TAB: { // The row itself, then its buttons.
        const bool game = count && quick.items[static_cast<size_t>(quick.selected)].kind == QuickItem::Kind::game;
        constexpr int stops = quick_actions + 1;
        quick.action = game ? (quick.action + 1 + (GetKeyState(VK_SHIFT) < 0 ? stops - 1 : 1)) % stops - 1 : -1;
        break;
    }
    case VK_UP: quick.action = -1; if (count) quick.selected = (quick.selected + count - 1) % count; break;
    case VK_DOWN: quick.action = -1; if (count) quick.selected = (quick.selected + 1) % count; break;
    case VK_LEFT: if (quick.caret) --quick.caret; break;
    case VK_RIGHT: if (quick.caret < quick.query.size()) ++quick.caret; break;
    case VK_HOME: quick.caret = 0; break;
    case VK_END: quick.caret = quick.query.size(); break;
    case VK_BACK:
        if (!quick.caret) break;
        quick.query.erase(--quick.caret, 1);
        quick.selected = 0;
        desktopQuickUpdate();
        return true;
    case VK_DELETE:
        if (quick.caret >= quick.query.size()) break;
        quick.query.erase(quick.caret, 1);
        quick.selected = 0;
        desktopQuickUpdate();
        return true;
    default: return true; // Its own keys only while it is open; text comes as WM_CHAR.
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::desktopQuickChar(wchar_t character) {
    auto& quick = desktop_quick_;
    if (character < L' ' || character == 127 || quick.query.size() >= 80) return;
    quick.caret = std::min(quick.caret, quick.query.size());
    quick.query.insert(quick.caret++, 1, character);
    quick.selected = 0;
    desktopQuickUpdate();
}

bool Launcher::desktopQuickPointer(float mouse_x, float mouse_y, bool press, bool double_click) {
    if (!desktop_quick_.open) return false;
    const auto view = renderer_.desktopViewport();
    const float scale = desktopScale(), x = mouse_x / scale, y = mouse_y / scale;
    const QuickLayout layout{view.width, view.height, static_cast<int>(desktop_quick_.items.size())};
    const int row = layout.hit(x, y);
    const bool own = row >= 0 && static_cast<size_t>(row) < desktop_quick_.items.size() && (row == desktop_quick_.selected || row == desktop_quick_.hover) &&
                     desktop_quick_.items[static_cast<size_t>(row)].kind == QuickItem::Kind::game;
    const int action = own ? layout.hitAction(row, x, y) : -1;
    if (!press) {
        if (action != desktop_quick_.action_hover) { desktop_quick_.action_hover = action; InvalidateRect(hwnd_, nullptr, FALSE); }
        if (row != desktop_quick_.hover) { desktop_quick_.hover = row; InvalidateRect(hwnd_, nullptr, FALSE); }
        return true;
    }
    if (layout.field().contains(x, y)) { desktopTextPress(layout.field().left + 50, x, scale, double_click, true); return true; }
    if (action >= 0) desktopQuickAct(row, action);
    else if (row >= 0) desktopQuickRun(row, false);
    else if (!layout.panel().contains(x, y)) desktopQuickClose();
    return true;
}
