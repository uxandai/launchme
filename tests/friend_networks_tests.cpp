// The answers of the friends' networks, from fixtures: launchme-xbox's and Epic's.
#include "../src/friends/friend_networks.hpp"
#include "../src/i18n/i18n.hpp"

#include <iostream>
#include <set>

using namespace friend_networks;

int main() {
    int failures = 0;
    const auto check = [&](bool good, const char* what) { if (!good) { std::cerr << "friend_networks: " << what << '\n'; ++failures; } };

    // Ids never meet a SteamID64, nor each other's network.
    check(friendId(FriendNetwork::xbox, "2535") >> 63 == 1 && friendId(FriendNetwork::xbox, "2535") != friendId(FriendNetwork::epic, "2535") &&
          friendId(FriendNetwork::xbox, "2535") == friendId(FriendNetwork::xbox, "2535"), "ids");

    const auto xbox = xboxFriends(R"({"ok":true,"friends":[
        {"xuid":"3","gamertag":"Zed","name":"Zed","online":false,"game":"Left over","picture":"http://plain.test/a.png"},
        {"xuid":"1","gamertag":"Luna 4821","name":"Luna#4821","online":true,"game":"Forza Horizon 6","picture":"https://images-eds-ssl.xboxlive.com/image?url=a"},
        {"xuid":"2","gamertag":"Kuba","name":"Kuba","online":true,"game":null,"picture":null},
        {"xuid":"","name":"Nobody"},{"xuid":"9","name":""}]})");
    check(xbox.error.empty() && xbox.friends.size() == 3, "xbox size");
    if (xbox.friends.size() == 3) {
        const auto& luna = xbox.friends[0];
        check(luna.name == L"Luna#4821" && luna.game == L"Forza Horizon 6" && luna.status == 1 && luna.network == FriendNetwork::xbox && !luna.avatar_url.empty(), "xbox in game first");
        check(page(luna) == L"https://www.xbox.com/play/user/Luna%204821", "xbox page");
        check(xbox.friends[1].name == L"Kuba" && statusText(xbox.friends[1]) == L"Dostępny", "xbox online next");
        check(xbox.friends[2].status == 0 && xbox.friends[2].game.empty() && xbox.friends[2].avatar_url.empty(), "xbox offline has no game");
    }
    const auto old_helper = xboxFriends(R"({"ok":false,"error":"usage","message":"unknown command friends"})").error;
    const auto expired = xboxFriends(R"({"ok":false,"error":"signed_out"})").error, broken = xboxFriends("").error, down = xboxFriends(R"({"ok":false,"error":"network"})").error;
    check(std::set{old_helper, expired, broken, down}.size() == 4 && !old_helper.empty() && !broken.empty(), "xbox errors differ");
    check(xboxFriends(R"({"ok":true,"friends":[]})").error.empty(), "xbox without friends is no error");

    const std::string me(32, 'a'), ola(32, 'b'), jan(32, 'c'), waiting(32, 'd');
    std::vector<std::wstring> asked;
    const auto get = [&](const std::wstring& url) -> std::optional<std::string> {
        asked.push_back(url);
        if (url.find(L"/friends/api/public/friends/") != std::wstring::npos)
            return R"([{"accountId":")" + ola + R"(","status":"ACCEPTED"},{"accountId":")" + jan + R"(","status":"ACCEPTED"},{"accountId":")" + ola +
                   R"(","status":"ACCEPTED"},{"accountId":")" + waiting + R"(","status":"PENDING"},{"accountId":"../../evil","status":"ACCEPTED"}])";
        return R"([{"id":")" + ola + R"(","displayName":"Ola"},{"id":")" + jan + R"(","displayName":"Jan"},{"id":")" + waiting + R"(","displayName":"Not asked for"},{"id":")" + ola + R"(","displayName":"Again"}])";
    };
    const auto epic = epicFriends(me, get);
    check(epic.error.empty() && epic.friends.size() == 2 && asked.size() == 2, "epic size");
    if (epic.friends.size() == 2) {
        check(epic.friends[0].name == L"Jan" && epic.friends[1].name == L"Ola" && epic.friends[0].status < 0 && statusText(epic.friends[0]) == L"Bez statusu", "epic names, no status");
        check(page(epic.friends[1]) == L"https://store.epicgames.com/u/" + std::wstring(32, L'b'), "epic page");
    }
    check(asked.size() == 2 && asked[1].find(L"evil") == std::wstring::npos && asked[1].find(std::wstring(32, L'd')) == std::wstring::npos, "epic asks only for accepted ids");
    asked.clear();
    check(!epicFriends("../x", get).error.empty() && asked.empty(), "epic refuses a strange account");
    check(!epicFriends(me, [](const std::wstring&) { return std::optional<std::string>{}; }).error.empty(), "epic offline");
    // Many friends: names in portions, and those read stay when a later portion fails.
    int portion = 0;
    const auto many = epicFriends(me, [&](const std::wstring& url) -> std::optional<std::string> {
        const auto id = [](int i) { auto text = std::to_string(1000 + i); return std::string(32 - text.size(), '0') + text; };
        if (url.find(L"/friends/api/") != std::wstring::npos) {
            std::string list = "[";
            for (int i = 0; i < 60; ++i) list += (i ? "," : "") + ("{\"accountId\":\"" + id(i)) + "\",\"status\":\"ACCEPTED\"}";
            return list + "]";
        }
        if (portion++) return {};
        std::string names = "[";
        for (int i = 0; i < 50; ++i) names += (i ? "," : "") + ("{\"id\":\"" + id(i)) + "\",\"displayName\":\"P" + std::to_string(i) + "\"}";
        return names + "]";
    });
    check(many.error.empty() && many.friends.size() == 50 && portion == 2, "epic portions");

    // Together: in game, online, offline, unknown.
    auto all = xbox.friends;
    all.insert(all.begin(), epic.friends.begin(), epic.friends.end());
    all.push_back({5, L"Ala", L"Hades", {}, 1});
    sortFriends(all);
    check(all.size() == 6 && all[0].name == L"Ala" && all[1].name == L"Luna#4821" && all[3].status == 0 && all[5].status < 0, "sorted together");
    // Dołącz do gry: a lobby first, else a server others can reach; nothing otherwise, nor on another network.
    FriendInfo playing{76561198000000001ULL, L"Ala", L"Half-Life", {}, 1};
    check(joinAddress(playing).empty(), "in a game that says nothing about joining");
    playing.app_id = 70; playing.server = publicServer("203.0.113.5:27015");
    check(joinAddress(playing) == L"steam://connect/203.0.113.5:27015", "the server's address");
    playing.lobby = 109775240912345678ULL;
    check(joinAddress(playing) == L"steam://joinlobby/70/109775240912345678/76561198000000001", "the lobby's address");
    playing.network = FriendNetwork::xbox; check(joinAddress(playing).empty(), "only Steam's");
    for (const auto* bad : {"", "0.0.0.0:0", "0.0.0.0:27015", "10.0.0.2:27015", "192.168.1.4:27015", "172.20.0.1:1", "169.254.7.7:27015", "127.0.0.1:27015",
                            "203.0.113.5", "203.0.113.5:0", "203.0.113.5:70000", "203.0.113.256:1", "203.0.113.5:27015/x", "203.0.113.5:27015 +exec", "example.org:27015"})
        check(publicServer(bad).empty(), bad);
    const auto profile = profilePresence("<profile><onlineState>in-game</onlineState><inGameServerIP>203.0.113.5:27015</inGameServerIP><inGameInfo>"
        "<gameName><![CDATA[Half-Life]]></gameName><gameLink><![CDATA[https://steamcommunity.com/app/70]]></gameLink></inGameInfo></profile>");
    check(profile.app_id == 70 && profile.server == L"203.0.113.5:27015" && profile.game == L"Half-Life", "a public profile's server");
    // Another network's friend never leads to a Steam profile.
    check(fetchFriendAvatar(epic.friends.front(), {}).empty(), "no Steam picture for Epic");
    return failures;
}
