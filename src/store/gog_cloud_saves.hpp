#pragma once
// GOG's cloud saves without Galaxy: the game's own client (its ID and secret stand in the public build manifest),
// its save folders (GOG's remote config), and Galaxy's cloud storage, where each file lies gzipped under
// <user>/<client>/<folder name>/<path>. The protocol as heroic-gogdl (GPL-3.0, imLinguin and the Heroic team)
// speaks it; the comparison is Launchme's own (cloud_saves.hpp). Workers only.
#include "cloud_saves.hpp"
#include "../net/http.hpp"

#include <map>
#include <span>

namespace gog_cloud {
using Send = std::function<HttpResponse(const wchar_t* method, const std::wstring& url, const std::wstring& headers, const std::string* body)>;
HttpResponse send(const wchar_t* method, const std::wstring& url, const std::wstring& headers, const std::string* body); // The network's.

struct Location { std::string name, folder; }; // "saves", "<?DOCUMENTS?>/My Games/…".
struct Client {
    std::string id, secret;
    std::vector<Location> locations;
    bool enabled = false; // The game has cloud saves.
};
// Nullopt: GOG could not be asked. `mac`: the game's Mac build, else the Windows one.
std::optional<Client> client(const std::string& product, bool mac, const Send& send, const cloud_saves::Cancel& cancel);

struct CloudFile { std::string name, hash; int64_t time = 0; }; // "saves/slot1.dat"; the MD5 of its gzipped bytes.
std::optional<std::vector<CloudFile>> parseList(std::string_view json);

// What both sides held after the last sync: lowered name -> the MD5 of the file here and the cloud's hash.
struct Seen { std::string local, cloud; };
using Baseline = std::map<std::string, Seen>;

struct Request {
    std::string user, token; // The game client's token (gog::Service::gameToken).
    Client game;
    cloud_saves::Folders folders;
    std::filesystem::path state;
    cloud_saves::Side side = cloud_saves::Side::automatic;
    cloud_saves::Safety safety;
    std::string expected_revision;
};
cloud_saves::Result sync(const Request& request, const Send& send, const cloud_saves::Cancel& cancel);

// For tests.
std::string gzip(std::span<const uint8_t> bytes);
std::optional<std::string> gunzip(std::string_view bytes);
std::optional<int64_t> parseTime(std::string_view iso);
std::string isoTime(int64_t seconds);
}
