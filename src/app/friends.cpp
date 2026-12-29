// Right drawer: a small dashboard (clock, Steam friends / Discord / CPU / GPU tiles) with
// the list of friends inside it (Steam's here, other networks' in friend_networks.cpp). Friends, avatars, temperatures and the Discord state
// load off-thread; the tiles repaint only when a value (or the displayed minute) changes.
#include "launcher.hpp"
#include "../artwork/cover_cache.hpp"
#include "../friends/friend_networks.hpp"
#include "../library/visibility.hpp"
#include "../platform/hud_look.hpp"
#include "../ui/friends_layout.hpp"

#include "../net/http.hpp"

#include <algorithm>
#include <future>

namespace dashboard = friends_layout::dashboard;

void Launcher::onFriends(std::unique_ptr<FriendsMessage> message) {
    // Only for the open drawer's latest request.
    if (!friendsWanted() || message->generation != friends_generation_) return;
    const bool silent = message->result.no_presence;
    friend_sources_[FriendNetwork::steam] = std::move(message->result);
    friend_pending_.erase(FriendNetwork::steam);
    composeFriends();
    // Steam may still be answering (a fresh session): ask again soon, the third time after a reconnect.
    if (silent && friends_retries_ < 3) {
        static constexpr int seconds[] = {6, 20, 20};
        friends_retry_at_ = std::chrono::steady_clock::now() + std::chrono::seconds(seconds[friends_retries_]);
    } else friends_retry_at_ = {};
}

void Launcher::onAvatar(std::unique_ptr<AvatarMessage> message) {
    if (!friendsWanted() || message->generation != friends_generation_) return;
    if (game_overlay_) game_overlay_->renderer().setFriendAvatar(message->id, message->bytes);
    renderer_.setFriendAvatar(message->id, std::move(message->bytes));
    invalidateGameOverlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::loadFriends(bool retry) {
    if (!retry) {
        friends_retries_ = 0;
        friends_scroll_ = 0;
        friends_cursor_ = 0;
        friend_filter_.reset();
        friends_tabs_focus_ = friends_back_ = false;
        friend_networks_ = friendNetworks();
        std::erase_if(friend_sources_, [&](const auto& source) { return std::find(friend_networks_.begin(), friend_networks_.end(), source.first) == friend_networks_.end(); });
        friend_pending_.clear();
    }
    friends_retry_at_ = {};
    friend_sources_.erase(FriendNetwork::steam);
    friend_pending_.insert(FriendNetwork::steam);
    renderer_.clearFriendAvatars();
    if (game_overlay_) game_overlay_->renderer().clearFriendAvatars();
    const auto generation = ++friends_generation_;
    friends_token_->store(generation);
    loadNetworkFriends(generation);
    composeFriends();
    const auto alive = alive_;
    const auto token = friends_token_;
    const auto hwnd = hwnd_;
    if (aurelia_active_) {
        aureliaRequest({aurelia::Command::friends}, [generation](Launcher& app, aurelia::Reply reply) {
            auto message = std::make_unique<FriendsMessage>(); message->generation = generation;
            message->result = reply.ok ? aurelia::friends(reply.data) : FriendsResult{{}, reply.error};
            auto people = message->result.friends;
            // Everyone offline with names known: a session that announces no presence of its own gets none from
            // Steam (Aurelia's chat presence "offline"); the public profiles say who is online.
            const bool silent = message->result.error.empty() && std::none_of(people.begin(), people.end(),
                [](const FriendInfo& person) { return person.status > 0 || !person.game.empty(); });
            app.onFriends(std::move(message));
            // Aurelia's roster carries no avatars: the Steam client's cache or the public profiles have them.
            if (generation != app.friends_generation_ || people.empty()) return;
            if (silent) app.loadFriendPresence(std::move(people), generation);
            else app.loadFriendAvatars(std::move(people), generation);
        });
        return;
    }
    work_.start([alive, token, generation, hwnd] {
        const auto root = findSteamRoot();
        const auto steam_id = activeSteamId(root);
        auto result = fetchSteamFriends(steam_id);
        // No account because there is no Steam here at all: say that, not "no active account".
        if (!steam_id && steamExecutable(root).empty()) result.error = tr(L"Steam nie jest zainstalowany");
        if (!alive->load() || token->load() != generation) return;
        auto people = result.friends;
        auto message = std::make_unique<FriendsMessage>();
        message->generation = generation;
        message->result = std::move(result);
        if (!PostMessageW(hwnd, friends_message, 0, reinterpret_cast<LPARAM>(message.get()))) return;
        message.release();
        const auto cache = coverCacheDirectory().parent_path() / L"avatars";
        for (const auto& person : people) {
            if (!alive->load() || token->load() != generation) break;
            auto bytes = fetchFriendAvatar(person, cache, root);
            if (bytes.empty() || !alive->load() || token->load() != generation) continue;
            auto avatar = std::make_unique<AvatarMessage>();
            avatar->id = person.id;
            avatar->generation = generation;
            avatar->bytes = std::move(bytes);
            if (!PostMessageW(hwnd, avatar_message, 0, reinterpret_cast<LPARAM>(avatar.get()))) break;
            avatar.release();
        }
    });
}

void Launcher::loadFriendAvatars(std::vector<FriendInfo> people, uint32_t generation) {
    work_.start([alive = alive_, token = friends_token_, hwnd = hwnd_, generation, people = std::move(people), fetch = fetch_friend_avatar_] {
        const auto cache = coverCacheDirectory().parent_path() / L"avatars";
        const auto root = findSteamRoot();
        for (const auto& person : people) {
            if (!alive->load() || token->load() != generation) break;
            auto bytes = fetch ? fetch(person) : fetchFriendAvatar(person, cache, root);
            if (bytes.empty() || !alive->load() || token->load() != generation) continue;
            auto avatar = std::make_unique<AvatarMessage>();
            avatar->id = person.id; avatar->generation = generation; avatar->bytes = std::move(bytes);
            if (!PostMessageW(hwnd, avatar_message, 0, reinterpret_cast<LPARAM>(avatar.get()))) break;
            avatar.release();
        }
    });
}

void Launcher::loadFriendPresence(std::vector<FriendInfo> people, uint32_t generation) {
    work_.start([alive = alive_, token = friends_token_, hwnd = hwnd_, generation, people = std::move(people), fetch = fetch_friend_profile_,
                 cache = friend_presence_cache_]() mutable {
        const auto current = [&] { return alive->load() && token->load() == generation; };
        const auto page = [&fetch](uint64_t id) -> std::string {
            if (fetch) return fetch(id);
            const auto reply = httpGet(L"https://steamcommunity.com/profiles/" + std::to_wstring(id) + L"/?xml=1", L"Accept: text/xml\r\n", 256 * 1024);
            return reply.status == 200 ? std::string(reinterpret_cast<const char*>(reply.body.data()), reply.body.size()) : std::string{};
        };
        // Read in the last two minutes: no request (a private profile too, it stays offline until then).
        std::vector<std::optional<ProfilePresence>> known(people.size());
        std::vector<size_t> asked;
        {
            const std::lock_guard guard(cache->lock);
            const auto now = std::chrono::steady_clock::now();
            for (size_t i = 0; i < people.size(); ++i) {
                const auto found = cache->entries.find(people[i].id);
                if (found != cache->entries.end() && now - found->second.first < std::chrono::minutes(2)) known[i] = found->second.second;
                else asked.push_back(i);
            }
        }
        // A few profiles at a time: a roster of a hundred in seconds, without a burst of a hundred requests.
        constexpr size_t batch = 6;
        for (size_t first = 0; first < asked.size() && current(); first += batch) {
            std::vector<std::future<std::string>> pages;
            for (size_t i = first; i < std::min(asked.size(), first + batch); ++i) pages.push_back(std::async(std::launch::async, page, people[asked[i]].id));
            for (size_t i = 0; i < pages.size(); ++i) {
                const auto index = asked[first + i];
                known[index] = profilePresence(pages[i].get());
                const std::lock_guard guard(cache->lock);
                cache->entries[people[index].id] = {std::chrono::steady_clock::now(), *known[index]};
            }
        }
        bool found = false;
        for (size_t i = 0; i < people.size(); ++i) {
            if (!known[i]) continue;
            const auto& presence = *known[i];
            auto& person = people[i];
            if (presence.known) { person.status = presence.status; person.game = presence.game; person.app_id = presence.app_id; person.server = presence.server; found |= presence.status > 0; }
            if (person.avatar_url.empty()) person.avatar_url = presence.avatar_url; // The avatars need no second request.
        }
        if (!current()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, people = std::move(people), found](Launcher& app) mutable {
            if (found) app.friendPresenceFound(generation, people);
            if (generation == app.friends_generation_ && app.friendsWanted()) app.loadFriendAvatars(std::move(people), generation);
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

// The public profiles' presence over the shown roster: the same friend keeps the focus as the order changes.
void Launcher::friendPresenceFound(uint32_t generation, std::vector<FriendInfo> people) {
    if (!friendsWanted() || generation != friends_generation_) return;
    for (auto& person : friend_sources_[FriendNetwork::steam].friends) {
        const auto found = std::find_if(people.begin(), people.end(), [&](const FriendInfo& other) { return other.id == person.id; });
        if (found == people.end()) continue;
        person.status = found->status; person.game = found->game;
        if (found->app_id) person.app_id = found->app_id;
        person.server = found->server;
        if (person.avatar_url.empty()) person.avatar_url = found->avatar_url;
    }
    composeFriends();
}

// Temperatures and the Discord state, every ~2 s while the drawer is open. The worker
// owns the PDH query/gdi32 handles; closing the drawer bumps the generation and wakes it.
void Launcher::startDashboardPoll() {
    refreshPluginWidgets();
    const auto queue = dashboard_jobs_;
    uint32_t generation = 0;
    {
        std::lock_guard lock(queue->mutex);
        generation = queue->generation.fetch_add(1) + 1;
    }
    queue->wake.notify_all();
    const auto alive = alive_;
    const auto hwnd = hwnd_;
    afterburner_cpu_->store(settings_.cpu_temp_source == 0);
    queue->drawer = friends_open_;
    queue->loads = overlay_snapshot_.target && hud::look(settings_).loads;
    work_.start([queue, generation, alive, hwnd, power = power_read_, radio = radio_read_, epoch = energy_epoch_, read = read_sensors_, running = discord_.running, program = settings_.discord_program, afterburner = afterburner_cpu_] {
        const auto current = [&] { return alive->load() && queue->generation.load() == generation; };
        std::unique_ptr<sensors::Reader> reader;
        for (int turn = 0; current(); ++turn) {
            auto message = std::make_unique<DashboardMessage>();
            message->generation = generation;
            message->energy_epoch = epoch->load();
            const bool drawer = queue->drawer;
            if (power && drawer) message->power = power();
            if (radio && drawer && turn % 3 == 0) message->radio = radio(); // Slower to ask, and rarely changes.
            if (read) message->sensors = read();
            else {
                if (!reader) reader = std::make_unique<sensors::Reader>();
                message->sensors = reader->read(queue->loads);
                // Windows has no CPU temperature without a driver; MSI Afterburner, when it runs, has one.
                if (afterburner->load()) {
                    sensors::Reading other;
                    if (sensors::readAfterburner(other) && other.cpu) message->sensors.cpu = other.cpu;
                }
            }
            message->discord_running = running && running(program);
#ifndef LAUNCHME_UI_TEST
            message->media = media_session::poll(); // Never the real session in UI tests.
#endif
            if (!current()) return;
            if (PostMessageW(hwnd, dashboard_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
            std::unique_lock lock(queue->mutex);
            // A load is measured between two looks: the second one comes soon.
            queue->wake.wait_for(lock, std::chrono::milliseconds(!turn && queue->loads ? 700 : 2000), [&] { return !current(); });
        }
    });
}

void Launcher::stopDashboardPoll() {
    {
        std::lock_guard lock(dashboard_jobs_->mutex);
        dashboard_jobs_->generation.fetch_add(1);
    }
    dashboard_jobs_->wake.notify_all();
}

void Launcher::onDashboard(std::unique_ptr<DashboardMessage> message) {
    if ((!friends_open_ && !hud_polling_) || message->generation != dashboard_jobs_->generation.load()) return;
    if (message->power || message->radio) energyRead(std::move(message->power), std::move(message->radio), message->energy_epoch);
    if (message->sensors == sensors_ && message->discord_running == discord_running_ && message->media == media_) return;
    sensors_ = message->sensors;
    discord_running_ = message->discord_running;
    media_ = std::move(message->media);
    invalidateGameOverlay();
    if (!friends_list_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeFriends() {
    closeFriendChat();
    closeDrawerPage();
    panelDevices(side_panel::Section::widgets); // Their list is not read any more.
    panel_.from_bar = false;
    panel_.rail = panel_.recent = panel_.shortcut = -1; panel_.press = 0; panel_.asked.clear();
    dashboardEdit(false);
    dropPluginCommand();
    friends_open_ = false;
    if (desktop_mode_ && !gameOverlayOpen()) friends_progress_ = 0;
    friends_docked_ = false;
    friends_retry_at_ = {};
    friends_token_->store(++friends_generation_);
    friend_pending_.clear();
    if (friend_filter_) { friend_filter_.reset(); composeFriends(); } // The sidebar and the tile count everyone.
    dashboard_jobs_->drawer = false;
    if (!hud_polling_) stopDashboardPoll(); // Pinned temperatures keep their reader.
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::friendsBack() {
    if (friends_open_ && drawer_page_.page == drawer_page::Page::achievements && panel_.rail < 0 && panel_.recent < 0) { panelAchievementsBack(); return; }
    if (!friends_open_ || panelBack()) return;
    if (dashboardEditing()) {
        if (dashboard_press_source_) dashboardCancelPress();
        else dashboardEdit(false);
        return;
    }
    if (plugin_drawer_active_) {
        if (pluginPageBack()) return; // The page's own level above.
        plugin_drawer_active_ = false; renderer_.resetPluginThumbnails(0);
        drawer_glide_.valid = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (drawer_page_ && panel_.from_bar) { closeFriends(); audio_.navigate(); return; } // The Guide bar it was opened from.
    if (drawer_page_) { closeDrawerPage(); audio_.navigate(); return; } // The widgets again.
    if (!friends_list_) { closeFriends(); return; }
    if (friend_chat_.open) { closeFriendChat(); audio_.navigate(); return; } // The conversation: the list again.
    if (friendsDocked()) { closeFriends(); audio_.navigate(); return; } // The Znajomi page: the library again.
    friends_list_ = false;
    friends_back_ = friends_tabs_focus_ = false;
    clock_check_at_ = 0; // The clock may have changed while the list covered it.
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::scrollFriends(int amount) {
    if (plugin_drawer_active_) { pluginPageMove(amount); return; }
    if (friendChatOpen()) { friendChatScroll(amount * 70.0f); return; }
    if (drawerPageOpen()) {
        const drawer_page::Layout layout{drawer_page_, 0, drawerViewport().height};
        drawer_page_.scroll = std::clamp(drawer_page_.scroll + static_cast<float>(amount) * 70.0f, 0.0f, layout.maxScroll());
        drawer_glide_.valid = false;
        invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (!friends_list_) {
        dashboard_scroll_ = std::clamp(dashboard_scroll_ + amount * 70.0f, 0.0f, dashboardLayout().maxScroll(dashboardHeight()));
        drawer_glide_.valid = false;
        invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    const int total = static_cast<int>(friends_layout::bottom(friends_.friends, friendTabs()));
    const int limit = std::max(0, total - static_cast<int>(friendsFrame().height) + 12);
    friends_scroll_ = std::clamp(friends_scroll_ + amount * 70, 0, limit);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::friendsMove(int amount) {
    if (!friends_open_ || panelMove(0, amount)) return;
    if (plugin_drawer_active_) { pluginPageMove(amount); return; }
    if (!friends_list_) { dashboardMove(0, amount); return; }
    if (friend_chat_.open) { friendChatKey(amount < 0 ? VK_UP : VK_DOWN, false); return; }
    // The tab strip is a stop between Back and the first row, even on an empty network.
    if (friends_back_ || friends_tabs_focus_ || (amount < 0 && (friends_.friends.empty() || !friends_cursor_))) {
        if (amount < 0) {
            if (friends_back_) { navigationBoundary(); return; }
            if (panelCombined() && (!friendTabs() || friends_tabs_focus_)) { navigationBoundary(); return; }
            friends_back_ = !friendTabs() || friends_tabs_focus_;
            friends_tabs_focus_ = !friends_back_;
        } else if (friends_back_ && friendTabs()) {
            friends_back_ = false;
            friends_tabs_focus_ = true;
        } else {
            if (friends_.friends.empty()) { navigationBoundary(); return; }
            friends_back_ = friends_tabs_focus_ = false;
        }
        friends_scroll_ = 0;
        audio_.navigate(); panelRepaint();
        return;
    }
    if (friends_.friends.empty()) { navigationBoundary(); return; }
    const auto before = friends_cursor_;
    friends_cursor_ = static_cast<size_t>(std::clamp(static_cast<int>(friends_cursor_) + amount,
                                    0, static_cast<int>(friends_.friends.size()) - 1));
    if (before == friends_cursor_) { navigationBoundary(); return; }
    friendsEnsureVisible();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::friendsAccept() {
    if (!friends_open_ || panelAccept()) return;
    if (plugin_drawer_active_) { pluginPageAccept(); return; }
    if (friendChatOpen()) {
        // A: Back when it has the focus; on the field the keyboard (Tryb TV), else it sends.
        if (friend_chat_.back_focus) { closeFriendChat(); audio_.navigate(); }
        else if (!desktop_mode_ && pad_input_ && !gameOverlayOpen() && !keyboard_.open) openKeyboard();
        else friendChatSend();
        return;
    }
    if (drawerPageOpen()) { drawerPageAccept(); return; }
    if (friends_list_ && friends_tabs_focus_) friendsMove(1);
    else if (friends_list_ && panelCombined() && friends_.friends.empty()) navigationBoundary(); // No Back there.
    else if (friends_list_ && (friends_back_ || friends_.friends.empty())) friendsBack(); // Enter/A on Back: the tiles again.
    else if (friends_list_) friendsChat();
    else dashboardActivate(dashboard_tile_);
}

void Launcher::friendsChat() {
    if (!friends_open_ || !friends_list_ || friends_cursor_ >= friends_.friends.size()) return;
    friends_back_ = friends_tabs_focus_ = false; // A click on a row moves the focus there.
    openFriend(friends_.friends[friends_cursor_]);
}

// A press on a friend: the conversation, or the friend's page on their network.
void Launcher::openFriend(const FriendInfo& person) {
    const auto id = person.id;
    if (!id || !profileMay(person.network == FriendNetwork::steam ? profiles::Action::chat : profiles::Action::browse_web)) return;
    if (person.network != FriendNetwork::steam) { // Their chats are their own applications': the friend's page on the network's site.
        const auto address = friend_networks::page(person);
        if (address.empty() || execute_(hwnd_, GameAction{address}) <= 32)
            showNotification(NotificationKind::error, friend_networks::name(person.network), tr(L"Nie można otworzyć profilu znajomego."));
        return;
    }
    // With Aurelia the conversation opens here, in the drawer; the Steam client is never started.
    if (aurelia_active_) {
        openFriendChat(id, person.name, friend_networks::statusText(person));
        return;
    }
    if (execute_(hwnd_, GameAction{L"steam://friends/message/" + std::to_wstring(id)}) <= 32)
        showNotification(NotificationKind::error, tr(L"Nie można otworzyć czatu"), tr(L"Uruchom klienta Steam"));
}

void Launcher::dashboardMove(int horizontal, int vertical) {
    if (horizontal && panelMove(horizontal, 0)) return;
    if (friends_open_ && plugin_drawer_active_) {
        if (vertical) pluginPageMove(vertical);
        else if (horizontal < 0) { plugin_page_.focus = -1; InvalidateRect(hwnd_, nullptr, FALSE); }
        else if (plugin_page_.focus < 0) pluginPageMove(1);
        return;
    }
    if (friends_open_ && friends_list_ && horizontal && friendTabs() && !friend_chat_.open) { friendsSelectTab(friendTab() + horizontal); return; }
    if (!friends_open_ || friends_list_) return;
    if (drawer_page_) { drawerPageMove(horizontal, vertical); return; }
    dashboardPollHold(GetTickCount64());
    if (dashboard_tile_ == static_cast<int>(dashboard::Tile::game) && horizontal && !dashboardEditing()) { // Along its buttons first.
        const int count = static_cast<int>(dashboardGameTools().size()), next = std::min(dashboard_tool_, count - 1) + horizontal;
        if (next >= -1 && next < count) {
            dashboard_tool_ = next; drawer_page_asked_ = drawer_page::Id::note;
            audio_.navigate(); invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
    dashboard_tool_ = -1;
    if (!drawer_page_) drawer_page_asked_ = drawer_page::Id::note;
    const auto layout = dashboardLayout();
    int next = layout.move(dashboard_tile_, horizontal, vertical);
    if (next == dashboard::power && dashboardEditing()) next = dashboard::reorganize; // Organizing: its check alone up there.
    if (dashboard_press_source_) {
        if (!dashboard_grabbed_) return;
        const auto* current = layout.find(dashboard_tile_);
        if (vertical > 0 && current && !current->hidden && next == dashboard_tile_) {
            if (dashboardSetHidden(dashboard_tile_, true)) return;
        }
        if (vertical < 0 && current && current->hidden && (next < 0 || next == dashboard_tile_)) {
            if (dashboardSetHidden(dashboard_tile_, false)) return;
        }
        if (next < 0 || next == dashboard_tile_) { navigationBoundary(); return; }
        dashboardReorder(next);
    } else {
        if (next == dashboard_tile_) { navigationBoundary(); return; }
        dashboard_tile_ = next;
    }
    dashboardEnsureVisible();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::dashboardActivate(int tile) {
    if (!dashboardShown() || tile < dashboard::lowest || tile >= dashboardTileCount()) return;
    dashboard_tile_ = tile;
    const int tool = std::exchange(dashboard_tool_, -1);
    if (tile == dashboard::power) { // Zasilanie: the power menu over the screen (it closes the drawer).
        if (dashboard_editing_) dashboardEdit(false);
        // Opened again, the drawer starts on its first tile.
        const auto layout = dashboardLayout();
        dashboard_tile_ = layout.items.empty() ? 0 : layout.items.front().source;
        openPowerMenu();
        return;
    }
    if (tile == dashboard::reorganize) { dashboardEdit(!dashboard_editing_); return; }
    if (tile == dashboard::settings || tile == dashboard::notifications || tile == dashboard::quick_customize) {
        if (dashboard_editing_) dashboardEdit(false);
        closeFriends();
        if (tile == dashboard::settings) openSettings();
        else if (tile == dashboard::notifications) openNotificationCenter();
        else themeStudio(true);
        return;
    }
    if (tile == dashboard::quick_installed || tile == dashboard::quick_hidden) {
        // The same switches as Ustawienia → Biblioteka → Co pokazywać (Pokaż niezainstalowane, Pokaż ukryte/prywatne).
        settings_ui::Row row{tile == dashboard::quick_installed ? settings_ui::Id::uninstalled : settings_ui::Id::show_private, settings_ui::Control::toggle};
        settingsToggle(row);
        drawer_glide_.valid = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (dashboard_editing_) {
        const auto layout = dashboardLayout();
        auto& saved = settings_.widget_layout;
        const auto* item = layout.find(tile);
        if (!item) return;
        if (item->hidden) { dashboardToggleHidden(); return; } // A click on a hidden icon brings it back.
        const auto found = std::find_if(saved.begin(), saved.end(), [&](const auto& p) { return p.id == item->id; });
        if (found != saved.end()) found->size = widgets::next(found->size);
        settings_dirty_ = true;
        dashboardEnsureVisible(); drawer_glide_.valid = false;
        audio_.navigate(); invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (hud::measured(settings_) && tile == dashboardTileCount() - 1) { openHudMenu(); return; } // The widget's options: the master switch, each line, the look.
    if (tile >= dashboard::tile_count) { const auto action = plugin_widgets_[tile - dashboard::tile_count]; pluginAction(action); return; }
    switch (static_cast<dashboard::Tile>(tile)) {
    case dashboard::Tile::steam:
        friends_list_ = true;
        friends_tabs_focus_ = friendTabs();
        friends_back_ = false;
        friends_cursor_ = 0;
        friends_scroll_ = 0;
        audio_.drawer();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case dashboard::Tile::discord:
        if (!discordInside()) openDiscord();
        else if (panelCombined()) { panelShow(side_panel::Section::discord); audio_.context(); }
        else openDrawerPage(drawer_page::Page::discord);
        break;
    case dashboard::Tile::browser: openWebBrowser(); break;
    case dashboard::Tile::cpu: openHudMenu(); break;
    case dashboard::Tile::gpu: openHudMenu(); break;
    case dashboard::Tile::media:
        if (music_.active || media_.active) mediaCommand(media_session::Command::play_pause);
        else openDrawerPage(drawer_page::Page::music);
        break;
    case dashboard::Tile::downloads: {
        const auto target = overlay_target_; // Over a game: the launcher's page, and the game again after it.
        if (gameOverlayOpen()) overlayDashboard(); else closeFriends();
        openDownloads();
        if (target) overlay_return_ = target;
        break;
    }
    case dashboard::Tile::controllers: overlayDevicesPage(devices::Panel::controllers); break; // The same page on the home and over a game; its last row has the rest.
    case dashboard::Tile::audio: overlayDevicesPage(devices::Panel::audio); break;
    case dashboard::Tile::battery: openDrawerPage(drawer_page::Page::power); break; // Over a game too: that is where it matters.
    case dashboard::Tile::network: openDrawerPage(drawer_page::Page::network); break;
    case dashboard::Tile::capture: if (overlay_target_) overlayShot(); break;
    case dashboard::Tile::clip: saveClip(); break;
    case dashboard::Tile::game:
        if (const auto tools = dashboardGameTools(); tool >= 0 && tool < static_cast<int>(tools.size())) {
            dashboard_tool_ = tool; // A clip keeps the panel open, on its button.
            dashboardGameTool(tools[static_cast<size_t>(tool)]);
        } else { openGamePage(); audio_.context(); }
        break;
    case dashboard::Tile::profile:
        if (gameOverlayOpen()) break; // Over a game the page would open behind it.
        openProfile(); // Closes the drawer and opens over the screen beneath it.
        break;
    }
}

// Focus a visible Discord window, otherwise start the client (Update.exe or discord://), or the one
// chosen in Ustawienia → Integracje i AI → Discord. Launch/focus only: no Discord API or RPC.
void Launcher::openDiscord() {
    const auto program = settings_.discord_program;
    if (discord_.focus && discord_.focus(program)) { closeFriends(); return; }
    std::optional<GameAction> action;
    if (program.empty()) action = discord_.locate ? discord_.locate() : std::nullopt;
    else if (std::error_code error; std::filesystem::is_regular_file(program, error))
        action = GameAction{program.wstring(), {}, program.parent_path(), ActionKind::open_client};
    if (!action) {
        showNotification(NotificationKind::error, tr(L"Nie znaleziono Discorda"), program.wstring());
        return;
    }
    AllowSetForegroundWindow(ASFW_ANY); // Discord's window may take the foreground from us.
    if (execute_(hwnd_, *action) <= 32) {
        showNotification(NotificationKind::error, tr(L"Nie można uruchomić Discorda"), L"");
        return;
    }
    audio_.launch();
    closeFriends();
}

bool Launcher::overFriends(float mouse_x) const {
    const auto view = renderer_.viewport();
    if (friendsDocked()) return mouse_x >= desktopDock().left * desktopScale(); // The page beside the sidebar.
    return panelCombined() || mouse_x / view.scale >= view.width - friends_layout::drawer_width - 10; // The panel answers for the whole screen.
}

bool Launcher::dashboardSecondary() {
    if (!dashboardShown()) return false;
    if (dashboardEditing()) { if (!dashboardToggleHidden()) navigationBoundary(); return true; }
    if (dashboard_tile_ == static_cast<int>(dashboard::Tile::media) &&
        ((music_.active && music_.playing_album.tracks.size() > 1) || (media_.active && media_.can_next))) {
        mediaCommand(media_session::Command::next);
        return true;
    }
    return false;
}

// Play/pause, next or previous in the system's media session, off the UI thread; the widget shows the
// expected state at once and the next reading (about two seconds) confirms it.
void Launcher::mediaCommand(media_session::Command command) {
    if (music_.active) {
        musicMediaCommand(command);
        audio_.context();
        invalidateGameOverlay();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
#ifndef LAUNCHME_UI_TEST
    work_.start([command] { media_session::send(command); });
#endif
    if (command == media_session::Command::play_pause) media_.playing = !media_.playing;
    audio_.context();
    invalidateGameOverlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
