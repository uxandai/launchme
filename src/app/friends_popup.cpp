// Znajomi on the bottom bar: a small panel over the button, as Dźwięk and Kontrolery have (device_popup.hpp), with
// the friends who are playing or online, Dołącz for the one whose game can be joined, and the way to the full list.
// It asks for the same lists as the drawer (friends.cpp, friend_networks.cpp).
#include "launcher.hpp"
#include "../platform/unix_time.hpp"
#include "../friends/friend_networks.hpp"

#include <algorithm>

bool Launcher::friendsWanted() const { return friends_open_ || (device_popup_ && device_popup_->friends) || (bladesActive() && blade_page_ == places::Page::friends) || static_cast<int64_t>(unix_time::now()) < phone_.friends_until; }

void Launcher::openFriendsPopup() {
    if (!profileMay(profiles::Action::friends)) return;
    device_popup_ = device_popup::State{};
    device_popup_->friends = true;
    device_popup_->rebuildFriends({}, true);
    if (runtime_started_) loadFriends(); else friendsPopupRefresh();
    audio_.context();
    devicePopupRepaint();
}

void Launcher::friendsPopupRefresh() {
    if (!device_popup_ || !device_popup_->friends) return;
    std::vector<device_popup::Row> people;
    for (const auto& person : friends_.friends) { // In game first, then online (sortFriends); no one else here.
        if (person.game.empty() && person.status <= 0) continue;
        device_popup::Row row{device_popup::Kind::person, std::to_wstring(person.id), person.name, friend_networks::statusText(person)};
        row.person = person.id; row.network = person.network; row.playing = !person.game.empty(); row.connected = friendJoinable(person);
        people.push_back(std::move(row));
        if (people.size() >= static_cast<size_t>(device_popup::max_people)) break;
    }
    device_popup_->rebuildFriends(std::move(people), friends_loading_);
    devicePopupRepaint();
}

// The whole list in the drawer (Tryb TV) or on its page.
void Launcher::openFriendsList() {
    if (!profileMay(profiles::Action::friends)) return;
    closeDevicePopup();
    if (!friends_open_) toggleFriendsDrawer();
    if (!friends_open_) return;
    friends_list_ = true; friends_back_ = false; friends_cursor_ = 0; friends_scroll_ = 0;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::friendsPopupAccept(const device_popup::Row& row) {
    if (row.kind != device_popup::Kind::person) { openFriendsList(); return; }
    friendsPersonOpen(row.person);
}

void Launcher::friendsPersonOpen(uint64_t id) {
    const auto found = std::find_if(friends_.friends.begin(), friends_.friends.end(), [&](const FriendInfo& person) { return person.id == id; });
    if (found == friends_.friends.end()) { navigationBoundary(); return; }
    const FriendInfo person = *found;
    if (person.network == FriendNetwork::steam && aurelia_active_) { // The conversation opens in the drawer, over its list.
        openFriendsList();
        if (friends_open_) openFriendChat(person.id, person.name, friend_networks::statusText(person));
        return;
    }
    closeDevicePopup(); closeQuick();
    openFriend(person);
}
