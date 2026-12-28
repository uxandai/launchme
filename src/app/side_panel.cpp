// The side panel (src/ui/side_panel.hpp): Interfejs → Pasek i widżety → Razem w panelu. The drawer gets a rail of
// sections and takes over what the bottom bar does: shortcuts over the widgets, Zasilanie, screenshots, sound, the
// network, the pads, friends, and over a game that game with the other running ones as cards beside the panel.
// LB and RB (Page Up, Page Down) change the section from anywhere in it; Right or Left past the contents reaches the
// rail and the cards. The sections are the drawer's own views: widgets, its pages (drawer_page.cpp) and the friends.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../artwork/image_codec.hpp"
#include "../platform/screen_capture.hpp"

#include <algorithm>
#include <cmath>

using drawer_page::Id;
using drawer_page::Kind;
using drawer_page::Page;
using drawer_page::Row;
using side_panel::Section;

namespace {
constexpr int fps_steps[] = {0, 30, 60, 120};
constexpr size_t panel_shots = 6;

Page pageOf(Section section) {
    switch (section) {
    case Section::music: return Page::music;
    case Section::game: return Page::game;
    case Section::power: return Page::power;
    case Section::screenshots: return Page::screenshots;
    case Section::audio: return Page::audio;
    case Section::network: return Page::network;
    case Section::controllers: return Page::controllers;
    default: return Page::none;
    }
}
}

bool Launcher::panelCombined() const { return settings_.panel_combined && (!desktop_mode_ || gameOverlayOpen()); }

float Launcher::panelContents() const { // The left edge of the drawer's contents, without its motion.
    const float width = drawerViewport().width;
    return side_panel::left(width, panelCombined()) + (panelCombined() ? side_panel::rail_width : 0);
}

// The game the panel is about: the one under it, else the one started last that still runs.
std::string Launcher::panelGameKey() const {
    if (overlay_target_) return overlay_target_->key;
    const std::pair<const std::string, GameSession>* latest = nullptr;
    for (const auto& entry : game_sessions_)
        if ((entry.second.running() || entry.second.frozen()) && (!latest || entry.second.startedAt() > latest->second.startedAt())) latest = &entry;
    return latest ? latest->first : std::string{};
}

std::vector<side_panel::Item> Launcher::panelItems() const {
    std::vector<side_panel::Item> items;
    if (!panelGameKey().empty()) items.push_back({Section::game, tr(L"Gra"), 0xE768});
    items.push_back({Section::widgets, tr(L"Widżety"), 0xE7B3, static_cast<int>(notification_center_.unreadCount())});
    items.push_back({Section::music, tr(L"Muzyka"), 0xE8D6});
    if (powerWidgetOffered()) items.push_back({Section::power, tr(L"Bateria i moc"), 0xE945});
    if (profileAllows(profiles::Action::screenshots)) items.push_back({Section::screenshots, tr(L"Zrzuty ekranu"), 0xE91B});
    items.push_back({Section::audio, tr(L"Dźwięk"), 0xE767});
    if (networkWidgetOffered()) items.push_back({Section::network, tr(L"Sieć"), 0xE701});
    items.push_back({Section::controllers, tr(L"Kontrolery"), 0xE7FC});
    if (profileAllows(profiles::Action::friends)) items.push_back({Section::friends, tr(L"Znajomi"), 0xE716});
    if (profileAllows(profiles::Action::settings)) items.push_back({Section::settings, tr(L"Ustawienia"), 0xE713});
    items.push_back({Section::leave, tr(L"Zasilanie"), 0xE7E8});
    return items;
}

Section Launcher::panelSection() const {
    if (plugin_drawer_active_) return Section::widgets;
    if (friends_list_) return Section::friends;
    switch (drawer_page_.page) {
    case Page::music: return Section::music;
    case Page::game: return Section::game;
    case Page::power: return Section::power;
    case Page::screenshots: return Section::screenshots;
    case Page::audio: return Section::audio;
    case Page::network: return Section::network;
    case Page::controllers: return Section::controllers;
    default: return Section::widgets;
    }
}

int Launcher::panelIndex(const std::vector<side_panel::Item>& items) const {
    if (panel_.rail >= 0 && panel_.rail < static_cast<int>(items.size())) return panel_.rail;
    const auto open = panelSection();
    for (size_t i = 0; i < items.size(); ++i) if (items[i].section == open) return static_cast<int>(i);
    return 0;
}

void Launcher::panelRepaint() { invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE); }

// ---- The sections ---------------------------------------------------------------------------------------

void Launcher::panelShow(Section section) {
    if (!friends_open_) return;
    const auto prev = panelSection();
    const bool already_open = friends_progress_ > 0.1f;
    closeFriendChat();
    dashboardEdit(false);
    dropPluginCommand();
    if (plugin_drawer_active_) { plugin_drawer_active_ = false; renderer_.resetPluginThumbnails(0); }
    panel_.shortcut = panel_.recent = -1; panel_.asked.clear();
    panelDevices(section);
    friends_list_ = section == Section::friends;
    drawer_page_ = {};
    if (friends_list_) { friends_back_ = false; friends_scroll_ = 0; loadFriends(); friends_tabs_focus_ = friendTabs(); }
    else if (const auto page = pageOf(section); page != Page::none) {
        openDrawerPage(page, true);
        if (page == Page::screenshots) panelShots();
        if (page == Page::game) panelGames();
    } else {
        const auto layout = dashboardLayout();
        dashboard_tile_ = layout.items.empty() ? friends_layout::dashboard::reorganize : layout.items.front().source;
        dashboard_scroll_ = 0;
        if (!panelShortcuts().empty()) panel_.shortcut = 0;
    }
    const bool animate = !settings_.less_motion && settings_.screen_transitions;
    panel_.section_fade = (already_open && section != prev && animate) ? 0.0f : 1.0f;
    if (!already_open) panel_.recent_fade = (section == Section::game && !panel_.games.empty()) ? 1.0f : 0.0f;
    drawer_glide_.valid = false;
    panelRepaint();
}

// LB and RB: the next section; the two at the foot are only reached on the rail.
void Launcher::panelStep(int amount) {
    if (!friends_open_ || !panelCombined()) return;
    const auto items = panelItems();
    const auto open = panelSection();
    int at = 0;
    for (size_t i = 0; i < items.size(); ++i) if (items[i].section == open) at = static_cast<int>(i);
    const int next = at + (amount < 0 ? -1 : 1);
    if (next < 0 || next >= static_cast<int>(items.size()) || side_panel::atFoot(items[static_cast<size_t>(next)].section)) { navigationBoundary(); return; }
    const bool rail = panel_.rail >= 0;
    panelShow(items[static_cast<size_t>(next)].section);
    panel_.rail = rail ? next : -1;
    audio_.navigate();
}

void Launcher::panelRail(int index, bool act) {
    const auto items = panelItems();
    if (index < 0 || index >= static_cast<int>(items.size())) { navigationBoundary(); return; }
    const auto section = items[static_cast<size_t>(index)].section;
    if (!side_panel::atFoot(section)) {
        if (section != panelSection() || plugin_drawer_active_) panelShow(section);
        panel_.rail = act ? -1 : index;
        audio_.navigate();
        panelRepaint();
        return;
    }
    panel_.rail = index;
    if (!act) { audio_.navigate(); panelRepaint(); return; }
    if (section == Section::leave) { openPowerMenu(); panelRepaint(); return; }
    const auto target = overlay_target_;
    if (gameOverlayOpen()) overlayDashboard(); else closeFriends();
    openSettings();
    if (target) overlay_return_ = target; // Out of Settings: the game again.
}

// The shortcuts over the widgets: what the bottom bar leads to on the home; over a game none.
std::vector<places::Tile> Launcher::panelShortcuts() const {
    std::vector<places::Tile> tiles;
    if (!panelCombined() || gameOverlayOpen() || dashboardEditing()) return tiles;
    const auto add = [&](places::Id id, std::wstring title, wchar_t icon, int badge = 0) {
        places::Tile tile; tile.id = id; tile.title = std::move(title); tile.icon = icon; tile.badge = badge; tiles.push_back(std::move(tile));
    };
    add(places::Id::search, tr(L"Szukaj"), 0xE721);
    add(places::Id::library, tr(L"Gry"), 0xE8F1);
    if (storeTabCount() > 0 && profileAllows(profiles::Action::stores)) add(places::Id::stores, tr(L"Sklepy"), 0xE719);
    if (profileAllows(profiles::Action::install)) add(places::Id::downloads, tr(L"Pobierania"), 0xE896, downloadsMoving());
    return tiles;
}

float Launcher::dashboardHeight() const { // The room the widgets scroll in: the shortcuts stand over them.
    return drawerViewport().height - (panelShortcuts().empty() ? 0.0f : side_panel::shortcuts_room);
}
int Launcher::dashboardHit(float drawer_left, float x, float y) const {
    const auto shortcuts = panelShortcuts();
    const float height = dashboardHeight(), room = shortcuts.empty() ? 0.0f : side_panel::shortcuts_room;
    if (y >= friends_layout::dashboard::grid_top - 8) {
        y -= room;
        if (y < friends_layout::dashboard::grid_top - 8) return friends_layout::dashboard::no_hit;
    }
    const auto layout = dashboardLayout();
    const int hit = layout.hit(drawer_left, x, y, std::min(dashboard_scroll_, layout.maxScroll(height)), height);
    return panelCombined() && (hit == friends_layout::dashboard::power || hit == friends_layout::dashboard::settings) ? friends_layout::dashboard::no_hit : hit;
}

// ---- Moving in it ---------------------------------------------------------------------------------------

// Before the drawer's own movement; false: it is not the panel's business.
bool Launcher::panelMove(int horizontal, int vertical) {
    namespace board = friends_layout::dashboard;
    if (!panelCombined() || !friends_open_ || friendChatOpen() || dashboardEditing() || dashboard_press_source_ || (!horizontal && !vertical)) return false;
    const int outwards = -1; // The rail is always on the left side of the panel.
    const auto items = panelItems();
    if (panel_.recent >= 0) {
        const int count = static_cast<int>(panel_.games.size());
        if (vertical) {
            const int next = std::clamp(panel_.recent_action + (vertical > 0 ? 1 : -1), 0, 1);
            if (next == panel_.recent_action) { navigationBoundary(); return true; }
            panel_.recent_action = next; panel_.asked.clear();
        } else if (const int next = panel_.recent + horizontal; next >= count) { // Past the last card: the panel again.
            panel_.recent = -1; panel_.asked.clear();
            panel_.rail = panelIndex(items);
        } else if (next < 0) { navigationBoundary(); return true; }
        else { panel_.recent = next; panel_.recent_action = 0; panel_.asked.clear(); }
        audio_.navigate(); panelRepaint();
        return true;
    }
    const auto cards = [&] {
        if (panelSection() != Section::game || panel_.games.empty()) return false;
        panel_.rail = -1; panel_.recent = std::clamp(static_cast<int>(std::lround(panel_.recent_at)), 0, static_cast<int>(panel_.games.size()) - 1); panel_.recent_action = 0;
        audio_.navigate(); panelRepaint();
        return true;
    };
    if (panel_.rail >= 0) {
        if (vertical) {
            const int next = std::clamp(panel_.rail + (vertical > 0 ? 1 : -1), 0, static_cast<int>(items.size()) - 1);
            if (next == panel_.rail) navigationBoundary(); else panelRail(next, false);
            return true;
        }
        if (horizontal == -outwards) { panel_.rail = -1; audio_.navigate(); panelRepaint(); }
        else if (outwards > 0 || !cards()) navigationBoundary();
        return true;
    }
    if (plugin_drawer_active_) return false;
    const auto section = panelSection();
    if (vertical) {
        if (section != Section::widgets) return false;
        const auto shortcuts = panelShortcuts();
        const auto layout = dashboardLayout();
        const auto shortcutBelow = [&](float cx) {
            int best = !layout.items.empty() ? layout.items.front().source : !layout.extras.empty() ? layout.extras.front().source : board::reorganize;
            float best_score = 1e9f;
            for (const auto& item : layout.items) {
                const float ix = (item.box.left + item.box.right) * 0.5f;
                const float score = item.box.top * 4.0f + std::abs(ix - cx);
                if (score < best_score) { best_score = score; best = item.source; }
            }
            return best;
        };
        if (panel_.shortcut >= 0) {
            const float sx = (static_cast<float>(panel_.shortcut) + 0.5f) / std::max(1.0f, static_cast<float>(shortcuts.size())) * friends_layout::drawer_width;
            panel_.shortcut = -1;
            dashboard_tile_ = vertical > 0 ? shortcutBelow(sx) : static_cast<int>(board::reorganize);
            dashboardEnsureVisible();
        } else if (vertical > 0 && board::toolbar(dashboard_tile_) && !shortcuts.empty()) {
            const auto r = layout.button(dashboard_tile_);
            panel_.shortcut = std::clamp(static_cast<int>((r.left + r.right) * 0.5f / friends_layout::drawer_width * static_cast<float>(shortcuts.size())), 0, static_cast<int>(shortcuts.size()) - 1);
        }
        else if (vertical < 0 && !board::toolbar(dashboard_tile_) && board::toolbar(layout.move(dashboard_tile_, 0, -1))) {
            if (shortcuts.empty()) dashboard_tile_ = board::reorganize;
            else {
                const auto r = layout.tile(dashboard_tile_);
                panel_.shortcut = std::clamp(static_cast<int>((r.left + r.right) * 0.5f / friends_layout::drawer_width * static_cast<float>(shortcuts.size())), 0, static_cast<int>(shortcuts.size()) - 1);
            }
            dashboard_scroll_ = 0;
        } else return false;
        audio_.navigate(); drawer_glide_.valid = false; panelRepaint();
        return true;
    }
    if (section == Section::widgets) {
        if (panel_.shortcut >= 0) {
            const int next = panel_.shortcut + horizontal;
            if (next >= 0 && next < static_cast<int>(panelShortcuts().size())) { panel_.shortcut = next; audio_.navigate(); panelRepaint(); return true; }
        } else {
            const int next = dashboardLayout().move(dashboard_tile_, horizontal, 0);
            if (next != dashboard_tile_ && next != board::power && next != board::settings) return false;
        }
    } else if (section == Section::friends) {
        if (friendTabs() && friendTab() + horizontal >= 0 && friendTab() + horizontal <= static_cast<int>(friend_networks_.size())) return false;
    } else if (const auto* row = drawer_page_.focused()) {
        if (row->kind == Kind::player && (music_.active || media_.active) && row->chosen + horizontal >= 0 && row->chosen + horizontal <= 2) return false;
        if (row->kind == Kind::choice && ((horizontal > 0) || row->chosen > 0)) return false;
        if (row->kind == Kind::slider) return false;
        if (row->kind == Kind::pictures && row->chosen + horizontal >= 0 && row->chosen + horizontal < static_cast<int>(row->images.size())) return false;
    }
    if (horizontal == outwards) { panel_.rail = panelIndex(items); audio_.navigate(); panelRepaint(); }
    else if (outwards < 0 || !cards()) navigationBoundary();
    return true;
}

bool Launcher::panelAccept() {
    if (!panelCombined() || !friends_open_ || friendChatOpen()) return false;
    if (panel_.recent >= 0) { panelRecentRun(panel_.recent, panel_.recent_action); return true; }
    if (panel_.rail >= 0) { panelRail(panel_.rail, true); return true; }
    if (panelSection() == Section::widgets && !plugin_drawer_active_ && panel_.shortcut >= 0) {
        const auto shortcuts = panelShortcuts();
        if (panel_.shortcut >= static_cast<int>(shortcuts.size())) { panel_.shortcut = -1; return true; }
        const auto id = shortcuts[static_cast<size_t>(panel_.shortcut)].id;
        closeFriends();
        placeRun(id);
        return true;
    }
    return false;
}

// Back: from the cards to the panel, from a plugin's page to the widgets and out of a conversation (friendsBack), else out.
bool Launcher::panelBack() {
    if (!panelCombined() || !friends_open_ || dashboardEditing() || plugin_drawer_active_ || friend_chat_.open) return false;
    if (panel_.recent >= 0) { panel_.recent = -1; panel_.asked.clear(); audio_.navigate(); panelRepaint(); return true; }
    if (gameOverlayOpen()) { dismissGameOverlay(); return true; }
    closeFriends();
    return true;
}

// `x`, `y`: of the whole screen. True: the panel took it.
bool Launcher::panelClick(float x, float y) {
    if (!panelCombined() || !friends_open_) return false;
    const auto view = drawerViewport();
    const float left = side_panel::left(view.width, true), contents = panelContents();
    if (x < left) {
        if (panelSection() == Section::game && !panel_.games.empty()) {
            const side_panel::Recent layout{left, view.height, static_cast<int>(panel_.games.size())};
            const int front = std::clamp(static_cast<int>(std::lround(panel_.recent_at)), 0, static_cast<int>(panel_.games.size()) - 1);
            for (int which = 0; which < 2; ++which) if (layout.button(which).contains(x, y)) { panelRecentRun(front, which); return true; }
            for (int i = 0; i < static_cast<int>(panel_.games.size()); ++i)
                if (layout.card(i, panel_.recent_at).contains(x, y)) {
                    if (i == front) panelRecentRun(i, 0);
                    else { panel_.rail = -1; panel_.recent = i; panel_.recent_action = 0; panel_.asked.clear(); audio_.navigate(); panelRepaint(); }
                    return true;
                }
        }
        if (gameOverlayOpen()) dismissGameOverlay(); else closeFriends();
        return true;
    }
    const auto items = panelItems();
    const float rail = left;
    if (x >= rail && x < rail + side_panel::rail_width) {
        if (const int hit = side_panel::Rail{items, rail, view.height}.hit(x, y); hit >= 0) panelRail(hit, true);
        return true;
    }
    panel_.rail = panel_.recent = -1;
    if (panelSection() == Section::widgets && !plugin_drawer_active_ && !dashboardEditing()) {
        const auto shortcuts = panelShortcuts();
        for (int i = 0; i < static_cast<int>(shortcuts.size()); ++i)
            if (side_panel::shortcut(contents, i, static_cast<int>(shortcuts.size())).contains(x, y)) { panel_.shortcut = i; panelAccept(); return true; }
        panel_.shortcut = -1;
    }
    return false;
}
bool Launcher::panelHover(float x, float y) const { // Something to click under the pointer.
    if (!panelCombined() || !friends_open_) return false;
    const auto view = drawerViewport();
    const float left = side_panel::left(view.width, true), contents = panelContents(), rail = left;
    if (x >= rail && x < rail + side_panel::rail_width) return side_panel::Rail{panelItems(), rail, view.height}.hit(x, y) >= 0;
    if (x < left && panelSection() == Section::game && !panel_.games.empty()) {
        const side_panel::Recent layout{left, view.height, static_cast<int>(panel_.games.size())};
        for (int i = 0; i < 2; ++i) if (layout.button(i).contains(x, y)) return true;
        for (int i = 0; i < static_cast<int>(panel_.games.size()); ++i) if (layout.card(i, panel_.recent_at).contains(x, y)) return true;
    }
    const auto shortcuts = panelSection() == Section::widgets ? panelShortcuts() : std::vector<places::Tile>{};
    for (int i = 0; i < static_cast<int>(shortcuts.size()); ++i) if (side_panel::shortcut(contents, i, static_cast<int>(shortcuts.size())).contains(x, y)) return true;
    return false;
}

// ---- The running games as cards --------------------------------------------------------------------------

void Launcher::panelGames() {
    panel_.games = switcherGames();
    const auto key = panelGameKey();
    std::stable_partition(panel_.games.begin(), panel_.games.end(), [&](const Game& game) { return gameKey(game) == key; });
    std::erase_if(panel_.frames, [&](const auto& frame) { return !game_sessions_.contains(frame.first); });
    panel_.recent_at = 0;
    for (const auto& game : panel_.games) {
        const auto* art = art_.peek(gameKey(game));
        if (!art || (!art->cover && !art->poster)) requestArt(game, CoverMessage::Kind::cover);
        if (!panel_.frames.contains(gameKey(game)) && (!art || !art->hero)) requestArt(game, CoverMessage::Kind::hero);
    }
}

// What the game shows as Guide opens over it: its card's picture until the next time.
void Launcher::panelFrame(const GameWindow& target) {
#ifdef _WIN32
    if (!panelCombined() || !runtime_started_) return;
    screen_capture::Request request;
    request.target_window = target.window;
    runOnWorker([request] {
        const auto shot = screen_capture::capture(request);
        if (!shot.ok) return ImageBytes{};
        // Small enough to stay in memory for every running game: 1280 pixels wide.
        const auto whole = image_codec::encodeJpeg(shot.image, 0.9f);
        const auto fitted = image_codec::decode(whole, [](const image_codec::Info& info) -> std::optional<image_codec::Size> {
            const uint32_t width = std::min(info.width, 1280u);
            return image_codec::Size{width, std::max(1u, info.height * width / std::max(1u, info.width))};
        });
        auto jpeg = fitted ? image_codec::encodeJpeg(*fitted, 0.85f) : whole;
        return jpeg.empty() ? ImageBytes{} : shareImage(std::move(jpeg));
    }, [key = target.key](Launcher& app, std::optional<ImageBytes> frame) {
        if (!frame || !*frame) return;
        app.panel_.frames[key] = std::move(*frame);
        app.invalidateGameOverlay();
    });
#else
    (void)target;
#endif
}

void Launcher::panelRecentRun(int index, int action) {
    if (index < 0 || index >= static_cast<int>(panel_.games.size())) return;
    const auto game = panel_.games[static_cast<size_t>(index)];
    const auto key = gameKey(game);
    if (action == 1) {
        // What was not saved in it is lost: asked first, as the row in the panel does.
        if (panel_.asked != key) { panel_.asked = key; audio_.context(); panelRepaint(); return; }
        panel_.asked.clear();
        closeGame(game);
        if (overlay_target_ && key == overlay_target_->key && !game_sessions_.contains(key)) { overlayDashboard(); return; }
        const float at = panel_.recent_at;
        panelGames();
        panel_.recent = panel_.games.empty() ? -1 : std::min(index, static_cast<int>(panel_.games.size()) - 1);
        panel_.recent_at = std::min(at, std::max(0.0f, static_cast<float>(panel_.games.size()) - 1));
        drawerPageRepaint();
        return;
    }
    if (overlay_target_ && key == overlay_target_->key) { dismissGameOverlay(); return; }
    const bool overlay = gameOverlayOpen(), switched = switchToGame(game); // While the overlay still holds the foreground.
    if (overlay) closeGameOverlay(false); else closeFriends();
    if (!switched) showNotification(NotificationKind::error, tr(L"Nie można przełączyć gry"), game.name);
}

// ---- The sections' pages ----------------------------------------------------------------------------------

void Launcher::panelDevices(Section section) {
    const auto panel = section == Section::audio ? std::optional(devices::Panel::audio) : section == Section::controllers ? std::optional(devices::Panel::controllers) : std::nullopt;
    if (!panel) {
        if (panel_.devices && device_service_) { if (devicesOpen()) device_service_->open(device_state_.panel); else device_service_->close(); }
        panel_.devices.reset();
        return;
    }
    panel_.devices = device_popup::State{};
    panel_.devices->panel = *panel;
    panel_.devices->overlay = gameOverlayOpen();
    if (!device_service_ && runtime_started_) device_service_ = windowsDeviceService();
    if (device_service_) device_service_->open(*panel);
    next_popup_poll_ = 0;
    panel_.devices->rebuild(connected_pads_);
}

// The newest screenshots, of the game under the panel when it has any.
void Launcher::panelShots() {
    if (!screenshots_.scanned_once) {
        if (!screenshots_.scan_busy && place_scan_) refreshScreenshots();
        return;
    }
    const auto key = panelGameKey();
    if (panel_.shots_from == screenshots_.revision + 1 && panel_.shots_game == key) return; // Called every frame.
    panel_.shots_from = screenshots_.revision + 1; panel_.shots_game = key;
    std::vector<screenshots::Entry> list;
    for (const bool own : {true, false}) {
        if (!list.empty()) break;
        for (const auto& shot : screenshots_.ui.all) if (!own || (!key.empty() && shot.game_key == key)) list.push_back(shot);
    }
    std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.captured_at > b.captured_at; });
    if (list.size() > panel_shots) list.resize(panel_shots);
    const auto same = list.size() == panel_.shots.size() && std::equal(list.begin(), list.end(), panel_.shots.begin(), [](const auto& a, const auto& b) { return a.id == b.first.id; });
    if (same) return;
    panel_.shots.clear();
    for (auto& shot : list) panel_.shots.emplace_back(std::move(shot), ImageBytes{});
    for (const auto& [shot, bytes] : panel_.shots)
        runOnWorker([small_one = shot.thumbnail, file = shot.path] { return readScreenshotFile(small_one.empty() ? file : small_one, file); }, [id = shot.id](Launcher& app, std::optional<ImageBytes> picture) {
            for (auto& one : app.panel_.shots) if (one.first.id == id && picture) one.second = *picture;
            if (app.friends_open_ && app.drawer_page_.page == Page::screenshots) app.drawerPageRepaint();
        });
}

std::wstring Launcher::playedText(const std::string& key) const {
    const auto session = game_sessions_.find(key);
    if (session == game_sessions_.end()) return tr(L"Teraz grasz");
    if (session->second.frozen()) return tr(L"Wstrzymana");
    const int minutes = static_cast<int>(session->second.playedMs() / 60000);
    return minutes > 0 ? tr(L"Grasz od ") + power_plan::duration(minutes) : std::wstring(tr(L"Teraz grasz"));
}
void Launcher::overlayShot() {
    closeGameOverlay(true);
    panel_shot_at_ = GetTickCount64() + 450;
}

// The rows of the pages the panel adds to the drawer's (drawerPageBuild).
void Launcher::panelRows(std::vector<Row>& rows) {
    const auto add = [&](Id id, Kind kind, std::wstring title, std::wstring line = {}) -> Row& {
        Row row; row.id = id; row.kind = kind; row.title = std::move(title); row.text = std::move(line);
        rows.push_back(std::move(row));
        return rows.back();
    };
    switch (drawer_page_.page) {
    case Page::music: {
        const auto* old = drawer_page_.focused();
        const int max_btn = (!music_.active && media_.active) ? 2 : 3;
        add(Id::player, Kind::player, {}).chosen = old && old->id == Id::player ? std::clamp(old->chosen, 0, max_btn) : 1;
        {
            auto& vol = add(Id::music_volume, Kind::slider, tr(L"Głośność muzyki"));
            vol.minimum = 0; vol.maximum = 100; vol.unit = L"%";
            vol.value = static_cast<int>(std::lround(settings_.music_player_volume * 100.0f));
        }
        if (!gameOverlayOpen()) add(Id::soundtrack, Kind::action, tr(L"Odtwarzacz soundtracków")).icon = 0xE8D6;
        const auto& album = music_.active ? music_.playing_album : music_.session.current_album;
        const bool ordered = music_.active && music_.play_order.size() == album.tracks.size();
        const size_t total = album.tracks.size();
        constexpr size_t max_queue = 10;
        size_t cur_pos = 0;
        if (ordered) {
            for (size_t i = 0; i < total; ++i)
                if (music_.play_order[i] == music_.playing_index) { cur_pos = i; break; }
        } else if (music_.active && music_.playing_index >= 0 && static_cast<size_t>(music_.playing_index) < total) {
            cur_pos = static_cast<size_t>(music_.playing_index);
        } else if (music_.session.track_index >= 0 && static_cast<size_t>(music_.session.track_index) < total) {
            cur_pos = static_cast<size_t>(music_.session.track_index);
        }
        const size_t start = total <= max_queue ? 0 : std::min(cur_pos, total - max_queue);
        const size_t end = std::min(total, start + max_queue);
        for (size_t i = start; i < end; ++i) {
            const int index = ordered ? music_.play_order[i] : static_cast<int>(i);
            if (index < 0 || index >= static_cast<int>(total)) continue;
            const auto& track = album.tracks[static_cast<size_t>(index)];
            auto& item = add(Id::track, Kind::pick, std::to_wstring(i + 1) + L". " + track.title);
            item.key = std::to_wstring(index);
            item.value = index;
            item.on = music_.active && index == music_.playing_index;
        }
        break;
    }
    case Page::game: {
        const auto key = panelGameKey();
        const auto session = game_sessions_.find(key);
        if (key.empty()) { add(Id::note, Kind::note, {}, tr(L"Żadna gra nie jest uruchomiona.")); return; }
        const bool frozen = session != game_sessions_.end() && session->second.frozen();
        auto& game = add(Id::game, Kind::game, libraryGameName(key), playedText(key));
        if (const auto* art = art_.find(key)) game.images = {art->poster ? art->poster : art->cover};
        const bool here = overlay_target_.has_value();
        if (here && settings_.game_fps) {
            auto& numbers = add(Id::readouts, Kind::readouts, {});
            const auto& fps = overlay_snapshot_.fps;
            numbers.options.push_back((fps.fps > 0 ? std::to_wstring(static_cast<int>(fps.fps + 0.5)) : std::wstring(L"—")) + L"|FPS");
            if (fps.low > 0) numbers.options.push_back(std::to_wstring(static_cast<int>(fps.low + 0.5)) + L"|1% low");
            if (sensors_.gpu) numbers.options.push_back(std::to_wstring(static_cast<int>(*sensors_.gpu)) + L"°|GPU");
            if (sensors_.cpu) numbers.options.push_back(std::to_wstring(static_cast<int>(*sensors_.cpu)) + L"°|CPU");
        }
        add(Id::resume, Kind::action, tr(L"Wróć do gry")).icon = 0xE768;
        if (settings_.quick_resume && !frozen && session != game_sessions_.end()) add(Id::suspend, Kind::action, tr(L"Wstrzymaj grę")).icon = 0xE769;
        const bool asked = drawer_page_asked_ == Id::close;
        auto& close = add(Id::close, Kind::action, asked ? tr(L"Na pewno? Naciśnij jeszcze raz") : tr(L"Zamknij grę"));
        close.icon = 0xE711; close.danger = true;
#ifndef __APPLE__
        if (here && profileAllows(profiles::Action::settings)) {
            auto& limit = add(Id::fps_limit, Kind::choice, tr(L"Limit klatek"));
            const int now_limit = gameFpsLimit(key);
            for (const int step : panelLimits()) {
                limit.options.push_back(step ? std::to_wstring(step) : std::wstring(tr(L"Brak")));
                if (step == now_limit) limit.chosen = static_cast<int>(limit.options.size()) - 1;
            }
            auto& counter = add(Id::fps, Kind::toggle, tr(L"Licznik klatek"));
            counter.on = settings_.game_fps && settings_.hud_enabled && std::find(settings_.hud_pins.begin(), settings_.hud_pins.end(), "fps") != settings_.hud_pins.end();
        }
#endif
        return;
    }
    case Page::screenshots: {
        if (overlay_target_) add(Id::capture, Kind::action, tr(L"Zrób zrzut ekranu")).icon = 0xE722;
        if (overlay_target_ && clipReady()) add(Id::clip, Kind::action, clips_.saving ? tr(L"Zapisywanie…") : tr(L"Zapisz ostatnie 30 sekund")).icon = 0xE7C8;
        for (size_t i = 0; i < panel_.shots.size(); i += 2) {
            auto& pair = add(Id::shots, Kind::pictures, {});
            pair.key = std::to_wstring(i);
            for (size_t at = i; at < std::min(panel_.shots.size(), i + 2); ++at) pair.images.push_back(panel_.shots[at].second);
            pair.chosen = panel_.shot >= static_cast<int>(i) && panel_.shot < static_cast<int>(i + pair.images.size()) ? panel_.shot - static_cast<int>(i) : 0;
        }
        if (panel_.shots.empty()) add(Id::note, Kind::note, {}, screenshots_.scan_busy ? tr(L"Szukam zrzutów…") : tr(L"Tu trafią Twoje zdjęcia z gier"));
        add(Id::more, Kind::action, tr(L"Wszystkie zrzuty")).icon = 0xE8B9;
        return;
    }
    case Page::audio: case Page::controllers: {
        if (!panel_.devices) return;
        for (const auto& row : panel_.devices->rows) {
            using Popup = device_popup::Kind;
            if (row.kind == Popup::volume) {
                const auto& output = panel_.devices->data.audio[0];
                auto& slider = add(Id::volume, Kind::slider, row.title);
                slider.value = static_cast<int>(std::lround(output.volume * 100)); slider.maximum = 100; slider.unit = L"%"; slider.enabled = output.available;
            } else if (row.kind == Popup::mute) add(Id::mute, Kind::toggle, row.title).on = row.checked;
            else if (row.kind == Popup::output) { auto& pick = add(Id::output, Kind::pick, row.title); pick.key = row.id; pick.on = row.checked; pick.icon = 0xE767; }
            else if (row.kind == Popup::pad) {
                auto& pad = add(Id::controller, Kind::pick, row.title, row.subtitle);
                pad.key = row.id; pad.on = row.connected; pad.icon = 0xE7FC;
            } else add(row.kind == Popup::pair ? Id::pair : Id::more, Kind::action, row.title);
        }
        return;
    }
    default: return;
    }
}

// Left and Right on a row of these pages.
bool Launcher::panelAdjust(const Row& row, int by) {
    if (row.id == Id::player) {
        const int max_btn = (!music_.active && media_.active) ? 2 : 3;
        drawer_page_.rows[static_cast<size_t>(drawer_page_.focus)].chosen = std::clamp(row.chosen + by, 0, max_btn);
        audio_.navigate(); panelRepaint();
        return true;
    }
    if (row.id == Id::music_volume) {
        musicSetVolume(static_cast<float>(std::clamp(row.value + by * 5, 0, 100)) / 100.0f);
        drawerPageRepaint();
        return true;
    }
    if (row.id == Id::volume && panel_.devices) { deviceVolume(*panel_.devices, static_cast<float>(row.value + by * 2) / 100); drawerPageRepaint(); return true; }
    if (row.id == Id::shots) {
        panel_.shot = std::stoi(row.key) + std::clamp(row.chosen + by, 0, std::max(0, static_cast<int>(row.images.size()) - 1));
        audio_.navigate(); drawerPageRepaint();
        return true;
    }
    if (row.id == Id::fps_limit) {
        const int next = row.chosen < 0 ? (by > 0 ? 0 : static_cast<int>(row.options.size()) - 1) : row.chosen + by;
        panelLimit(next);
        return true;
    }
    return false;
}
std::vector<int> Launcher::panelLimits() const {
    std::vector<int> steps(std::begin(fps_steps), std::end(fps_steps));
    const int own = overlay_target_ ? gameFpsLimit(overlay_target_->key) : 0;
    if (const auto at = std::lower_bound(steps.begin(), steps.end(), own); at == steps.end() || *at != own) steps.insert(at, own);
    return steps;
}
void Launcher::panelLimit(int step) {
    const auto steps = panelLimits();
    if (!overlay_target_ || step < 0 || step >= static_cast<int>(steps.size())) { navigationBoundary(); return; }
    const int limit = steps[static_cast<size_t>(step)];
    if (limit) limiterForOneGame();
    settings_.fps_game_limits[overlay_target_->key] = limit;
    settingsChanged(); updateLimiter();
    audio_.navigate(); drawerPageRepaint();
}

bool Launcher::panelPageAccept(const Row& row) {
    const auto key = panelGameKey();
    switch (row.id) {
    case Id::player:
        if (!music_.active && !media_.active) {
            if (row.chosen == 1 && !music_.session.current_album.tracks.empty()) {
                musicTogglePlayPause();
                drawerPageRepaint();
                return true;
            }
            if (!gameOverlayOpen()) { closeFriends(); openMusicPlayer(); }
            else navigationBoundary();
            return true;
        }
        if (music_.active) {
            if (row.chosen == 3) { musicStop(); audio_.context(); drawerPageRepaint(); return true; }
            mediaCommand(row.chosen == 0 ? media_session::Command::previous :
                         row.chosen == 2 ? media_session::Command::next : media_session::Command::play_pause);
            drawerPageRepaint();
            return true;
        }
        if (!(row.chosen == 0 ? media_.can_previous : row.chosen == 2 ? media_.can_next : media_.can_play_pause)) {
            navigationBoundary(); return true;
        }
        mediaCommand(row.chosen == 0 ? media_session::Command::previous :
                     row.chosen == 2 ? media_session::Command::next : media_session::Command::play_pause);
        return true;
    case Id::soundtrack:
        closeFriends(); openMusicPlayer();
        return true;
    case Id::track:
        if (!music_.active) musicPlayAlbum(music_.session.current_album, row.value, music_.session.shuffle);
        else if (row.value == music_.playing_index) mediaCommand(media_session::Command::play_pause);
        else musicPlayTrackIndex(row.value);
        drawerPageRepaint();
        return true;
    case Id::resume: {
        if (overlay_target_) { dismissGameOverlay(); return true; }
        const auto game = trackedGame(key);
        closeFriends();
        if (!switchToGame(game)) showNotification(NotificationKind::error, tr(L"Nie można przełączyć gry"), game.name);
        return true;
    }
    case Id::suspend:
        if (overlay_target_) { suspendOverlayGame(); return true; }
        freezeGame(key, true); audio_.context(); drawerPageRepaint();
        return true;
    case Id::close:
        if (drawer_page_asked_ != Id::close) { drawer_page_asked_ = Id::close; audio_.context(); drawerPageRepaint(); return true; }
        drawer_page_asked_ = Id::note;
        if (overlay_target_) closeOverlayGame();
        else { closeGame(trackedGame(key)); if (panelGameKey().empty() && !panelCombined()) closeDrawerPage(); else if (panelGameKey().empty()) panelShow(Section::widgets); else { panelGames(); drawerPageRepaint(); } }
        return true;
    case Id::fps_limit: panelLimit((row.chosen + 1) % static_cast<int>(row.options.size())); return true;
    case Id::fps: {
        auto& pins = settings_.hud_pins;
        if (row.on) std::erase(pins, "fps");
        else {
            settings_.game_fps = settings_.hud_enabled = true;
            if (std::find(pins.begin(), pins.end(), "fps") == pins.end()) pins.push_back("fps");
        }
        settingsChanged(); next_hud_at_ = 0; audio_.context(); drawerPageRepaint();
        return true;
    }
    case Id::capture: // The panel goes first: it would be in the picture.
        overlayShot();
        return true;
    case Id::clip:
        saveClip(); drawerPageRepaint();
        return true;
    case Id::shots: case Id::more:
        if (drawer_page_.page == Page::screenshots) {
            const int at = row.id == Id::shots ? std::stoi(row.key) + std::max(0, row.chosen) : -1;
            const auto shot = at >= 0 && at < static_cast<int>(panel_.shots.size()) ? panel_.shots[static_cast<size_t>(at)].first.id : std::string{};
            const auto target = overlay_target_;
            if (gameOverlayOpen()) overlayDashboard(); else closeFriends();
            openScreenshots();
            if (target) overlay_return_ = target;
            if (!shot.empty()) screenshotsShow(shot);
            return true;
        }
        drawerPageDevices(drawer_page_.page == Page::audio ? devices::Panel::audio : devices::Panel::controllers);
        return true;
    case Id::mute: case Id::output: case Id::controller: {
        if (!panel_.devices) return true;
        const auto& list = panel_.devices->rows;
        const auto wanted = row.id == Id::mute ? device_popup::Kind::mute : row.id == Id::output ? device_popup::Kind::output : device_popup::Kind::pad;
        const auto found = std::find_if(list.begin(), list.end(), [&](const auto& one) { return one.kind == wanted && (row.id == Id::mute || one.id == row.key); });
        if (found != list.end()) deviceAct(*panel_.devices, device_popup::Row(*found));
        drawerPageRepaint();
        return true;
    }
    default: return false;
    }
}

// ---- Frames -------------------------------------------------------------------------------------------------

bool Launcher::tickPanel(float dt) {
    if (!panelCombined()) return false;
    if (!friends_open_) {
        if (friends_progress_ <= 0.003f) { panel_.recent_fade = 0.0f; panel_.section_fade = 1.0f; }
        return false;
    }
    bool moved = false;
    const bool animate = !settings_.less_motion && settings_.screen_transitions;
    const float want_recent = (panelSection() == Section::game && !panel_.games.empty()) ? 1.0f : 0.0f;
    if (panel_.recent_fade != want_recent) {
        if (!animate) panel_.recent_fade = want_recent;
        else {
            panel_.recent_fade += (want_recent - panel_.recent_fade) * (1.0f - std::exp(-dt * 14.0f));
            if (std::abs(panel_.recent_fade - want_recent) < 0.003f) panel_.recent_fade = want_recent;
        }
        moved = true;
    }
    if (panel_.section_fade < 1.0f) {
        panel_.section_fade = animate ? std::min(1.0f, panel_.section_fade + dt / 0.16f) : 1.0f;
        moved = true;
    }
    if (drawer_page_.page == Page::music && music_.active) moved = true;
    if (drawer_page_.page == Page::screenshots) panelShots();
    if (panelSection() == Section::game) {
        const float target = panel_.recent >= 0 ? static_cast<float>(panel_.recent) : panel_.recent_at < 0.5f ? 0.0f : std::round(panel_.recent_at);
        const float before = panel_.recent_at;
        panel_.recent_at += (target - before) * (1 - std::exp(-dt * 14));
        if (std::abs(panel_.recent_at - target) < 0.002f) panel_.recent_at = target;
        if (panel_.recent_at != before) moved = true;
    }
    return moved;
}

void Launcher::panelContext(ViewContext& context) {
    if (!panelCombined() || (!friends_open_ && context.friends_progress < 0.003f)) return;
    ViewContext::SidePanel view;
    view.items = panelItems();
    view.current = panelIndex(view.items);
    view.rail_focus = panel_.rail >= 0;
    view.rail_left = true;
    view.section_fade = panel_.section_fade;
    if (panelSection() == Section::widgets && !plugin_drawer_active_ && !dashboardEditing()) {
        view.shortcuts = panelShortcuts();
        view.shortcut_focus = panel_.rail < 0 ? panel_.shortcut : -1;
    }
    if (panel_.rail >= 0 || panel_.recent >= 0 || view.shortcut_focus >= 0) context.panel_away = true;
    const bool active_game = friends_open_ && panelSection() == Section::game;
    if (!panel_.games.empty() && (active_game || panel_.recent_fade > 0.004f)) {
        for (const auto& game : panel_.games) {
            const auto key = gameKey(game);
            const auto session = game_sessions_.find(key);
            ViewContext::RecentApp app;
            app.name = game.name;
            app.current = overlay_target_ && overlay_target_->key == key;
            app.frozen = session != game_sessions_.end() && session->second.frozen();
            app.status = app.frozen ? tr(L"Wstrzymana") : app.current ? tr(L"Teraz grasz") : tr(L"Działa w tle");
            const auto* art = art_.find(key);
            if (const auto frame = panel_.frames.find(key); frame != panel_.frames.end()) app.frame = frame->second;
            else if (art) app.frame = art->hero ? art->hero : art->landscape;
            if (art) app.cover = art->cover ? art->cover : art->poster;
            context.recent_apps.push_back(std::move(app));
        }
        context.recent_app = panel_.recent_at;
        context.recent_fade = panel_.recent_fade;
        context.recent_app_action = active_game && panel_.recent >= 0 ? panel_.recent_action : -1;
        const auto front = static_cast<size_t>(std::lround(std::max(0.0f, panel_.recent_at)));
        context.recent_app_asked = active_game && !panel_.asked.empty() && front < panel_.games.size() && gameKey(panel_.games[front]) == panel_.asked;
    }
    context.side_panel = std::move(view);
}
