#pragma once
// The friends list with more networks than Steam (src/app/friend_networks.cpp): tabs, order, errors,
// the friend's page and Battle.net's client. No network, no helper.
#include "../src/friends/friend_networks.hpp"

int LauncherUiTest::friendNetworksList(HWND window) {
    Launcher app; app.settings_.home_top = AppSettings::HomeTop::categories; app.settings_.quick_bar_fold = false; app.settings_.panel_combined = false;
    app.hwnd_ = window;
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    if (!app.renderer_.initialize(window)) return 14000;
    const auto wait = [&](const std::function<bool()>& ready) {
        for (int i = 0; i < 1000; ++i) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (ready()) return true;
            Sleep(5);
        }
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } // The focus frame lands.
        app.notifications_.clear();
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) { app.paint(); return true; }
        for (int i = 0; i < 20; ++i) { app.paint(); Sleep(20); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    static std::vector<GameAction> opened;
    opened.clear();
    app.execute_ = [](HWND, const GameAction& action) { opened.push_back(action); return static_cast<INT_PTR>(33); };
    app.fetch_friend_avatar_ = [](const FriendInfo&) { return std::vector<uint8_t>{}; };
    app.aurelia_active_ = false;
    app.settings_.enabled_pc_sources.insert({"xbox", "epic", "battlenet"});
    app.xbox_state_.account = "puid"; app.epic_state_.account = std::string(32, 'a');
    app.pc_clients_ = {{GameSource::battlenet, std::filesystem::path(L"/launchme-test/Battle.net.exe")}};
    const auto asked = std::make_shared<std::atomic_int>(0);
    const auto xbox_down = std::make_shared<std::atomic_bool>(false);
    app.fetch_network_friends_ = [asked, xbox_down](FriendNetwork network) {
        ++*asked;
        FriendsResult result;
        const auto add = [&](const wchar_t* name, const wchar_t* game, int status, const char* account) {
            result.friends.push_back({friend_networks::friendId(network, account), name, game, {}, status, network, account});
        };
        if (network == FriendNetwork::xbox) {
            if (*xbox_down) return FriendsResult{{}, L"Xbox nie odpowiada"};
            add(L"Luna#4821", L"Forza Horizon 6", 1, "Luna4821"); add(L"Marek", L"", 0, "Marek");
        } else { add(L"Jan", L"", -1, "cccccccccccccccccccccccccccccccc"); add(L"Ola", L"", -1, "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"); }
        return result;
    };
    // Steam's own answer, as the client gives it.
    const auto steam = [&](FriendsResult result) {
        auto message = std::make_unique<FriendsMessage>();
        message->generation = app.friends_generation_; message->result = std::move(result);
        app.onFriends(std::move(message));
    };
    app.toggleFriendsDrawer();
    app.friends_list_ = true; app.friends_progress_ = 1;
    if (!app.friendTabs() || app.friend_networks_.size() != 3) return 14001;
    if (!wait([&] { return !app.friend_pending_.contains(FriendNetwork::xbox) && !app.friend_pending_.contains(FriendNetwork::epic); })) return 14002; // Steam's answer is given below.
    steam({{{76561198000000001ULL, L"Ala", L"Hades II", L"", 1}, {76561198000000002ULL, L"Kuba", L"", L"", 1}}, {}});
    if (app.friends_.friends.size() != 6 || app.friends_.friends[0].name != L"Ala" || app.friends_.friends[1].name != L"Luna#4821" ||
        app.friends_.friends.back().status >= 0 || app.friends_loading_ || !app.friends_.error.empty()) return 14003;
    if (!capture(L"friends-networks-tv.png")) return 14004;
    // The same friend keeps the focus as the list is put together again.
    app.friends_cursor_ = 2;
    const auto focused = app.friends_.friends[2].id;
    app.friend_sources_[FriendNetwork::xbox].friends[1].status = 1;
    app.composeFriends();
    if (app.friends_.friends[app.friends_cursor_].id != focused) return 14005;
    // Tabs: right to Xbox alone, its friend's page; no further than the last, no further than the first.
    app.navigate(1); app.navigate(1);
    if (app.friendTab() != 2 || app.friends_.friends.size() != 2 || app.friends_cursor_ != 0) return 14006;
    app.friendsAccept();
    if (opened.size() != 1 || opened.back().target != L"https://www.xbox.com/play/user/Luna4821") return 14007;
    app.navigate(1); app.friendsAccept();
    if (opened.size() != 2 || !opened.back().target.starts_with(L"https://store.epicgames.com/u/")) return 14008;
    // No client-only network. From the first row go up to the tabs, then to Back.
    app.navigate(1); if (app.friendTab() != 3) return 14009;
    app.friendsMove(-1); if (!app.friends_tabs_focus_) return 14010;
    app.friendsMove(-1); if (!app.friends_back_) return 14011;
    app.friendsMove(1); if (!app.friends_tabs_focus_) return 14012;
    app.navigate(-1); if (app.friendTab() != 2 || !app.friends_tabs_focus_) return 14013;
    app.friendsAccept(); if (app.friends_tabs_focus_ || app.friends_back_) return 14014;
    // A click on the first tab brings everyone back; a network that fails says so in its own tab only.
    const auto tab = friends_layout::tab(app.friendsFrame().list_left, 0, 4);
    app.friendsListClick(app.friendsFrame().list_left, tab.left + 10, tab.top + 10, true);
    if (app.friendTab() != 0 || app.friends_.friends.size() != 6) return 14015;
    // Opened again within the minute: no second question. After it, asked; the error stays in its tab.
    const int before = *asked;
    app.closeFriends(); app.toggleFriendsDrawer(); app.friends_list_ = true;
    if (*asked != before || !app.friend_pending_.contains(FriendNetwork::steam)) return 14016;
    app.friend_sources_at_.clear(); *xbox_down = true;
    app.closeFriends(); app.toggleFriendsDrawer(); app.friends_list_ = true;
    if (!wait([&] { return !app.friend_pending_.contains(FriendNetwork::xbox) && !app.friend_pending_.contains(FriendNetwork::epic); })) return 14017;
    steam({{}, L"Steam nie jest zainstalowany"});
    if (app.friends_.friends.size() != 2 || !app.friends_.error.empty()) return 14018;
    app.navigate(1); if (app.friends_.error.empty()) return 14019;
    app.navigate(1); if (app.friends_.error != L"Xbox nie odpowiada") return 14020;
    // Closed on a tab: everyone is counted again (the sidebar, the tile).
    app.closeFriends();
    if (app.friend_filter_ || app.friends_.friends.size() != 2) return 14021;
    // The desktop window's page.
    app.desktop_mode_ = true; app.screen_ = ScreenMode::shelves; app.buildDesktopSidebar(); app.rebuildCards(true);
    *xbox_down = false; app.friend_sources_at_.clear();
    app.desktopOpenFriends(); app.friends_progress_ = 1;
    if (!wait([&] { return !app.friend_pending_.contains(FriendNetwork::xbox) && !app.friend_pending_.contains(FriendNetwork::epic); })) return 14022;
    steam({{{76561198000000001ULL, L"Ala", L"Hades II", L"", 1}, {76561198000000002ULL, L"Kuba", L"", L"", 1}}, {}});
    app.friend_sources_[FriendNetwork::steam].friends[0].app_id = 1145350; app.friend_sources_[FriendNetwork::steam].friends[0].lobby = 109775240912345678ULL;
    app.composeFriends(); app.friends_cursor_ = 0;
    if (!app.friendsDocked() || !app.friendToJoin() || !capture(L"friends-networks-desktop.png")) return 14023;
    if (const float top = friends_layout::rowTop(app.friends_.friends, app.friends_cursor_, app.friendTabs()) - app.friends_scroll_glide_.value + friends_layout::row_padding;
        !app.drawer_glide_.valid || std::abs(app.drawer_glide_.box.top.value - top) > 1) return 14025; // The frame follows the row in the window too.
    app.closeFriends();
    return friendsBarPopup(window);
}

// Znajomi on the bottom bar: the small panel, its order, Dołącz by the pad and the mouse, the whole list, its switch.
int LauncherUiTest::friendsBarPopup(HWND window) {
    Launcher app; app.settings_.home_top = AppSettings::HomeTop::categories; app.settings_.panel_combined = false; app.settings_.quick_bar_fold = false;
    app.hwnd_ = window;
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    if (!app.renderer_.initialize(window)) return 14100;
    static std::vector<GameAction> opened;
    opened.clear();
    app.execute_ = [](HWND, const GameAction& action) { opened.push_back(action); return static_cast<INT_PTR>(33); };
    app.fetch_friend_avatar_ = [](const FriendInfo&) { return std::vector<uint8_t>{}; };
    app.aurelia_active_ = false;
    FriendInfo ala{76561198000000001ULL, L"Ala", L"Hades II", L"", 1}, kuba{76561198000000002ULL, L"Kuba", L"", L"", 1}, ola{76561198000000003ULL, L"Ola", L"", L"", 0};
    FriendInfo luna{friend_networks::friendId(FriendNetwork::xbox, "Luna4821"), L"Luna#4821", L"Forza Horizon 6", L"", 1, FriendNetwork::xbox, "Luna4821"};
    ala.app_id = 1145350; ala.lobby = 109775240912345678ULL;
    app.friends_.friends = {ala, luna, kuba, ola};
    const auto index = [&](quick_menu::Action wanted) {
        for (int i = 0; i < quick_menu::count(quick_menu::store_slots, false, app.settings_.screenshots_bar, app.quickBarMask()); ++i)
            if (quick_menu::action(i, quick_menu::store_slots, false, app.settings_.screenshots_bar, app.quickBarMask()) == wanted) return i;
        return -1;
    };
    app.quick_open_ = true; app.quick_progress_ = 1; app.quick_selected_ = index(quick_menu::Action::friends);
    if (app.quick_selected_ < 0) return 14101;
    app.quickAccept();
    if (!app.device_popup_ || !app.device_popup_->friends || !app.quick_open_) return 14102;
    const auto& rows = app.device_popup_->rows;
    if (rows.size() != 4 || rows[0].title != L"Ala" || !rows[0].connected || rows[1].connected || rows[2].title != L"Kuba" || rows[3].kind != device_popup::Kind::more) return 14103;
    wchar_t folder[4096]{};
    if (GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) {
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
        for (int i = 0; i < 20; ++i) { app.paint(); Sleep(20); }
        if (!app.renderer_.captureForTest(std::filesystem::path(folder) / L"friends-bar-popup.png", [&] { app.paint(); })) return 14104;
    } else app.paint();
    // X on the chosen friend: into their game, everything shut. On one who cannot be joined: nothing.
    app.devicePopupKey(VK_DOWN, false);
    if (app.friendsJoinFocused() || !app.device_popup_) return 14105;
    app.devicePopupKey(VK_UP, false);
    if (!app.friendsJoinFocused() || opened.size() != 1 || opened[0].target != L"steam://joinlobby/1145350/109775240912345678/76561198000000001" ||
        app.device_popup_ || app.quick_open_) return 14106;
    // The mouse: Dołącz joins, elsewhere on the row is the conversation (without Aurelia, the client's).
    const auto open = [&] { app.quick_open_ = true; app.quick_progress_ = 1; app.quick_selected_ = index(quick_menu::Action::friends); app.quickAccept(); };
    open();
    const auto layout = app.devicePopupLayout();
    const auto chip = layout.chip(*app.device_popup_, 0), row = layout.row(*app.device_popup_, 0);
    app.devicePopupClick(chip.left + 5, (chip.top + chip.bottom) * 0.5f);
    if (opened.size() != 2 || opened[1].target != opened[0].target) return 14107;
    open();
    app.devicePopupClick(row.left + 90, (row.top + row.bottom) * 0.5f);
    if (opened.size() != 3 || opened[2].target != L"steam://friends/message/76561198000000001") return 14108;
    // Its last row: everyone, in the drawer.
    open();
    for (int i = 0; i < 3; ++i) app.devicePopupKey(VK_DOWN, false);
    app.devicePopupAccept();
    if (app.device_popup_ || !app.friends_open_ || !app.friends_list_) return 14109;
    app.closeFriends();
    // Nobody there: the panel says so and still leads to the list.
    app.friends_.friends = {ola}; open();
    if (app.device_popup_->rows.size() != 1) return 14110;
    app.quickBack(); app.closeQuick();
    // Switched off: no place on the bar.
    const int with = quick_menu::count(quick_menu::store_slots, false, true, app.quickBarMask());
    app.settings_.friends_bar = false;
    return index(quick_menu::Action::friends) == -1 && quick_menu::count(quick_menu::store_slots, false, true, app.quickBarMask()) == with - 1 ? 0 : 14111;
}
