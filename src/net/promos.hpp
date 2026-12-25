#pragma once
// The Stores' Promotions tab (src/app/store_hub.cpp): games that are free to keep right now, the ones
// announced to be free next, and discounts, read from the stores' own public pages:
//   Epic Games   store-site-backend-static.ak.epicgames.com/freeGamesPromotions (this week's and next week's free games)
//   Steam        api.steampowered.com/IStoreQueryService/Query (discounted games, best sellers first, with
//                reviews and art) and store.steampowered.com/api/featuredcategories (its "specials")
//   GOG          catalog.gog.com/v1/catalog (discounted, trending first)
//   itch.io      itch.io/games/on-sale.xml and games/free/platform-windows.xml
//   CheapShark   cheapshark.com/api/1.0/deals (Epic, Humble, Fanatical, GMG and other stores, in dollars)
//   GamerPower   gamerpower.com/api/giveaways (free-to-keep PC games and add-ons; named on each of its tiles)
//   FreeToGame   freetogame.com/api/games (free-to-play games)
// No account and no key; the requests carry the region (country, currency) and language only. Bodies are
// cached for 30 minutes in <config>/store-hub/promos; a source that fails keeps its last copy.
// Parsing is pure and never throws: a changed or damaged answer yields no offers from that source.
#include "http.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace promos {
enum class Store { epic, steam, gog, other, itch };
enum class Kind { game, addon, online }; // online: free to play always, nothing to claim.

struct Offer {
    Store store = Store::other;
    std::wstring title;
    std::wstring url;      // Its store page (https).
    std::wstring image;    // A wide picture (https); may be empty.
    std::wstring where;    // "Epic Games", "Steam", "GOG", or the giveaway's platforms and source ("Itch.io, DRM-Free · GamerPower").
    std::wstring price;    // What it costs now, as the store writes it; empty when unknown or free.
    std::wstring regular;  // Its usual price; empty when unknown.
    int discount = 0;      // Percent off; 100 for a free game.
    bool free = false;     // Free to keep.
    int64_t starts = 0;    // Unix seconds; a game announced to be free begins then.
    int64_t ends = 0;      // 0: unknown.
    Kind kind = Kind::game;
    int64_t amount = -1;   // The price in cents of `currency`; -1: unknown.
    std::string currency;
    int rating = 0;        // Percent of good reviews; 0: unknown.
    std::wstring hero;     // A large picture for a big tile (https); empty: `image`.
    uint32_t steam_app = 0; // Its Steam number, where another store's deal names it (art).
    // Epic's giveaways: the offer, the game's namespace (its holiday gifts share one), the box art, since when it is free.
    std::string id, space;
    std::wstring tall;
    int64_t since = 0;
    bool operator==(const Offer&) const = default;
};

struct Feed {
    std::vector<Offer> free_now, free_soon, deals; // deals: as popular as their stores say, the stores in turn.
    std::vector<Offer> addons, online;             // Free add-ons to claim; games that are always free.
    bool unavailable = false; // Nothing could be read, not even a cached copy.
    bool empty() const { return free_now.empty() && free_soon.empty() && deals.empty() && addons.empty() && online.empty(); }
};

struct Region {
    std::string country = "US";   // ISO 3166-1 alpha-2.
    std::string currency = "USD"; // ISO 4217.
    // The interface's language: Steam's name of it and a locale.
    std::wstring steam_language = L"english", locale = L"en-US";
};

// This machine's region (Windows: the user's location and currency; Linux: the locale's country).
Region systemRegion(std::wstring steam_language, std::wstring locale);
// A smaller copy of a store picture where its CDN makes one (Epic, GOG); other addresses unchanged. large: for a big tile.
std::wstring tilePicture(std::wstring url, bool large = false);

// "kończy się dziś", "jeszcze 3 dni", "do 12.11"; empty without an end. dayOf: "12.11", in local time.
std::wstring untilText(int64_t ends, int64_t now);
std::wstring dayOf(int64_t time);
// A giveaway in its first two days.
inline bool fresh(const Offer& offer, int64_t now) { return offer.free && offer.since && offer.since <= now && now - offer.since < 2 * 86400; }

std::vector<Offer> parseEpic(std::string_view body, int64_t now, const Region& region);
std::vector<Offer> parseSteam(std::string_view body);
std::vector<Offer> parseGog(std::string_view body);
std::vector<Offer> parseGamerPower(std::string_view body, int64_t now);
std::vector<Offer> parseSteamQuery(std::string_view body, int64_t now); // Adult-only games are left out.
std::vector<Offer> parseCheapShark(std::string_view body);
std::vector<Offer> parseItch(std::string_view body, int64_t now); // RSS: the sale's or the free games' page.
std::vector<Offer> parseFreeToGame(std::string_view body);
struct Sources { std::vector<Offer> epic, steam, gog, giveaways, shops, itch, online; };
// One feed: giveaways the stores list themselves are not repeated; a game discounted in several
// stores is shown once, where it is cheapest.
Feed combine(Sources sources, int64_t now);

// ---- What the tab shows ----
enum class Show { all, free, deals, online, addons };
enum class Sort { popular, discount, price, ending, rating, name };
struct Filter {
    Show show = Show::all;
    std::wstring shop;    // shopName(); empty: every store.
    int level = 0;        // 1..3: at most priceLimit(currency, level).
    int discount = 0;     // At least this many percent.
    Sort sort = Sort::popular;
    bool hide_owned = false;
    std::wstring query;   // Words of the title or the store.
    bool operator==(const Filter&) const = default;
    // What the filter button counts (the chosen category and the search are seen elsewhere).
    int active() const { return !shop.empty() + (level > 0) + (discount > 0) + (sort != Sort::popular) + hide_owned; }
    // The front page with its sections gives way to one list of results.
    bool narrowed() const { return show != Show::all || active() > (hide_owned ? 1 : 0) || !query.empty(); }
};
// "Steam", "Fanatical", "itch.io": the store without its extra words.
std::wstring shopName(const Offer& offer);
// The stores of a feed with how many offers each has, most first.
std::vector<std::pair<std::wstring, size_t>> shops(const Feed& feed);
// "Up to 20 zł": a low, a middle and a higher limit in cents; 0 for a currency without them.
int64_t priceLimit(std::string_view currency, int level);
// owned: titleKey()s of the player's games.
std::vector<const Offer*> select(const Feed& feed, const Filter& filter, const std::set<std::wstring>& owned, int64_t now);

// "2026-11-05T16:00:00.000Z" or "2026-11-12 23:59:00" (UTC) as Unix seconds; 0 when it is neither.
int64_t parseTime(std::string_view text);
// 7649, "PLN" → "76,49 zł"; other currencies keep their code ("12.99 USD" as "$12.99", "€12,99").
std::wstring money(int64_t cents, std::string_view currency);
// Titles compared across stores: lowercase letters and digits only.
std::wstring titleKey(std::wstring_view title);

// "Sea of Stars: Sunset Edition" → "Sea of Stars": the account lists the game, the giveaway its edition.
std::wstring withoutEdition(std::wstring_view title);
// The player's games, to know a giveaway of one.
class Owned {
public:
    void add(std::wstring_view title, const std::string& space);
    bool has(const Offer& offer) const;
private:
    std::set<std::wstring> titles_;
    std::set<std::string> spaces_;
};

using Get = std::function<HttpResponse(const std::wstring& url)>;
inline constexpr int64_t cache_seconds = 30 * 60;
// Blocking (a worker's): each source from its fresh cached body, else the network, else its stale copy.
// The sources are asked side by side; one after another through a given `get`.
Feed load(const std::filesystem::path& cache, const Region& region, bool refresh, int64_t now, const Get& get = {});
// Epic's giveaways alone, now and next, out of the same cache; nullopt without an answer.
std::optional<std::vector<Offer>> loadEpic(const std::filesystem::path& cache, const Region& region, bool refresh, int64_t now, const Get& get = {});
}
