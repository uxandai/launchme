#pragma once
#include "http.hpp"
#include "../i18n/i18n.hpp"
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>

namespace glance {
inline constexpr int section_count = 4;
inline constexpr size_t item_limit = 24;    // Your games' announcements, new on Steam.
inline constexpr size_t feed_limit = 48;    // The most one page shows: every headline, a chip of the calendar.
inline constexpr size_t outlet_limit = 20;  // Headlines of one outlet.
inline constexpr size_t owned_limit = 12;
inline constexpr int near_days = 30;        // The calendar opens on them; the released go as far back.
inline constexpr int month_chips = 6;       // Months with a chip of their own, "later" after them.
enum class Section { steam, upcoming, news, owned };
enum class ReleasePrecision { unknown, day, month, quarter, year };
struct ReleaseDate {
    ReleasePrecision precision = ReleasePrecision::unknown;
    int year = 0, month = 0, day = 0;
    std::wstring raw;
    bool available = false;
    bool recent = false; // Already out.
};
ReleaseDate parseReleaseDate(std::wstring date);
struct OwnedGame {
    uint32_t app_id = 0;
    std::wstring name;
    uint64_t last_played = 0;
    bool installed = false;
    // Another store's game: its launcher key and the title to look for on Steam while app_id is 0.
    std::string key;
    std::wstring title;
    bool operator==(const OwnedGame&) const = default;
};
struct Item {
    std::wstring title, url, image, source;
    std::string id;
    uint64_t published = 0;
    uint32_t app_id = 0;
    std::vector<std::wstring> fallback_images;
    ReleaseDate release;
    std::wstring summary; // Headlines: the first words of the article, for the large card.
    std::string outlet;   // Headlines: Outlet::id.
    bool gift = false;    // A game Epic hands out until `until`: `url` is its page, `id` its offer.
    int64_t until = 0;
    int rank = 0;         // The calendar: the place on Steam's list of the most wanted, 0: not on it.
    // Steam search rows only: the review summary (share positive, count).
    std::optional<int> review_percent;
    std::optional<uint32_t> review_count;
};
// One way to narrow a page down: an outlet, a month. The caller words it (glance_ui::chipLabel).
struct Chip {
    std::string key; // "": every outlet. The calendar: near, wanted, 2027-03, later, undated, recent.
    size_t count = 0;
    bool operator==(const Chip&) const = default;
};
struct Feed {
    std::vector<Item> items;
    bool unavailable = false, stale = false;
    size_t games_total = 0, games_selected = 0, games_checked = 0;
    bool partial = false; // One of its sources did not answer.
    std::vector<Chip> chips;
    std::string chip; // The one `items` are of.
};
// A gaming site read through its RSS: which ones depends on the interface's language. Links and
// pictures are taken only from the two hosts named here.
struct Outlet {
    const char* id;
    const wchar_t* name;
    const wchar_t* feed;
    const wchar_t* site;
    const wchar_t* images;
};
inline constexpr std::string_view articles = "articles"; // The outlet with long reads instead of news.
std::span<const Outlet> outlets(i18n::Language language);
using Get = std::function<HttpResponse(const std::wstring&, const std::wstring&, size_t)>;
bool articleUrl(std::wstring_view url);
bool imageUrl(std::wstring_view url);
// Markup and entities out of a title or a description.
std::wstring plainText(std::wstring_view html);
// "Tue, 22 Dec 2026 20:25:38 +0100" as Unix time; 0 when it is something else.
uint64_t parsePublished(std::wstring_view date);
std::optional<std::vector<Item>> parseSteam(std::string_view bytes);
std::optional<std::vector<Item>> parseRss(std::string_view bytes, const Outlet& outlet);
std::optional<std::vector<Item>> parseNews(std::string_view bytes, const OwnedGame& game);
std::vector<OwnedGame> selectOwned(std::vector<OwnedGame> games);
// Dedicated network path: only the public roster supplied by the UI is sent, never
// credentials, account IDs or an owned-games request. `match`: the Steam app of a game from another
// store (0: none); without it those games are left out.
using Match = std::function<uint32_t(const OwnedGame&)>;
Feed loadOwned(std::vector<OwnedGame> games, bool english, const std::filesystem::path& cache, bool refresh,
               const Get& get = httpGet, const Match& match = {});
// One public Steam endpoint, with a 30-minute last-good cache. Call off UI.
Feed loadSteam(i18n::Language language, const std::filesystem::path& cache, bool refresh, const Get& get = httpGet);
// The language's outlets together, newest first, or one of them (`chip`). An outlet each its own cache.
Feed loadNews(i18n::Language language, const std::filesystem::path& cache, bool refresh, const Get& get = httpGet, std::string_view chip = {});
struct UpcomingPage {
    std::vector<Item> items;
    int total = 0, start = 0;
};
std::optional<UpcomingPage> parseUpcomingSearch(std::string_view bytes);
// The calendar out of everything found: its chips, and the games of one of them (the first when `chip`
// has none). `today`: 20261223.
Feed calendar(std::vector<Item> found, int today, std::string_view chip = {});
Feed loadUpcoming(const std::filesystem::path& cache, bool refresh, const Get& get = httpGet, std::string_view chip = {});
struct ImageSession { std::unordered_map<std::wstring, std::string> metadata; };
// The page's events carry a localized title image when the RSS body has no banner.
std::wstring steamEventImage(std::string_view bytes, const Item& item, bool english);
// Official image hosts only, bounded and validated before caching. Failure returns no bytes.
std::vector<uint8_t> thumbnail(const Item& item, const std::filesystem::path& slot, const Get& get = httpGet,
                               bool english = false, ImageSession* session = nullptr);
}
