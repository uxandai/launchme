// Dołącz do gry: into the game a Steam friend is playing, by its lobby or its server's address. The Steam client
// does it from its own address (steam://joinlobby, steam://connect); a game Aurelia manages, or a computer without
// the Steam client, goes through `aurelia join`, with the game's session, log and saves as at any other start
// (aureliaLaunch). Only offered when Steam says where the friend can be joined.
#include "launcher.hpp"
#include "../friends/friend_networks.hpp"

#include <algorithm>

bool Launcher::friendJoinable(const FriendInfo& person) const { return !friend_networks::joinAddress(person).empty(); }

const FriendInfo* Launcher::friendToJoin() const {
    if (device_popup_ && device_popup_->friends) {
        const auto& popup = *device_popup_;
        const auto id = popup.selected >= 0 && popup.selected < static_cast<int>(popup.rows.size()) ? popup.rows[static_cast<size_t>(popup.selected)].person : 0;
        const auto found = std::find_if(friends_.friends.begin(), friends_.friends.end(), [&](const FriendInfo& person) { return id && person.id == id; });
        return found != friends_.friends.end() && friendJoinable(*found) ? &*found : nullptr;
    }
    if (!friends_open_ || !friends_list_ || friends_back_ || (!friendsDocked() && friends_tabs_focus_) || plugin_drawer_active_ || friends_cursor_ >= friends_.friends.size()) return nullptr;
    const auto& person = friends_.friends[friends_cursor_];
    return friendJoinable(person) ? &person : nullptr;
}

bool Launcher::friendsJoinFocused() {
    const auto* person = friendToJoin();
    if (!person) return false;
    joinFriend(FriendInfo(*person)); // The list may be put together again meanwhile.
    return true;
}

void Launcher::joinFriend(const FriendInfo& person) {
    const auto address = friend_networks::joinAddress(person);
    if (address.empty()) { navigationBoundary(); return; }
    const Game* owned = nullptr;
    for (const auto& game : grouped_library_) if (steamArtwork(game) && game.app_id == person.app_id) { owned = &game; break; }
    // Joining is playing: a child's games and time count here too, and a game not in the library is not theirs.
    if (owned ? !profileMayPlay(*owned) : !profileMay(profiles::Action::install)) return;
    if (person.lobby && owned && owned->installed && (aureliaManaged(*owned) || (aurelia_active_ && aurelia_authenticated_ && !aurelia_steam_client_))) {
        const Game game = *owned;
        closeDevicePopup(); closeQuick(); closeFriends();
        aureliaLaunch(game, person.id, person.lobby);
        return;
    }
    if (execute_(hwnd_, GameAction{address}) <= 32) {
        showNotification(NotificationKind::error, tr(L"Nie można dołączyć do gry"), tr(L"Uruchom klienta Steam"));
        return;
    }
    showNotification(NotificationKind::launch, tr(L"Dołączanie do gry"), person.game.empty() ? person.name : person.name + L"  ·  " + person.game);
    audio_.launch();
    closeDevicePopup(); closeQuick(); closeFriends();
}
