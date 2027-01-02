// The game databases of metadata_sources (src/library/metadata_sources.hpp): IGDB (Twitch's client
// credentials: a token, then Apicalypse queries over POST) and TheGamesDB (its API key; developers,
// publishers and genres come as IDs, their names from its lists, read once a run). Both search the
// game's own console when Launchme knows its ID there.
#include "metadata_sources.hpp"

#include "../i18n/i18n.hpp"
#include "../net/json.hpp"
#include "../net/url_encoding.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/user_config.hpp"

#include <algorithm>
#include <ctime>
#include <map>
#include <mutex>

namespace metadata_sources {
namespace {
using Type = json::Value::Type;
constexpr size_t body_limit = 4 * 1024 * 1024;
constexpr size_t kept = 5; // Games kept from each database.

std::wstring wide(std::string_view text) { return text_encoding::wideLenient(text); }
std::string field(const json::Value* value, std::string_view name) {
    const auto* found = value ? value->get(name) : nullptr;
    return found && found->type == Type::string ? found->text : std::string{};
}
long long number(const json::Value* value, std::string_view name) {
    const auto* found = value ? value->get(name) : nullptr;
    return found && found->type == Type::number ? static_cast<long long>(found->numeric) : 0;
}
std::string bodyText(const HttpResponse& response) {
    return response.status == 200 ? std::string(reinterpret_cast<const char*>(response.body.data()), response.body.size()) : std::string{};
}
std::optional<json::Value> parsed(std::string_view body) {
    if (body.empty()) return std::nullopt;
    return json::parse(body, body_limit);
}
std::wstring isoDay(long long seconds) {
    if (seconds <= 0) return {};
    const std::time_t time = static_cast<std::time_t>(seconds);
    std::tm day{};
#ifdef _WIN32
    if (gmtime_s(&day, &time) != 0) return {};
#else
    if (!gmtime_r(&time, &day)) return {};
#endif
    wchar_t text[16];
    std::swprintf(text, 16, L"%04d-%02d-%02d", day.tm_year + 1900, day.tm_mon + 1, day.tm_mday);
    return text;
}
void add(std::wstring& list, const std::wstring& item) {
    if (item.empty() || list.find(item) != std::wstring::npos) return;
    if (!list.empty()) list += L", ";
    list += item;
}
void ranked(std::vector<Offer>& offers, const Query& query) {
    for (auto& offer : offers) offer.score = std::max(offer.score, titleScore(query.title, offer.title));
    std::erase_if(offers, [](const Offer& offer) { return offer.score <= 0; });
    std::stable_sort(offers.begin(), offers.end(), [](const Offer& a, const Offer& b) { return a.score > b.score; });
    if (offers.size() > kept) offers.resize(kept);
}

// Launchme's consoles (Game::platform) in the databases: IGDB's and TheGamesDB's platform IDs (checked against
// thegamesdb.net/list_platforms.php, and for IGDB its docs' examples plus RomM's and a public list that agree).
struct PlatformIds { std::vector<int> igdb, thegamesdb; };
PlatformIds platformIds(std::wstring_view platform) {
    static const std::map<std::wstring_view, PlatformIds> known{
        {L"NES", {{18, 99}, {7}}},          {L"SNES", {{19, 58}, {6}}},          {L"N64", {{4}, {3}}},
        {L"Game Boy", {{33}, {4}}},         {L"Game Boy Color", {{22}, {41}}},   {L"Game Boy Advance", {{24}, {5}}},
        {L"GameCube", {{21}, {2}}},         {L"Wii", {{5}, {9}}},                {L"Wii / GameCube", {{5, 21}, {9, 2}}},
        {L"DS", {{20}, {8}}},               {L"3DS", {{37, 137}, {4912}}},       {L"Nintendo 3DS", {{37, 137}, {4912}}},
        {L"Wii U", {{41}, {38}}},           {L"Switch", {{130}, {4971}}},        {L"Switch 2", {{508}, {5021}}},
        {L"PS1", {{7}, {10}}},              {L"PS2", {{8}, {11}}},               {L"PS3", {{9}, {12}}},
        {L"PS4", {{48}, {4919}}},           {L"PS5", {{167}, {4980}}},           {L"PSP", {{38}, {13}}},
        {L"PS Vita", {{46}, {39}}},
        {L"Master System", {{64}, {35}}},   {L"Mega Drive", {{29, 78, 30}, {18, 36, 21, 33}}},
        {L"Saturn", {{32}, {17}}},          {L"Dreamcast", {{23}, {16}}},
        {L"Xbox", {{11}, {14}}},            {L"Xbox 360", {{12}, {15}}},         {L"Xbox One", {{49}, {4920}}},
        {L"Xbox Series", {{169}, {4981}}},  {L"Amiga", {{16}, {4911}}},          {L"Arcade", {{52}, {23}}},
        {L"DOS", {{13}, {1}}}, // TheGamesDB has no DOS of its own: its games are under PC.
    };
    const auto found = known.find(platform);
    return found != known.end() ? found->second : PlatformIds{};
}
std::wstring joinedIds(const std::vector<int>& ids) {
    std::wstring text;
    for (const int id : ids) text += (text.empty() ? L"" : L",") + std::to_wstring(id);
    return text;
}

// --- IGDB ---------------------------------------------------------------------
// One token per run and client (Twitch's app access tokens last weeks); a refused one is asked again.
struct IgdbToken { std::mutex lock; std::wstring client, token; };
IgdbToken& igdbToken() { static IgdbToken token; return token; }

std::wstring igdbAccess(const Query& query, const HttpPost& post, bool fresh) {
    auto& cache = igdbToken();
    std::lock_guard guard(cache.lock);
    if (!fresh && cache.client == query.igdb_client && !cache.token.empty()) return cache.token;
    cache.token.clear();
    // As IGDB's docs ask it: a POST with the three parameters in its address.
    const auto url = L"https://id.twitch.tv/oauth2/token?client_id=" + url_encoding::component(query.igdb_client) +
                     L"&client_secret=" + url_encoding::component(query.igdb_secret) + L"&grant_type=client_credentials";
    const auto root = parsed(bodyText(post(url, L"Accept: application/json\r\n", std::string{}, 64 * 1024)));
    cache.token = wide(field(root ? &*root : nullptr, "access_token"));
    cache.client = query.igdb_client;
    return cache.token;
}
// Apicalypse's string: no quote or backslash of the title can end it.
std::string apicalypse(const std::wstring& text) {
    std::string result;
    for (const char ch : text_encoding::utf8Lenient(text)) if (ch != '"' && ch != '\\' && ch != ';') result += ch;
    return result;
}
} // namespace

std::vector<Offer> parseIgdb(std::string_view body, const Query& query) {
    std::vector<Offer> offers;
    const auto root = parsed(body);
    if (!root || root->type != Type::array) return offers;
    for (const auto& game : root->elements) {
        Offer offer;
        offer.source = Source::igdb;
        offer.title = wide(field(&game, "name"));
        offer.id = std::to_string(number(&game, "id"));
        if (offer.title.empty() || offer.id == "0") continue;
        // Keep the canonical display title when an alternate title matched the search.
        if (const auto* aliases = game.get("alternative_names"); aliases && aliases->type == Type::array)
            for (const auto& alias : aliases->elements)
                offer.score = std::max(offer.score, titleScore(query.title, wide(field(&alias, "name"))));
        auto summary = field(&game, "summary");
        if (summary.empty()) summary = field(&game, "storyline");
        offer.details.description = wide(summary);
        offer.details.release_date = isoDay(number(&game, "first_release_date"));
        if (const auto* genres = game.get("genres"); genres && genres->type == Type::array)
            for (const auto& genre : genres->elements) add(offer.details.genres, wide(field(&genre, "name")));
        if (const auto* companies = game.get("involved_companies"); companies && companies->type == Type::array)
            for (const auto& company : companies->elements) {
                const auto name = wide(field(company.get("company"), "name"));
                const auto* developer = company.get("developer");
                const auto* publisher = company.get("publisher");
                if (developer && developer->type == Type::boolean && developer->flag) add(offer.details.developer, name);
                if (publisher && publisher->type == Type::boolean && publisher->flag) add(offer.details.publisher, name);
            }
        if (const auto image = field(game.get("cover"), "image_id"); !image.empty())
            offer.image = L"https://images.igdb.com/igdb/image/upload/t_cover_big/" + wide(image) + L".jpg";
        offers.push_back(std::move(offer));
    }
    ranked(offers, query);
    return offers;
}

Found findIgdb(const Query& query, const HttpPost& post) {
    Found found;
    if (query.igdb_client.empty() || query.igdb_secret.empty()) { found.error = tr(L"Brak Client ID lub Client Secret IGDB (Ustawienia → Media i dane → Klucze usług)."); return found; }
    if (query.title.empty()) return found;
    const auto ids = platformIds(query.platform).igdb;
    std::string request = "search \"" + apicalypse(query.title) + "\"; "
                          "fields name,summary,storyline,first_release_date,genres.name,alternative_names.name,involved_companies.developer,"
                          "involved_companies.publisher,involved_companies.company.name,cover.image_id;";
    if (!ids.empty()) request += " where platforms = (" + text_encoding::utf8Lenient(joinedIds(ids)) + ");";
    request += " limit 12;";
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto token = igdbAccess(query, post, attempt > 0);
        if (token.empty()) { found.error = tr(L"IGDB odrzucił Client ID lub Client Secret (Ustawienia → Media i dane → Klucze usług)."); return found; }
        const auto response = post(L"https://api.igdb.com/v4/games",
                                   L"Client-ID: " + query.igdb_client + L"\r\nAuthorization: Bearer " + token + L"\r\nAccept: application/json\r\nContent-Type: text/plain\r\n",
                                   request, body_limit);
        if (response.status == 401 && attempt == 0) continue; // An expired token: a new one, once.
        if (response.status != 200) { found.error = L"IGDB: " + std::to_wstring(response.status); return found; }
        found.offers = parseIgdb(bodyText(response), query);
        found.answered = true;
        break;
    }
    if (found.offers.empty() && found.error.empty()) found.error = tr(L"IGDB nie zna tej gry.");
    return found;
}

// --- TheGamesDB -----------------------------------------------------------------
namespace {
// Its developers', publishers' and genres' names by ID, read once a run (each list is one request).
struct TgdbNames { std::mutex lock; bool read = false; std::map<long long, std::wstring> developers, publishers, genres; };
TgdbNames& tgdbNames() { static TgdbNames names; return names; }

void readNames(std::map<long long, std::wstring>& into, const ArtworkHttp& get, const std::wstring& key, const wchar_t* path, std::string_view list) {
    const auto root = parsed(bodyText(get(L"https://api.thegamesdb.net/v1/" + std::wstring(path) + L"?apikey=" + url_encoding::component(key),
                                          L"Accept: application/json\r\n", body_limit)));
    const auto* items = root ? root->get("data") : nullptr;
    items = items ? items->get(list) : nullptr;
    if (!items || items->type != Type::object) return;
    for (const auto& [id, item] : items->properties)
        if (const auto name = field(&item, "name"); !name.empty()) into[number(&item, "id")] = wide(name);
}
std::wstring namesOf(const json::Value* ids, const std::map<long long, std::wstring>& names) {
    std::wstring text;
    if (!ids || ids->type != Type::array) return text;
    for (const auto& id : ids->elements)
        if (id.type == Type::number)
            if (const auto found = names.find(static_cast<long long>(id.numeric)); found != names.end()) add(text, found->second);
    return text;
}
} // namespace

std::vector<Offer> parseTheGamesDb(std::string_view body, const Query& query, const TheGamesDbLists* names) {
    std::vector<Offer> offers;
    const auto root = parsed(body);
    const auto* data = root ? root->get("data") : nullptr;
    const auto* games = data ? data->get("games") : nullptr;
    if (!games || games->type != Type::array) return offers;
    // Box art: include.boxart.base_url and its files by game.
    const auto* boxart = root->get("include") ? root->get("include")->get("boxart") : nullptr;
    const auto* base = boxart ? boxart->get("base_url") : nullptr;
    auto base_url = field(base, "medium");
    if (base_url.empty()) base_url = field(base, "original");
    const auto* art = boxart ? boxart->get("data") : nullptr;
    for (const auto& game : games->elements) {
        Offer offer;
        offer.source = Source::thegamesdb;
        offer.title = wide(field(&game, "game_title"));
        offer.id = std::to_string(number(&game, "id"));
        if (offer.title.empty() || offer.id == "0") continue;
        offer.details.description = wide(field(&game, "overview"));
        offer.details.release_date = isoDate(field(&game, "release_date"));
        if (names) {
            offer.details.developer = namesOf(game.get("developers"), names->developers);
            offer.details.publisher = namesOf(game.get("publishers"), names->publishers);
            offer.details.genres = namesOf(game.get("genres"), names->genres);
        }
        if (const auto* files = art ? art->get(offer.id) : nullptr; files && files->type == Type::array && !base_url.empty())
            for (const auto& file : files->elements)
                if (field(&file, "type") == "boxart" && field(&file, "side") != "back" && !field(&file, "filename").empty()) {
                    offer.image = wide(base_url + field(&file, "filename"));
                    break;
                }
        offers.push_back(std::move(offer));
    }
    ranked(offers, query);
    return offers;
}

Found findTheGamesDb(const Query& query, const ArtworkHttp& get) {
    Found found;
    if (query.thegamesdb_key.empty()) { found.error = tr(L"Brak klucza TheGamesDB (Ustawienia → Media i dane → Klucze usług)."); return found; }
    if (query.title.empty()) return found;
    const auto key = url_encoding::component(query.thegamesdb_key);
    std::wstring url = L"https://api.thegamesdb.net/v1.1/Games/ByGameName?apikey=" + key + L"&name=" + url_encoding::component(query.title) +
                       L"&fields=overview,publishers,genres&include=boxart";
    if (const auto ids = platformIds(query.platform).thegamesdb; !ids.empty()) url += L"&filter%5Bplatform%5D=" + url_encoding::component(joinedIds(ids));
    const auto response = get(url, L"Accept: application/json\r\n", body_limit);
    if (response.status != 200) { found.error = tr(L"TheGamesDB nie odpowiada (sprawdź klucz)."); return found; }
    const auto body = bodyText(response);
    found.answered = true;
    // The names behind the IDs only once something was found.
    auto& names = tgdbNames();
    {
        std::lock_guard guard(names.lock);
        if (!names.read && body.find("\"game_title\"") != std::string::npos) {
            names.read = true;
            readNames(names.genres, get, query.thegamesdb_key, L"Genres", "genres");
            readNames(names.developers, get, query.thegamesdb_key, L"Developers", "developers");
            readNames(names.publishers, get, query.thegamesdb_key, L"Publishers", "publishers");
        }
        const TheGamesDbLists lists{names.developers, names.publishers, names.genres};
        found.offers = parseTheGamesDb(body, query, &lists);
    }
    if (found.offers.empty()) found.error = tr(L"TheGamesDB nie zna tej gry.");
    return found;
}

void addKeys(Query& query) {
    query.thegamesdb_key = userSecret(L"THEGAMESDB_API_KEY", L"thegamesdb_api_key.txt");
    query.igdb_client = userSecret(L"IGDB_CLIENT_ID", L"igdb_client_id.txt");
    query.igdb_secret = userSecret(L"IGDB_CLIENT_SECRET", L"igdb_client_secret.txt");
}
} // namespace metadata_sources
