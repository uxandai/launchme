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
constexpr uint64_t panel_hold_ms = 600; // A running game's card held this long asks whether to close it.
constexpr int fps_steps[] = {0, 30, 60};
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
    case Section::discord: return Page::discord;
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
    if (gameOverlayOpen()) items.push_back({Section::home, tr(L"Ekran główny"), 0});
    if (!panelGameKey().empty()) items.push_back({Section::game, tr(L"Gra"), 0xE768});
    items.push_back({Section::widgets, tr(L"Widżety"), 0xE7B3, static_cast<int>(notification_center_.unreadCount())});
    items.push_back({Section::controllers, tr(L"Kontrolery"), 0xE7FC});
    items.push_back({Section::music, tr(L"Muzyka"), 0xE8D6});
    if (powerWidgetOffered()) items.push_back({Section::power, tr(L"Bateria i moc"), 0xE945});
    if (profileAllows(profiles::Action::screenshots)) items.push_back({Section::screenshots, tr(L"Zrzuty ekranu"), 0xE91B});
    items.push_back({Section::audio, tr(L"Dźwięk"), 0xE767});
    if (networkWidgetOffered()) items.push_back({Section::network, tr(L"Sieć"), 0xE701});
    if (profileAllows(profiles::Action::friends)) items.push_back({Section::friends, tr(L"Znajomi"), 0xE716});
    if (discordInside()) items.push_back({Section::discord, L"Discord", 0xE8BD, web_.page.unread, "line:discord"});
    if (profileAllows(profiles::Action::settings)) items.push_back({Section::settings, tr(L"Ustawienia"), 0xE713});
    items.push_back({Section::leave, tr(L"Zasilanie"), 0xE7E8});
    return items;
}

Section Launcher::panelSection() const {
    if (plugin_drawer_active_) return Section::widgets;
    if (friends_list_) return Section::friends;
    switch (drawer_page_.page) {
    case Page::music: return Section::music;
    case Page::game: case Page::achievements: return Section::game;
    case Page::power: return Section::power;
    case Page::screenshots: return Section::screenshots;
    case Page::audio: return Section::audio;
    case Page::network: return Section::network;
    case Page::controllers: return Section::controllers;
    case Page::discord: return Section::discord;
    default: return Section::widgets;
    }
}

int Launcher::panelIndex(const std::vector<side_panel::Item>& items) const {
    if (panel_.rail >= 0 && panel_.rail < static_cast<int>(items.size())) return panel_.rail;
    const auto open = panelSection();
    for (size_t i = 0; i < items.size(); ++i) if (items[i].section == open) return static_cast<int>(i);
    return 0;
}

// Opened over a game: on the list of games when others wait beside it, else on the game's own icon, from where Up and Down
// go through the sections.
void Launcher::panelStart() {
    panelShow(Section::game);
    const bool list = panelSection() == Section::game && !panel_.games.empty();
    panel_.recent = list ? 0 : -1;
    panel_.rail = -1;
    if (!list) panel_.rail = panelIndex(panelItems());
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
        if (page == Page::game) panelGames();
        openDrawerPage(page, true);
        if (page == Page::screenshots) panelShots();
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
    if (next < 0 || next >= static_cast<int>(items.size()) || side_panel::isAction(items[static_cast<size_t>(next)].section)) { navigationBoundary(); return; }
    const bool rail = panel_.rail >= 0;
    panelShow(items[static_cast<size_t>(next)].section);
    panel_.rail = rail ? next : -1;
    audio_.navigate();
}

void Launcher::panelRail(int index, bool act) {
    const auto items = panelItems();
    if (index < 0 || index >= static_cast<int>(items.size())) { navigationBoundary(); return; }
    const auto section = items[static_cast<size_t>(index)].section;
    if (!side_panel::isAction(section)) {
        if (section != panelSection() || plugin_drawer_active_) panelShow(section);
        panel_.rail = act ? -1 : index;
        audio_.navigate();
        panelRepaint();
        return;
    }
    panel_.rail = index;
    if (!act) { audio_.navigate(); panelRepaint(); return; }
    if (section == Section::home) { overlayDashboard(); return; }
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
            const int next = std::clamp(panel_.recent + (vertical > 0 ? 1 : -1), 0, count - 1);
            if (next == panel_.recent) { navigationBoundary(); return true; }
            panel_.recent = next;
        } else if (horizontal > 0) { // The panel again.
            panel_.recent = -1;
            panel_.rail = panelIndex(items);
        } else { navigationBoundary(); return true; }
        panel_.asked.clear(); panel_.press = -std::abs(panel_.press);
        audio_.navigate(); panelRepaint();
        return true;
    }
    const auto cards = [&] {
        if (panelSection() != Section::game || panel_.games.empty()) return false;
        panel_.rail = -1; panel_.recent = std::clamp(static_cast<int>(std::lround(panel_.recent_at)), 0, static_cast<int>(panel_.games.size()) - 1); panel_.asked.clear();
        audio_.navigate(); panelRepaint();
        return true;
    };
    if (panel_.rail >= 0) {
        if (vertical) {
            const int count = static_cast<int>(items.size());
            if (count > 1) panelRail((panel_.rail + (vertical > 0 ? 1 : -1) + count) % count, false);
            else navigationBoundary();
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
        if (row->kind == Kind::player && row->chosen + horizontal >= 0 && row->chosen + horizontal < row->maximum) return false;
        if (row->kind == Kind::pad && row->chosen + horizontal >= 0 && row->chosen + horizontal < static_cast<int>(row->actions.size())) return false;
        if (row->kind == Kind::choice && ((horizontal > 0) || row->chosen > 0)) return false;
        if (((row->id >= Id::fan && row->id <= Id::gpu_back) || row->id == Id::lossless_frames || row->id == Id::lossless_type || row->id == Id::lossless_sync) && (horizontal > 0 || row->chosen > 0)) return false;
        if (row->kind == Kind::slider) return false;
        if (row->kind == Kind::tools && row->chosen + horizontal >= 0 && row->chosen + horizontal < static_cast<int>(row->actions.size())) return false;
        if (row->kind == Kind::pictures && row->chosen + horizontal >= 0 && row->chosen + horizontal < static_cast<int>(row->images.size())) return false;
    }
    if (horizontal == outwards) { panel_.rail = panelIndex(items); audio_.navigate(); panelRepaint(); }
    else if (outwards < 0 || !cards()) navigationBoundary();
    return true;
}

bool Launcher::panelAccept() {
    if (!panelCombined() || !friends_open_ || friendChatOpen()) return false;
    if (panel_.recent >= 0) { panelRecentRun(panel_.recent, !panel_.asked.empty()); return true; }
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
    if (panel_.recent >= 0) { if (!panel_.asked.empty()) panel_.asked.clear(); else panel_.recent = -1; panel_.press = -std::abs(panel_.press); audio_.navigate(); panelRepaint(); return true; }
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
            for (int i = 0; i < static_cast<int>(panel_.games.size()); ++i)
                if (layout.card(i, panel_.recent_at).contains(x, y)) {
                    if (gameOverlayOpen()) panelRecentRun(i, panel_.recent == i && !panel_.asked.empty()); // Its clicks come as the button goes up (panelCardDown took a held one).
                    else panelCardDown(x, y);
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
        for (int i = 0; i < static_cast<int>(panel_.games.size()); ++i) if (layout.card(i, panel_.recent_at).contains(x, y)) return true;
    }
    const auto shortcuts = panelSection() == Section::widgets ? panelShortcuts() : std::vector<places::Tile>{};
    for (int i = 0; i < static_cast<int>(shortcuts.size()); ++i) if (side_panel::shortcut(contents, i, static_cast<int>(shortcuts.size())).contains(x, y)) return true;
    return false;
}

// ---- The running games as cards --------------------------------------------------------------------------

void Launcher::panelGames() {
    panel_.games = switcherGames();
    if (panel_.games.size() < 2) panel_.games.clear(); // One game is the page's own: a card would only say it again, over the game itself.
    panel_.tool = 0;
    panel_.from_bar = false;
    const auto key = panelGameKey();
    panel_.manual = !key.empty() && gameManualAvailable(trackedGame(key));
    panelAchievements();
    std::stable_partition(panel_.games.begin(), panel_.games.end(), [&](const Game& game) { return gameKey(game) == key; });
    std::erase_if(panel_.frames, [&](const auto& frame) { return !game_sessions_.contains(frame.first); });
    panel_.recent_at = panel_.recent_speed = 0;
    next_game_memory_ = 0;
    measureGames(panel_.games);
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

bool Launcher::panelPress(int source, bool down, uint64_t now) {
    auto& p = panel_;
    if (!down) {
        if (std::abs(p.press) != source) return false;
        panelPollHold(now);
        const bool tap = p.press > 0;
        p.press = 0;
        if (source == 3 && GetCapture() == frameWindow()) ReleaseCapture();
        if (tap && p.recent >= 0) panelRecentRun(p.recent, false);
        return true;
    }
    if (!panelCombined() || !friends_open_ || dashboardEditing() || friendChatOpen() || p.recent < 0 || p.recent >= static_cast<int>(p.games.size())) return false;
    if (std::abs(p.press) == source) return true; // A key's repeats.
    if (!p.asked.empty()) { p.press = -source; panelRecentRun(p.recent, true); return true; }
    p.press = source; p.press_at = now;
    panelRepaint();
    return true;
}

void Launcher::panelPollHold(uint64_t now) {
    auto& p = panel_;
    if (p.press <= 0 || p.recent < 0 || p.recent >= static_cast<int>(p.games.size()) || now - p.press_at < panel_hold_ms) return;
    p.press = -p.press;
    p.asked = gameKey(p.games[static_cast<size_t>(p.recent)]);
    audio_.context(); panelRepaint();
}

void Launcher::panelCancelPress(int source) {
    if (std::abs(panel_.press) != source) return;
    panel_.press = 0;
    panelRepaint();
}

bool Launcher::panelCardDown(float x, float y) {
    if (!panelCombined() || !friends_open_ || panelSection() != Section::game || panel_.games.empty()) return false;
    const auto view = drawerViewport();
    const float left = side_panel::left(view.width, true);
    if (x >= left) return false;
    const side_panel::Recent layout{left, view.height, static_cast<int>(panel_.games.size())};
    for (int i = 0; i < static_cast<int>(panel_.games.size()); ++i) {
        if (!layout.card(i, panel_.recent_at).contains(x, y)) continue;
        if (panel_.recent != i) panel_.asked.clear();
        panel_.rail = panel_.shortcut = -1; panel_.recent = i; panel_.press = 0;
        SetCapture(frameWindow());
        panelPress(3, true, GetTickCount64());
        return true;
    }
    return false;
}

void Launcher::panelRecentRun(int index, bool close) {
    if (index < 0 || index >= static_cast<int>(panel_.games.size())) return;
    const auto game = panel_.games[static_cast<size_t>(index)];
    const auto key = gameKey(game);
    if (close) { // Asked before.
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
    const auto panel = section == Section::audio || (section == Section::game && gameOverlayOpen()) ? std::optional(devices::Panel::audio) : section == Section::controllers ? std::optional(devices::Panel::controllers) : std::nullopt;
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

// The pad a card of Kontrolery stands for (device_popup::State::rebuild names them so).
const devices::Controller* Launcher::panelPad(const std::wstring& id) const {
    if (!panel_.devices) return nullptr;
    const auto& known = panel_.devices->data.controllers.empty() ? connected_pads_ : panel_.devices->data.controllers;
    const auto found = std::find_if(known.begin(), known.end(), [&](const auto& pad) { return id == (pad.bluetooth_id.empty() ? pad.id : L"controller:" + pad.bluetooth_id); });
    return found == known.end() ? nullptr : &*found;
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
        auto& player = add(Id::player, Kind::player, {});
        player.maximum = music_.active ? 4 : media_.active ? 3 : 1; // Its buttons.
        player.compact = !music_.active && !media_.active && music_.session.current_album.tracks.empty();
        const bool empty = player.compact;
        player.chosen = old && old->id == Id::player && old->maximum == player.maximum ? std::clamp(old->chosen, 0, player.maximum - 1) : drawer_page::Layout::playerPlay(player.maximum);
        if (!empty && (music_.active || !media_.active)) { // Another player has its own.
            auto& volume = add(Id::music_volume, Kind::slider, tr(L"Głośność muzyki"));
            volume.maximum = 100; volume.unit = L"%";
            volume.value = static_cast<int>(std::lround(settings_.music_player_volume * 100.0f));
        }
        if (!gameOverlayOpen()) add(Id::soundtrack, Kind::action, tr(L"Odtwarzacz soundtracków")).icon = 0xE8D6;
        break;
    }
    case Page::game: case Page::achievements: panelGameRows(rows); return;
    case Page::discord: discordRows(rows); return;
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
    case Page::audio: {
        if (!panel_.devices) return;
        const auto& data = panel_.devices->data;
        if (data.revision && !data.audio[0].available) add(Id::note, Kind::note, {}, tr(L"Brak urządzenia wyjściowego"));
        else for (const auto& row : panel_.devices->rows) {
            if (row.kind == device_popup::Kind::volume) {
                auto& slider = add(Id::volume, Kind::slider, row.title);
                slider.value = static_cast<int>(std::lround(data.audio[0].volume * 100)); slider.maximum = 100; slider.unit = L"%"; slider.enabled = data.audio[0].available;
            } else if (row.kind == device_popup::Kind::mute) add(Id::mute, Kind::toggle, row.title).on = row.checked;
        }
        for (const bool input : {false, true}) { // Where it plays, then what hears the player; the one in use first.
            const int most = input ? 3 : device_popup::max_outputs;
            int shown = 0;
            for (const bool active : {true, false})
                for (const auto& endpoint : data.endpoints) {
                    if (endpoint.input != input || endpoint.active != active || shown >= most) continue;
                    if (!shown++) add(Id::note, Kind::note, {}, input ? tr(L"Mikrofon") : tr(L"Wyjścia")).compact = true;
                    auto& pick = add(Id::output, Kind::pick, endpoint.name);
                    pick.key = endpoint.id; pick.on = endpoint.active; pick.icon = input ? wchar_t{0xE720} : wchar_t{0xE767};
                }
        }
        add(Id::more, Kind::action, tr(L"Więcej ustawień dźwięku"));
        return;
    }
    case Page::controllers: {
        if (!panel_.devices) return;
        const auto& list = panel_.devices->rows;
        const auto count = std::count_if(list.begin(), list.end(), [](const auto& row) { return row.kind == device_popup::Kind::pad; });
        for (const auto& row : list) {
            if (row.kind != device_popup::Kind::pad) continue;
            auto& card = add(Id::controller, Kind::pad, row.title, row.subtitle);
            card.key = row.id; card.on = row.connected; card.compact = count > 2;
            card.picture = row.picture == devices::Picture::none ? devices::Picture::generic : row.picture;
            card.value = -1;
            if (const auto* pad = panelPad(row.id)) {
                card.player = pad->connected ? pad->player_index : 0; card.light = pad->led_color;
                if (pad->connected && pad->battery) { card.value = *pad->battery; card.level = pad->charging; }
                if (pad->connected) { card.actions.push_back(Id::pad_options); card.options.emplace_back(tr(L"Opcje")); }
            }
            if (!row.target.empty()) {
                card.danger = drawer_page_asked_ == Id::pad_link && panel_.asked_pad == row.id;
                card.actions.push_back(Id::pad_link);
                card.options.emplace_back(card.danger ? tr(L"Na pewno?") : row.connected ? tr(L"Rozłącz") : tr(L"Połącz"));
            }
            card.chosen = card.actions.empty() ? -1 : std::clamp(panel_.pad_action, 0, static_cast<int>(card.actions.size()) - 1);
        }
        if (!count) add(Id::controller, Kind::pad, tr(L"Brak kontrolerów"), tr(L"Podłącz pada kablem albo sparuj go przez Bluetooth.")).enabled = false;
        add(Id::pair, Kind::action, tr(L"Sparuj kontroler")).icon = 0xE710;
        add(Id::more, Kind::action, tr(L"Więcej ustawień"));
        return;
    }
    default: return;
    }
}

// Left and Right on a row of these pages.
bool Launcher::panelAdjust(const Row& row, int by) {
    if (row.id == Id::player) {
        const int next = std::clamp(row.chosen + by, 0, std::max(0, row.maximum - 1));
        if (next == row.chosen) { navigationBoundary(); return true; }
        drawer_page_.rows[static_cast<size_t>(drawer_page_.focus)].chosen = next;
        audio_.navigate(); panelRepaint();
        return true;
    }
    if (row.id == Id::music_volume) {
        musicSetVolume(static_cast<float>(std::clamp(row.value + by * 5, 0, 100)) / 100.0f);
        drawerPageRepaint();
        return true;
    }
    if (row.id == Id::volume && panel_.devices) { deviceVolume(*panel_.devices, static_cast<float>(row.value + by * 2) / 100); drawerPageRepaint(); return true; }
    if (row.kind == Kind::pad) {
        const int next = std::clamp(row.chosen + by, 0, std::max(0, static_cast<int>(row.actions.size()) - 1));
        if (next == row.chosen) { navigationBoundary(); return true; }
        panel_.pad_action = next; drawer_page_asked_ = Id::note; audio_.navigate(); drawerPageRepaint();
        return true;
    }
    if (row.id == Id::tools) {
        const int next = std::clamp(panel_.tool + by, 0, std::max(0, static_cast<int>(row.actions.size()) - 1));
        if (next == panel_.tool) { navigationBoundary(); return true; }
        panel_.tool = next; drawer_page_asked_ = Id::note; audio_.navigate(); drawerPageRepaint();
        return true;
    }
    if (row.id == Id::shots) {
        panel_.shot = std::stoi(row.key) + std::clamp(row.chosen + by, 0, std::max(0, static_cast<int>(row.images.size()) - 1));
        audio_.navigate(); drawerPageRepaint();
        return true;
    }
    if (row.id == Id::fps_limit) {
        panelLimit(row.chosen + by);
        return true;
    }
    if (row.id == Id::fps_own) {
        const int next = std::clamp(row.value + by, row.minimum, row.maximum);
        if (next == row.value) navigationBoundary(); else panelLimitSet(next);
        return true;
    }
    if (row.id == Id::fps) { panelHudLevel(row.chosen + by); return true; }
    if (coolingStep(row, by)) return true;
    if (translatorPanelStep(row, by)) return true;
    return losslessPanelStep(row, by);
}
void Launcher::panelHudLevel(int level) {
    if (level < 0 || level >= static_cast<int>(hud_level_names.size())) { navigationBoundary(); return; }
    setHudLevel(static_cast<AppSettings::HudLevel>(level));
    audio_.navigate(); drawerPageRepaint();
}
void Launcher::panelLimit(int step) {
    constexpr int own = static_cast<int>(std::size(fps_steps));
    if (!overlay_target_ || step < 0 || step > own) { navigationBoundary(); return; }
    const auto& key = overlay_target_->key;
    const int now = gameFpsLimit(key);
    if (step == own) panel_.own_limit = key; // Starts from the limit there is; without one just under the display's rate.
    else panel_.own_limit.clear();
    panelLimitSet(step < own ? fps_steps[step] : now > 0 ? now : overlay_display_.hz > 30 ? overlay_display_.hz - 1 : 60);
}
void Launcher::panelLimitSet(int fps) {
    if (!overlay_target_) return;
    if (gameFpsLimit(overlay_target_->key) != fps || !settings_.fps_game_limits.contains(overlay_target_->key)) {
        if (fps) limiterForOneGame();
        settings_.fps_game_limits[overlay_target_->key] = fps;
        settingsChanged(); updateLimiter();
        audio_.navigate();
    }
    drawerPageRepaint();
}

bool Launcher::panelPageAccept(const Row& row) {
    if (coolingStep(row, 0)) return true;
    if (row.id == Id::tools) { // One of its buttons, as a row of its own would do it.
        if (row.chosen < 0 || row.chosen >= static_cast<int>(row.actions.size())) return true;
        Row one; one.id = row.actions[static_cast<size_t>(row.chosen)];
        return panelPageAccept(one);
    }
    if (discordAccept(row)) return true;
    const auto key = panelGameKey();
    switch (row.id) {
    case Id::player:
        if (!music_.active && !media_.active) {
            if (!music_.session.current_album.tracks.empty()) {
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
    case Id::fullscreen_fix: case Id::fullscreen_restore:
        if (drawer_page_asked_ != row.id) { drawer_page_asked_ = row.id; audio_.context(); drawerPageRepaint(); return true; }
        drawer_page_asked_ = Id::note;
        if (row.id == Id::fullscreen_fix) fullscreenRepair(key); else fullscreenRestore(key);
        drawerPageRepaint();
        return true;
    case Id::scaling: if (losslessEngine()) losslessToggle(); else losslessScale(); return true;
    case Id::lossless_frames: case Id::lossless_type: case Id::lossless_more: case Id::lossless_mode: case Id::lossless_amount: case Id::lossless_flow:
    case Id::lossless_light: case Id::lossless_sync: case Id::lossless_latency: return losslessPanelStep(row, 0);
    case Id::translator_toggle: case Id::translator_now: case Id::translator_clear: case Id::translator_mode: case Id::translator_style:
        return translatorPanelActivate(row, key);
    case Id::counter: openHudMenu(); return true;
    case Id::achievements: openDrawerPage(Page::achievements); return true;
    case Id::achievement: navigationBoundary(); return true;
    case Id::manual: panelManual(); return true;
    case Id::fps_limit: panelLimit((row.chosen + 1) % static_cast<int>(row.options.size())); return true;
    case Id::fps: panelHudLevel((row.chosen + 1) % static_cast<int>(row.options.size())); return true;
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
    case Id::controller: {
        if (!panel_.devices || row.chosen < 0 || row.chosen >= static_cast<int>(row.actions.size())) { navigationBoundary(); return true; }
        if (row.actions[static_cast<size_t>(row.chosen)] == Id::pad_options) {
            const auto* found = panelPad(row.key);
            if (!found) return true;
            const auto pad = *found;
            const auto target = overlay_target_; // Over a game: in the launcher, and the game again after it.
            if (gameOverlayOpen()) overlayDashboard(); else closeFriends();
            if (devices::dualSenseFamily(pad.picture)) openDualSenseOptions(pad); // Its own: the light, tests, the adapter.
            else { // Any other: the page of all of them, with the tester.
                openSettings();
                SettingsHit hit;
                hit.category = static_cast<int>(settings_ui::Category::gaming);
                hit.path.push_back(settings_ui::Page::controllers);
                hit.id = settings_ui::Id::pad_monitor;
                settingsJumpTo(std::move(hit));
                settings_page_exits_ = true; // Back: where this was asked for.
            }
            if (target) overlay_return_ = target;
            return true;
        }
        if (row.on && !(drawer_page_asked_ == Id::pad_link && panel_.asked_pad == row.key)) { // It may be the one in the hands: asked first.
            drawer_page_asked_ = Id::pad_link; panel_.asked_pad = row.key;
            audio_.context(); drawerPageRepaint();
            return true;
        }
        drawer_page_asked_ = Id::note;
        const auto& pads = panel_.devices->rows;
        if (const auto found = std::find_if(pads.begin(), pads.end(), [&](const auto& one) { return one.kind == device_popup::Kind::pad && one.id == row.key; }); found != pads.end())
            deviceAct(*panel_.devices, device_popup::Row(*found));
        drawerPageRepaint();
        return true;
    }
    case Id::mute: case Id::output: {
        if (!panel_.devices) return true;
        if (row.id == Id::output) { // A microphone too: the compact menu has none.
            if (row.on) navigationBoundary();
            else deviceAct(*panel_.devices, {device_popup::Kind::output, row.key, row.title});
            drawerPageRepaint();
            return true;
        }
        const auto& list = panel_.devices->rows;
        const auto found = std::find_if(list.begin(), list.end(), [](const auto& one) { return one.kind == device_popup::Kind::mute; });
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
    if (panel_.press > 0) moved = true; // The held row fills up.
    if (panel_.section_fade < 1.0f) {
        panel_.section_fade = animate ? std::min(1.0f, panel_.section_fade + dt / 0.16f) : 1.0f;
        moved = true;
    }
    if (drawer_page_.page == Page::music && music_.active) moved = true;
    if (drawer_page_.page == Page::screenshots) panelShots();
    if (panelSection() == Section::game) {
        const float target = panel_.recent >= 0 ? static_cast<float>(panel_.recent) : std::max(0.0f, std::round(panel_.recent_at));
        const auto tuning = settings_.focus_spring ? spring::bounce : spring::glide;
        Spring at{panel_.recent_at, panel_.recent_speed};
        if (at.settled(target, 0.002f)) at.snap(target); else { at.step(target, dt, tuning.omega, tuning.zeta); moved = true; }
        panel_.recent_at = at.value; panel_.recent_speed = at.velocity;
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
    if (rail_glide_.valid) { const auto& box = rail_glide_.box; view.glide = side_panel::Rect{box.left.value, box.top.value, box.right.value, box.bottom.value}; }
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
            app.memory = gameMemoryText(key);
            if (app.memory.starts_with(L" · ")) app.memory.erase(0, 3);
            const auto* art = art_.find(key);
            if (const auto frame = panel_.frames.find(key); frame != panel_.frames.end()) app.frame = frame->second;
            else if (art) app.frame = art->hero ? art->hero : art->landscape;
            if (art) app.cover = art->cover ? art->cover : art->poster;
            context.recent_apps.push_back(std::move(app));
        }
        context.recent_app = panel_.recent_at;
        context.recent_fade = panel_.recent_fade;
        context.recent_app_focus = active_game && panel_.recent >= 0;
        if (panel_.press > 0) context.recent_app_hold = static_cast<float>(GetTickCount64() - panel_.press_at) / static_cast<float>(panel_hold_ms);
        const auto front = static_cast<size_t>(std::lround(std::max(0.0f, panel_.recent_at)));
        context.recent_app_asked = active_game && !panel_.asked.empty() && front < panel_.games.size() && gameKey(panel_.games[front]) == panel_.asked;
    }
    context.side_panel = std::move(view);
}
