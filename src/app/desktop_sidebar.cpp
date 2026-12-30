// Desktop mode, the sidebar's newer parts (src/ui/desktop_view.hpp): Znajomi and Profil under
// Ulubione, Ostatnio grane's three shortcuts with their square covers and Kontynuuj grę's wide tiles
// above Wszystkie gry (one slot list, Renderer::desktop_recent_), the cogs on the headings of
// Biblioteka, Platformy and Emulacja, and Ustawienia and Profil taking the library's place beside a
// sidebar and top bar that keep working: a click there leaves them for the library.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/steam_stats.hpp"
#include "../ui/friends_layout.hpp"

#include <algorithm>

using namespace desktop_ui;

std::wstring desktopPlayedWhen(uint64_t seconds); // desktop.cpp

namespace {
constexpr float profile_compact = 0.86f; // As Renderer::desktopModalViewport: Tryb TV's layouts at desktop proportions.
}

// ---- Entries that act ----------------------------------------------------------------------------

void Launcher::desktopPickEntry(const desktop_ui::Entry& entry, bool double_click) {
    switch (entry.kind) {
    case EntryKind::music:
        if (screen_ == ScreenMode::music) return;
        {
            const bool leaving = profile_.open || desktopSheet();
            const bool prev = std::exchange(desktop_switching_page_, desktop_switching_page_ || leaving);
            if (profile_.open) closeProfile();
            if (desktopSheet()) desktopLeavePage();
            openMusicPlayer();
            desktop_switching_page_ = prev;
        }
        return;
    case EntryKind::friends: desktopOpenFriends(); return;
    case EntryKind::discord: openWebDiscord(); return;
    case EntryKind::profile:
        if (profile_.open) return;
        if (desktopSheet()) desktopLeavePage();
        openProfile();
        return;
    case EntryKind::glance: // Glance (when on): its page in the library's place, under Sklep.
        if (glanceOpen()) return;
        {
            const bool leaving = profile_.open || desktopSheet();
            const bool prev = std::exchange(desktop_switching_page_, desktop_switching_page_ || leaving);
            if (profile_.open) closeProfile();
            if (desktopSheet()) desktopLeavePage();
            openGlance();
            desktop_switching_page_ = prev;
        }
        return;
    case EntryKind::downloads: case EntryKind::screenshots: case EntryKind::settings: case EntryKind::store: { // Pages in the library's place.
        const bool here = (entry.kind == EntryKind::downloads && screen_ == ScreenMode::downloads) ||
                          (entry.kind == EntryKind::screenshots && screen_ == ScreenMode::screenshots) ||
                          (entry.kind == EntryKind::settings && screen_ == ScreenMode::settings) ||
                          (entry.kind == EntryKind::store && (screen_ == ScreenMode::store || desktopStorePage()));
        if (here) return;
        const bool leaving = profile_.open || desktopSheet();
        const bool prev = std::exchange(desktop_switching_page_, desktop_switching_page_ || leaving);
        if (profile_.open) closeProfile();
        if (desktopSheet()) desktopLeavePage();
        if (entry.kind == EntryKind::downloads) openDownloads();
        else if (entry.kind == EntryKind::screenshots) openScreenshots();
        else if (entry.kind == EntryKind::settings) openSettings();
        else openStores();
        desktop_switching_page_ = prev;
        return;
    }
    case EntryKind::game:
        desktopRevealGame(entry.game);
        if (double_click && !cards_.empty() && selected_ < desktop_keys_.size() && desktop_keys_[selected_] == entry.game) desktopPickSelected();
        return;
    default: desktopShowSection(entry.id); return;
    }
}

// A game's card selected and in view, its pane open: in the section shown when it is there, else in
// Wszystkie gry with the search cleared.
void Launcher::desktopRevealGame(const std::string& key) {
    if (!desktopActive() || key.empty()) return;
    const auto index = [&] { return static_cast<size_t>(std::find(desktop_keys_.begin(), desktop_keys_.end(), key) - desktop_keys_.begin()); };
    if (index() >= desktop_keys_.size()) {
        desktop_query_.clear(); desktop_caret_ = 0; desktop_query_dirty_ = false;
        if (desktopFiltered()) {
            settings_.desktop_installed = false; settings_.desktop_filters = 0; desktop_rules_.clear();
            settings_dirty_ = true; settings_edited_ = std::chrono::steady_clock::now();
        }
        desktopShowSection("all");
    }
    const size_t found = index();
    if (found >= desktop_keys_.size()) return;
    desktop_marked_.clear();
    desktop_zone_ = 1;
    desktop_anchor_ = found;
    const bool closed = std::exchange(desktop_pane_closed_, false);
    desktopFocus(found, true);
    if (closed) desktopReflow();
}

// Znajomi: the drawer straight on its list of friends.
// Znajomi: a page in the library's place, as Pobierania and Ustawienia: the list on the left, the
// conversation beside it (the drawer's state, drawn and hit docked: friendsFrame).
void Launcher::desktopOpenFriends() {
    if (profile_.open) closeProfile();
    if (desktopSheet()) desktopLeavePage();
    friends_docked_ = true;
    if (!friends_open_) toggleFriendsDrawer();
    if (friends_open_ && plugin_drawer_active_) { plugin_drawer_active_ = false; renderer_.resetPluginThumbnails(0); }
    if (friends_open_ && !friends_list_) dashboardActivate(static_cast<int>(friends_layout::dashboard::Tile::steam));
    if (friends_open_) friends_tabs_focus_ = false;
    if (!friends_open_) friends_docked_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::friendsDocked() const { return friends_docked_ && friends_open_ && friends_list_ && profileDocked(); }

Launcher::FriendsFrame Launcher::friendsFrame() const {
    FriendsFrame frame;
    if (friendsDocked()) {
        // The page's own units (friends_layout::docked_scale), its origin at the dock's corner.
        const auto dock = desktopDock();
        frame.docked = true;
        frame.height = (dock.bottom - dock.top) / friends_layout::docked_scale;
        frame.list_left = 0;
        frame.chat = {friends_layout::drawer_width, frame.height,
                      std::max(360.0f, (dock.right - dock.left) / friends_layout::docked_scale - friends_layout::drawer_width), true, friend_chat_.joinable};
        return frame;
    }
    const auto view = drawerViewport();
    frame.height = view.height;
    frame.list_left = panelContents();
    frame.chat = {frame.list_left, view.height};
    frame.chat.joinable = friend_chat_.joinable;
    return frame;
}

std::pair<float, float> Launcher::friendsPoint(float mouse_x, float mouse_y) const {
    if (friendsDocked()) {
        const float scale = desktopScale(), page = scale * friends_layout::docked_scale;
        const auto dock = desktopDock();
        return {(mouse_x - dock.left * scale) / page, (mouse_y - dock.top * scale) / page};
    }
    const auto view = renderer_.viewport();
    return {mouse_x / view.scale, mouse_y / view.scale};
}

// A heading's cog: Biblioteka's category (at its platforms for Platformy), Emulacja's for Emulacja.
void Launcher::desktopGroupSettings(desktop_ui::Group group) {
    if (profile_.open) closeProfile();
    const int library = static_cast<int>(group == Group::emulation ? settings_ui::Category::emulation : settings_ui::Category::library);
    if (!settingsOpen()) { settings_state_.category = library; openSettings(); }
    else {
        settings_state_.closeAll();
        settings_state_.selectCategory(library);
        settings_state_.options = settings_state_.editing = false;
        settings_motion_.valid = false;
        buildSettingsRows(); settingsPreviewFocus();
    }
    desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    if (group == Group::platforms) revealSetting(settings_ui::Id::pc_platform);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Kontynuuj grę: Wszystkie gry with nothing searched, once something was played; also sorted by
// Ostatnio grane (the wide tiles above, the same games' posters following).
bool Launcher::desktopContinueShown() const {
    if (!desktop_mode_ || desktop_recent_games_.empty() || !trimmedQuery(desktop_query_).empty()) return false;
    const auto* entry = desktopEntry();
    return !entry || entry->kind == EntryKind::all;
}

// ---- The recent games' pictures --------------------------------------------------------------------

// Slots 0-2: the square covers (sidebar rows, stand-ins); 3-5: the landscape pictures (the tiles).
void Launcher::desktopBindRecentArt() {
    std::vector<std::string> keys;
    for (const auto& game : desktop_recent_games_) keys.push_back(gameKey(game));
    for (size_t i = 0; i < 3; ++i)
        if (i >= keys.size() || i >= desktop_recent_keys_.size() || desktop_recent_keys_[i] != keys[i]) {
            renderer_.clearDesktopRecent(i);
            renderer_.clearDesktopRecent(3 + i);
        }
    desktop_recent_keys_ = keys;
    if (!runtime_started_) return; // The first frame of a cold start asks for them after the library's own art.
    for (size_t i = 0; i < desktop_recent_games_.size() && i < 3; ++i) {
        const auto& game = desktop_recent_games_[i];
        const auto* art = art_.find(keys[i]);
        if (art && art->cover) renderer_.setDesktopRecent(i, art->cover, art->focus); // Cut as Tryb TV and the grid cut it.
        else requestArt(game, CoverMessage::Kind::cover);
        if (art && art->landscape) renderer_.setDesktopRecent(3 + i, art->landscape);
        else requestArt(game, CoverMessage::Kind::landscape);
    }
}

void Launcher::desktopRecentArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image, CropFocus focus) {
    if (!desktop_mode_ || !image || (kind != CoverMessage::Kind::cover && kind != CoverMessage::Kind::landscape)) return;
    for (size_t i = 0; i < desktop_recent_keys_.size() && i < 3; ++i)
        if (desktop_recent_keys_[i] == key) {
            renderer_.setDesktopRecent(kind == CoverMessage::Kind::cover ? i : 3 + i, image, kind == CoverMessage::Kind::cover ? focus : CropFocus{});
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
}

// The list's columns, measured once per rebuild (thousands of rows; a frame draws a few dozen).
void Launcher::desktopListLabels() {
    desktop_list_played_.clear();
    desktop_list_playtime_.clear();
    if (settings_.desktop_view != 3) return;
    desktop_list_played_.reserve(cards_.size());
    desktop_list_playtime_.reserve(cards_.size());
    for (const auto& card : cards_) {
        const auto& game = card.game;
        desktop_list_played_.push_back(game.last_played ? desktopPlayedWhen(game.last_played) : std::wstring(L"-"));
        const auto minutes = gamePlaytime(game);
        desktop_list_playtime_.push_back(minutes && *minutes ? formatPlaytime(*minutes) : std::wstring(L"-"));
    }
}

// ---- Ustawienia and Profil in the library's place ---------------------------------------------------

// Every desktop page (Ustawienia, Pobierania, Sklep, a game's Szczegóły, Zmień grafikę, Glance) sits there.
bool Launcher::desktopPageDocked() const { return desktop_mode_ && desktopSheet() && !launchAnimationActive(); }
float Launcher::desktopSheetDock() const { return desktopPageDocked() ? desktopLayout().sidebarRight() : 0.0f; }
bool Launcher::profileDocked() const { return desktop_mode_ && screen_ == ScreenMode::shelves && !launchAnimationActive(); }

desktop_ui::Rect Launcher::desktopDock() const {
    const auto L = desktopLayout();
    return {L.sidebarRight(), title_h, L.width, L.height};
}

// Out of the page as Back would leave it (sign-ins cancelled, edits closed, saved), page by page.
void Launcher::desktopLeavePage() {
    for (int step = 0; step < 16 && desktopSheet(); ++step) back();
}

// A click on the sidebar or the top bar's tools over Ustawienia or Profil: a heading folds, the
// toggle and a cog act in place; anything else leaves the page for the library and acts there.
bool Launcher::desktopChromeClick(float mouse_x, float mouse_y, bool double_click) {
    const bool settings = desktopPageDocked() && topModal() == Modal::none && !friends_open_ && !menu_open_ && !color_editor_.open;
    const bool profile = profileDocked() && profile_.open && topModal() == Modal::profile;
    const bool friends = friendsDocked() && topModal() == Modal::none, discord = discordDocked() && topModal() == Modal::none && !desktop_menu_ && !desktop_downloads_open_;
    if (!settings && !profile && !friends && !discord) return false;
    const float scale = desktopScale(), x = mouse_x / scale, y = mouse_y / scale;
    const auto L = desktopLayout();
    const auto hit = desktopHit(x, y);
    if (y < title_h) {
        if ((profile || friends || discord) && (hit.target == Target::minimize || hit.target == Target::maximize || hit.target == Target::close)) {
            if (!double_click) desktopActivate(hit);
            return true;
        }
        if (hit.target != Target::tool && hit.target != Target::search && hit.target != Target::search_clear && hit.target != Target::search_scope && hit.target != Target::search_installed && hit.target != Target::sidebar_toggle) return false;
    } else if (x >= L.sidebarRight()) return discord; // Under Discord's page: nothing of the library.
    if (hit.target == Target::none) return true; // The sidebar's empty space.
    if (desktopSearchesSettings() && hit.target == Target::search) { // The one field: here it looks through the settings.
        desktopSettingsSearchFocus(true);
        if (desktopSettingsSearchFocused()) desktopTextPress(L.searchTextLeft(0), x, scale, double_click, false);
        return true;
    }
    if (desktopSearchesSettings() && hit.target == Target::search_clear) { desktopSettingsSearchClear(false); return true; }
    if (hit.target == Target::search_installed) { if (!double_click) toggleDesktopInstalled(); return true; }
    const auto rows = desktopRows();
    const bool row = hit.target == Target::sidebar_row && hit.index >= 0 && hit.index < static_cast<int>(rows.size());
    if ((row && rows[static_cast<size_t>(hit.index)].heading) || hit.target == Target::sidebar_toggle || hit.target == Target::sidebar_settings) {
        if (!double_click) desktopActivate(hit);
        return true;
    }
    if (row && rows[static_cast<size_t>(hit.index)].entry >= 0 && rows[static_cast<size_t>(hit.index)].entry == desktopActiveEntry()) return true; // Already there.
    // Centrum powiadomień is a drawer over the page: the page stays where it is.
    if (hit.target == Target::tool) {
        const auto tools = desktopTools();
        if (hit.index >= 0 && hit.index < static_cast<int>(tools.size()) && tools[static_cast<size_t>(hit.index)] == desktop_ui::Tool::notifications) {
            if (!double_click) desktopToolPick(desktop_ui::Tool::notifications);
            return true;
        }
    }
    const bool prev_switching = std::exchange(desktop_switching_page_, true);
    if (settings) desktopLeavePage();
    else if (friends) closeFriends();
    else if (discord) discordUndock();
    else closeProfile();
    if (!desktopActive()) { desktop_switching_page_ = prev_switching; return true; }
    desktop_hover_ = {};
    desktopClick(mouse_x, mouse_y, double_click);
    desktop_switching_page_ = prev_switching;
    return true;
}

// The pointer over them: their hover, as in the library.
bool Launcher::desktopChromeMove(float mouse_x, float mouse_y) {
    const bool settings = desktopPageDocked() && topModal() == Modal::none && !friends_open_;
    const bool profile = profileDocked() && profile_.open && topModal() == Modal::profile;
    const bool friends = friendsDocked() && topModal() == Modal::none, discord = discordDocked() && topModal() == Modal::none && !desktop_menu_ && !desktop_downloads_open_;
    if (!settings && !profile && !friends && !discord) return false;
    const float scale = desktopScale(), x = mouse_x / scale, y = mouse_y / scale;
    const bool chrome = y < title_h || x < desktopLayout().sidebarRight();
    const auto hit = chrome ? desktopHit(x, y) : desktop_ui::Hit{};
    if (!(hit == desktop_hover_)) {
        desktop_hover_ = hit;
        desktop_hover_at_ = GetTickCount64();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    return chrome && hit.target != Target::caption && hit.target != Target::none;
}

// Profil's canvas: docked, the library's place at desktop proportions; else the screen's.
Viewport Launcher::profileViewport() const {
    if (!profileDocked()) return renderer_.viewport();
    const auto view = renderer_.desktopViewport();
    const auto dock = desktopDock();
    Viewport docked;
    docked.scale = view.scale * profile_compact;
    docked.width = (dock.right - dock.left) / profile_compact;
    docked.height = (dock.bottom - dock.top) / profile_compact;
    return docked;
}

std::pair<float, float> Launcher::profilePoint(float mouse_x, float mouse_y) const {
    const auto view = profileViewport();
    if (!profileDocked()) return {mouse_x / view.scale, mouse_y / view.scale};
    const float scale = desktopScale();
    const auto dock = desktopDock();
    return {(mouse_x - dock.left * scale) / view.scale, (mouse_y - dock.top * scale) / view.scale};
}
