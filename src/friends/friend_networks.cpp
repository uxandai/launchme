#include "friend_networks.hpp"
#include "../i18n/i18n.hpp"
#include "../net/json.hpp"
#include "../net/url_encoding.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <set>

namespace friend_networks {
namespace {
using text_encoding::wideLenient;
constexpr size_t most_friends = 1000, names_at_once = 50;

std::string field(const json::Value& value, const char* key) { const auto* p = value.get(key); return p ? p->stringOr() : std::string{}; }
bool flag(const json::Value& value, const char* key) { const auto* p = value.get(key); return p && p->type == json::Value::Type::boolean && p->flag; }
// An Epic account id: 32 hexadecimal digits. Anything else never reaches an address.
bool epicAccount(const std::string& id) {
    return id.size() == 32 && std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); });
}
FriendsResult failed(std::wstring error) { return {{}, std::move(error)}; }
}

std::wstring name(FriendNetwork network) {
    switch (network) {
    case FriendNetwork::xbox: return L"Xbox";
    case FriendNetwork::epic: return L"Epic Games";
    case FriendNetwork::battlenet: return L"Battle.net";
    default: return L"Steam";
    }
}

uint64_t friendId(FriendNetwork network, std::string_view account) {
    uint64_t hash = 14695981039346656037ULL; // FNV-1a.
    const auto add = [&](unsigned char byte) { hash = (hash ^ byte) * 1099511628211ULL; };
    add(static_cast<unsigned char>(network));
    for (const char c : account) add(static_cast<unsigned char>(c));
    return hash | (1ULL << 63);
}

std::wstring statusText(const FriendInfo& person) {
    if (!person.game.empty()) return person.game;
    return person.status > 0 ? tr(L"Dostępny") : person.status == 0 ? tr(L"Niedostępny") : tr(L"Bez statusu");
}

std::wstring joinAddress(const FriendInfo& person) {
    if (person.network != FriendNetwork::steam || !person.id) return {};
    if (person.app_id && person.lobby)
        return L"steam://joinlobby/" + std::to_wstring(person.app_id) + L"/" + std::to_wstring(person.lobby) + L"/" + std::to_wstring(person.id);
    return person.server.empty() ? std::wstring{} : L"steam://connect/" + person.server;
}

std::wstring page(const FriendInfo& person) {
    if (person.account.empty()) return {};
    if (person.network == FriendNetwork::xbox) return L"https://www.xbox.com/play/user/" + url_encoding::component(std::string_view(person.account));
    if (person.network == FriendNetwork::epic && epicAccount(person.account)) return L"https://store.epicgames.com/u/" + wideLenient(person.account);
    return {};
}

FriendsResult xboxFriends(std::string_view answer) {
    const auto root = json::parse(answer, 8 * 1024 * 1024);
    if (!root || root->type != json::Value::Type::object) return failed(tr(L"Nie można pobrać ani uruchomić pomocnika Xbox."));
    if (!flag(*root, "ok")) {
        const auto error = field(*root, "error");
        // An older helper (Windows keeps the pinned one) does not know the command yet.
        if (error == "usage") return failed(tr(L"Znajomych Xbox pokaże dopiero nowszy pomocnik Xbox."));
        return failed(error == "signed_out" ? tr(L"Sesja Xbox wygasła. Połącz konto ponownie.") : tr(L"Brak połączenia z Xbox. Spróbuj ponownie."));
    }
    FriendsResult result;
    const auto* people = root->get("friends");
    if (!people || people->type != json::Value::Type::array) return result;
    for (const auto& entry : people->elements) {
        const auto xuid = field(entry, "xuid");
        FriendInfo person;
        person.name = wideLenient(field(entry, "name")).substr(0, 128);
        if (xuid.empty() || person.name.empty()) continue;
        person.network = FriendNetwork::xbox;
        person.id = friendId(person.network, xuid);
        person.account = field(entry, "gamertag");
        person.status = flag(entry, "online") ? 1 : 0;
        if (person.status) person.game = wideLenient(field(entry, "game")).substr(0, 256);
        if (const auto picture = field(entry, "picture"); picture.starts_with("https://")) person.avatar_url = wideLenient(picture);
        result.friends.push_back(std::move(person));
        if (result.friends.size() == most_friends) break;
    }
    sortFriends(result.friends);
    return result;
}

FriendsResult epicFriends(const std::string& account, const Get& get) {
    const auto offline = [] { return failed(tr(L"Epic nie podało listy znajomych. Spróbuj ponownie później.")); };
    if (!epicAccount(account)) return offline();
    const auto list = get(L"https://friends-public-service-prod06.ol.epicgames.com/friends/api/public/friends/" + wideLenient(account) + L"?includePending=false");
    const auto root = list ? json::parse(*list, 4 * 1024 * 1024) : std::nullopt;
    if (!root || root->type != json::Value::Type::array) return offline();
    std::vector<std::string> ids;
    std::set<std::string> seen;
    for (const auto& entry : root->elements) {
        const auto id = field(entry, "accountId");
        if (!epicAccount(id) || field(entry, "status") != "ACCEPTED" || !seen.insert(id).second) continue;
        ids.push_back(id);
        if (ids.size() == most_friends) break;
    }
    FriendsResult result;
    for (size_t first = 0; first < ids.size(); first += names_at_once) {
        std::wstring url = L"https://account-public-service-prod03.ol.epicgames.com/account/api/public/account?";
        for (size_t i = first; i < std::min(ids.size(), first + names_at_once); ++i) url += (i == first ? L"accountId=" : L"&accountId=") + wideLenient(ids[i]);
        const auto names = get(url);
        const auto page = names ? json::parse(*names, 1024 * 1024) : std::nullopt;
        if (!page || page->type != json::Value::Type::array) {
            if (result.friends.empty()) return offline(); // Not one name: an id says nothing to anyone.
            break;
        }
        for (const auto& entry : page->elements) {
            const auto id = field(entry, "id");
            FriendInfo person;
            person.name = wideLenient(field(entry, "displayName")).substr(0, 128);
            if (person.name.empty() || !seen.erase(id)) continue; // Asked for, and once.
            person.network = FriendNetwork::epic;
            person.id = friendId(person.network, id);
            person.account = id;
            person.status = -1;
            result.friends.push_back(std::move(person));
        }
    }
    sortFriends(result.friends);
    return result;
}
}
