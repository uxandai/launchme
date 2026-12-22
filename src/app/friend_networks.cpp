// Friends of the other connected accounts in the drawer's list: Xbox through launchme-xbox, Epic
// through the Epic account's worker (its token stays there), Battle.net as a way into its own client
// (docs/FRIENDS.md). Each network answers on its own; the list is put together again every time.
#include "launcher.hpp"
#include "../friends/friend_networks.hpp"
#include "../library/openbnet.hpp"
#include "../store/xbox_account.hpp"
#include "../ui/friends_layout.hpp"

#include <algorithm>
#include <future>

namespace {
constexpr auto fresh_for = std::chrono::seconds(60);

FriendsResult askXbox(const std::filesystem::path& config, const xbox_account::Cancel& cancel) {
    const auto operations = xbox_account::nativeOperations();
    const auto helper = operations.prepare(config, false, cancel, {});
    if (helper.empty()) return friend_networks::xboxFriends({});
    const auto process = operations.invoke(helper, config, {L"friends"}, cancel, {});
    return friend_networks::xboxFriends(process.started ? xbox_account::answerLine(process.output) : std::string_view{});
}

FriendsResult askEpic(const std::string& account, launcher_queues::StoreGateway& gateway) {
    return friend_networks::epicFriends(account, [&](const std::wstring& url) -> std::optional<std::string> {
        std::future<std::optional<HttpResponse>> pending;
        { std::lock_guard lock(gateway.mutex); if (gateway.epic) pending = gateway.epic->request({url}); }
        if (!pending.valid() || pending.wait_for(std::chrono::seconds(25)) != std::future_status::ready) return {};
        try {
            const auto answer = pending.get();
            if (!answer || answer->status != 200 || answer->truncated) return {};
            return std::string(answer->body.begin(), answer->body.end());
        } catch (...) { return {}; } // The account service closed.
    });
}
}

std::vector<FriendNetwork> Launcher::friendNetworks() const {
    std::vector<FriendNetwork> networks{FriendNetwork::steam};
#ifdef LAUNCHME_UI_TEST
    if (!fetch_network_friends_) return networks;
#endif
    const auto on = [&](GameSource source) { return settings_.enabled_pc_sources.contains(sourceSlug(source)); };
    if (on(GameSource::xbox) && xboxConnected()) networks.push_back(FriendNetwork::xbox);
    if (on(GameSource::epic) && !epic_state_.account.empty()) networks.push_back(FriendNetwork::epic);
    // Beside other tabs only: alone it would be a tab with nothing but a button.
    if (networks.size() > 1 && on(GameSource::battlenet) && std::any_of(pc_clients_.begin(), pc_clients_.end(), [](const auto& client) {
            return client.source == GameSource::battlenet && !client.executable.empty(); })) networks.push_back(FriendNetwork::battlenet);
    return networks;
}

void Launcher::loadNetworkFriends(uint32_t generation) {
    const auto now = std::chrono::steady_clock::now();
    for (const auto network : friend_networks_) {
        if (network == FriendNetwork::steam || friend_pending_.contains(network)) continue;
        if (network == FriendNetwork::battlenet) {
            friend_sources_[network] = {{}, tr(L"Battle.net pokazuje znajomych i czat tylko we własnym kliencie.")};
            continue;
        }
        const auto at = friend_sources_at_.find(network);
        if (friend_sources_.contains(network) && at != friend_sources_at_.end() && now - at->second < fresh_for) {
            loadFriendAvatars(friend_sources_[network].friends, generation); // The drawer opened with no pictures.
            continue;
        }
        friend_pending_.insert(network);
        runOnWorker([network, fetch = fetch_network_friends_, config = userConfigDirectory(), account = epic_state_.account, gateway = store_gateway_, alive = alive_] {
            if (fetch) return fetch(network);
            return network == FriendNetwork::xbox ? askXbox(config, [alive] { return !alive->load(); }) : askEpic(account, *gateway);
        }, [network](Launcher& app, std::optional<FriendsResult> answer) {
            // Closed or opened anew since: whoever is asked now, this is their latest list.
            app.friend_pending_.erase(network);
            auto result = answer ? std::move(*answer) : FriendsResult{{}, tr(L"Nie udało się wczytać znajomych.")};
            if (result.error.empty()) app.friend_sources_at_[network] = std::chrono::steady_clock::now();
            else app.friend_sources_at_.erase(network);
            auto people = result.friends;
            app.friend_sources_[network] = std::move(result);
            if (!app.friendsWanted()) return;
            app.composeFriends();
            if (!people.empty()) app.loadFriendAvatars(std::move(people), app.friends_generation_);
        });
    }
}

void Launcher::composeFriends() {
    const auto focused = friends_cursor_ < friends_.friends.size() ? friends_.friends[friends_cursor_].id : 0;
    const float before = friends_layout::rowTop(friends_.friends, friends_cursor_, friendTabs());
    const bool together = friendTabs() && !friend_filter_;
    FriendsResult shown;
    std::wstring error;
    bool waiting = false;
    for (const auto network : friend_networks_) {
        if (friend_filter_ ? *friend_filter_ != network : network == FriendNetwork::battlenet) continue;
        waiting |= friend_pending_.contains(network);
        const auto source = friend_sources_.find(network);
        if (source == friend_sources_.end()) continue;
        if (error.empty()) error = source->second.error;
        shown.no_presence |= source->second.no_presence;
        if (together && !source->second.error.empty()) continue; // Its own tab says what is wrong.
        shown.friends.insert(shown.friends.end(), source->second.friends.begin(), source->second.friends.end());
    }
    friends_loading_ = waiting && shown.friends.empty();
    if (!friends_loading_ && (!together || shown.friends.empty())) shown.error = std::move(error);
    if (together) sortFriends(shown.friends);
    friends_ = std::move(shown);
    // The same friend keeps the focus, and the list its place, as others arrive around them.
    const auto found = std::find_if(friends_.friends.begin(), friends_.friends.end(), [&](const FriendInfo& person) { return person.id == focused; });
    friends_cursor_ = found == friends_.friends.end() ? 0 : static_cast<size_t>(found - friends_.friends.begin());
    if (found == friends_.friends.end()) friends_scroll_ = 0;
    else if (friends_scroll_ > 0) {
        const float limit = std::max(0.0f, friends_layout::bottom(friends_.friends, friendTabs()) - friendsFrame().height + 12);
        friends_scroll_ = static_cast<int>(std::clamp(static_cast<float>(friends_scroll_) + friends_layout::rowTop(friends_.friends, friends_cursor_, friendTabs()) - before, 0.0f, limit));
    } else friendsEnsureVisible();
    friendsPopupRefresh();
    friendChatPresence();
    invalidateGameOverlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::friendsEnsureVisible() {
    const float top = friends_layout::rowTop(friends_.friends, friends_cursor_, friendTabs()), header = friends_layout::listTop(friendTabs());
    const float height = friendsFrame().height;
    if (top < header + static_cast<float>(friends_scroll_)) friends_scroll_ = std::max(0, static_cast<int>(top - header - 4));
    if (top + friends_layout::row_height - 5 > height - 12 + static_cast<float>(friends_scroll_))
        friends_scroll_ = static_cast<int>(top + friends_layout::row_height + 7 - height);
    friends_scroll_ = std::clamp(friends_scroll_, 0, std::max(0, static_cast<int>(friends_layout::bottom(friends_.friends, friendTabs()) - height + 12)));
}

int Launcher::friendTab() const {
    if (!friend_filter_) return 0;
    return static_cast<int>(std::find(friend_networks_.begin(), friend_networks_.end(), *friend_filter_) - friend_networks_.begin()) + 1;
}

void Launcher::friendsSelectTab(int tab) {
    if (!friendTabs() || tab == friendTab()) return;
    if (tab < 0 || tab > static_cast<int>(friend_networks_.size())) { navigationBoundary(); return; }
    if (tab) friend_filter_ = friend_networks_[static_cast<size_t>(tab - 1)]; else friend_filter_.reset();
    friends_back_ = false; friends_cursor_ = 0; friends_scroll_ = 0;
    audio_.navigate();
    composeFriends();
}

void Launcher::openFriendClient() {
    if (execute_(hwnd_, connectPcClient(GameSource::battlenet, pc_clients_)) <= 32)
        showNotification(NotificationKind::error, tr(L"Nie można otworzyć klienta"), L"Battle.net");
}

void Launcher::friendsListClick(float left, float x, float y, bool back) {
    if (back && friends_layout::listBack(left).contains(x, y)) { friendsBack(); return; }
    if (friendTabs())
        if (const int tab = friends_layout::tabHit(left, static_cast<int>(friend_networks_.size()) + 1, x, y); tab >= 0) { friendsSelectTab(tab); return; }
    if (friendClientOffered()) { if (friends_layout::clientButton(left).contains(x, y)) openFriendClient(); return; }
    if (y < friends_layout::listTop(friendTabs())) return; // Rows scrolled under the header are hidden.
    const auto index = friends_layout::hit(friends_.friends, y + static_cast<float>(friends_scroll_), friendTabs());
    if (index) {
        friends_cursor_ = *index; friends_back_ = false;
        const float top = friends_layout::rowTop(friends_.friends, *index, friendTabs()) - static_cast<float>(friends_scroll_);
        if (friendJoinable(friends_.friends[*index]) && friends_layout::joinButton(left, top).contains(x, y)) friendsJoinFocused();
        else friendsChat();
    }
}

bool Launcher::friendsListHit(float left, float x, float y, bool back) const {
    if (back && friends_layout::listBack(left).contains(x, y)) return true;
    if (friendTabs() && friends_layout::tabHit(left, static_cast<int>(friend_networks_.size()) + 1, x, y) >= 0) return true;
    if (friendClientOffered()) return friends_layout::clientButton(left).contains(x, y);
    return y >= friends_layout::listTop(friendTabs()) && x < left + friends_layout::drawer_width &&
           friends_layout::hit(friends_.friends, y + static_cast<float>(friends_scroll_), friendTabs()).has_value();
}
