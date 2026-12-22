#pragma once
// The friends list with more networks than Steam (src/app/friend_networks.cpp): tabs, order, errors,
// the friend's page and Battle.net's client. No network, no helper.
#include "../src/friends/friend_networks.hpp"

int LauncherUiTest::friendNetworksList(HWND window) {
    Launcher app;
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
    if (!app.friendTabs() || app.friend_networks_.size() != 4) return 14001;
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
    // Battle.net: nothing to list, its client one press away; Up reaches Back, Down the button again.
    app.navigate(1);
    if (!app.friendClientOffered() || !app.friends_.friends.empty() || app.friends_.error.empty()) return 14009;
    if (!capture(L"friends-battlenet-tv.png")) return 14010;
    app.friendsMove(-1); if (!app.friends_back_) return 14011;
    app.friendsMove(1); if (app.friends_back_) return 14012;
    app.navigate(1); if (app.friendTab() != 4) return 14013;
    const auto button = friends_layout::clientButton(app.friendsFrame().list_left);
    if (!app.friendsListHit(app.friendsFrame().list_left, button.left + 5, button.top + 5, true)) return 14014;
    // A click on the first tab brings everyone back; a network that fails says so in its own tab only.
    const auto tab = friends_layout::tab(app.friendsFrame().list_left, 0, 5);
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
    if (!app.friendsDocked() || !capture(L"friends-networks-desktop.png")) return 14023;
    if (const float top = friends_layout::rowTop(app.friends_.friends, app.friends_cursor_, app.friendTabs()) - app.friends_scroll_glide_.value + friends_layout::row_padding;
        !app.drawer_glide_.valid || std::abs(app.drawer_glide_.box.top.value - top) > 1) return 14025; // The frame follows the row in the window too.
    app.closeFriends();
    return 0;
}
