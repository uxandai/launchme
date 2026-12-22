#pragma once
// Friends of the accounts connected for their games, beside Steam's: Xbox (launchme-xbox `friends`)
// and Epic (the launcher's own friends service, through the Epic account's worker). Reading only:
// names, presence and pictures as each network gives them. Battle.net has no such answer for a
// program that is not its client (docs/FRIENDS.md), so it only offers to open the client.
#include "steam_friends.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace friend_networks {
std::wstring name(FriendNetwork network);
// The friend's id in Launchme's lists and avatar cache. The top bit is set, as in no SteamID64.
uint64_t friendId(FriendNetwork network, std::string_view account);
// "Dostępny", "Niedostępny", the game, or that the network gives no status.
std::wstring statusText(const FriendInfo& person);
// The friend's page on the network's own site; empty when there is none (Steam: the chat instead).
std::wstring page(const FriendInfo& person);

// Dołącz do gry: the Steam client's address that takes the player into the friend's lobby or onto their server.
// Empty: Steam does not say where they can be joined.
std::wstring joinAddress(const FriendInfo& person);

// launchme-xbox's answer to `friends`, an error's included.
FriendsResult xboxFriends(std::string_view answer);

// An authorized GET with the account's own token: the body, or nullopt when it was not a 200.
using Get = std::function<std::optional<std::string>(const std::wstring& url)>;
// Epic: the accepted friends, then their display names. Epic gives this list no presence.
FriendsResult epicFriends(const std::string& account, const Get& get);
}
