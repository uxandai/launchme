#include "promos.hpp"
#include "url_encoding.hpp"
#include "json.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <cwctype>
#include <future>
#include <map>
#include <set>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace promos {
namespace {
constexpr size_t max_body = 2 * 1024 * 1024;
constexpr size_t max_offers = 120; // Of one source.

const json::Value& at(const json::Value& value, std::string_view key) {
    static const json::Value empty;
    const auto* found = value.get(key);
    return found ? *found : empty;
}
std::wstring text(const json::Value& value, std::string_view key) {
    const auto& found = at(value, key);
    return found.type == json::Value::Type::string ? text_encoding::wideLenient(found.text) : std::wstring{};
}
bool https(std::wstring_view url) {
    return url.starts_with(L"https://") && url.size() <= 2048 && url.find_first_of(std::wstring_view(L"\0\r\n\" ", 5)) == url.npos;
}
std::wstring clean(std::wstring value) {
    for (auto& c : value) if (c == 0x00A0 || c < L' ') c = L' '; // GOG writes prices with a no-break space.
    while (!value.empty() && value.back() == L' ') value.pop_back();
    while (!value.empty() && value.front() == L' ') value.erase(value.begin());
    return value.substr(0, 256);
}
int64_t daysFromCivil(int64_t year, unsigned month, unsigned day) {
    year -= month <= 2;
    const int64_t era = (year >= 0 ? year : year - 399) / 400;
    const auto yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}
// "161.85", "$9.09" → 16185, 909; -1 when it is no amount.
int64_t cents(std::string_view value) {
    while (!value.empty() && (value.front() < '0' || value.front() > '9')) value.remove_prefix(1);
    int64_t whole = 0, part = 0;
    size_t i = 0, digits = 0;
    for (; i < value.size() && value[i] >= '0' && value[i] <= '9'; ++i) if (++digits > 9) return -1; else whole = whole * 10 + (value[i] - '0');
    if (!digits) return -1;
    if (i < value.size() && value[i] == '.') {
        const auto digit = [&](size_t at) { return at < value.size() && value[at] >= '0' && value[at] <= '9' ? value[at] - '0' : 0; };
        part = digit(i + 1) * 10 + digit(i + 2);
    }
    return whole * 100 + part;
}
int64_t number(const json::Value& value) { // A number, or one in a string (Steam's cents).
    if (value.type == json::Value::Type::number) return static_cast<int64_t>(std::llround(value.numeric));
    if (value.type != json::Value::Type::string || value.text.empty() || value.text.size() > 15 || value.text.find_first_not_of("0123456789") != value.text.npos) return -1;
    return std::stoll(value.text);
}
constexpr std::wstring_view steam_art = L"https://shared.akamai.steamstatic.com/store_item_assets/";
// An asset of a Steam store item; empty when it has none.
std::wstring steamAsset(const json::Value& item, std::string_view name) {
    const auto& assets = at(item, "assets");
    auto format = text(assets, "asset_url_format");
    const auto file = text(assets, name);
    const auto slot = format.find(L"${FILENAME}");
    if (file.empty() || slot == format.npos) return {};
    auto url = std::wstring(steam_art) + format.replace(slot, 11, file);
    return https(url) ? url : std::wstring{};
}
// Sexual content for adults only (Valve's content descriptors 3 and 4).
bool adultOnly(const json::Value& item) {
    for (const auto& id : at(item, "content_descriptorids").elements) if (id.type == json::Value::Type::number && (id.numeric == 3 || id.numeric == 4)) return true;
    return false;
}
int percent(const json::Value& value) { const auto n = number(value); return n >= 1 && n <= 100 ? static_cast<int>(n) : 0; }
}

int64_t parseTime(std::string_view value) {
    // YYYY-MM-DD[T ]HH:MM:SS, the rest (fraction, Z) ignored.
    if (value.size() < 19) return 0;
    const auto number = [&](size_t from, size_t count) -> int {
        int result = 0;
        for (size_t i = from; i < from + count; ++i) { if (value[i] < '0' || value[i] > '9') return -1; result = result * 10 + (value[i] - '0'); }
        return result;
    };
    const int year = number(0, 4), month = number(5, 2), day = number(8, 2), hour = number(11, 2), minute = number(14, 2), second = number(17, 2);
    if (value[4] != '-' || value[7] != '-' || (value[10] != 'T' && value[10] != ' ') || value[13] != ':' || value[16] != ':' ||
        year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) return 0;
    return daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day)) * 86400 + hour * 3600 + minute * 60 + second;
}

std::wstring money(int64_t cents, std::string_view currency) {
    if (cents < 0) return {};
    const auto whole = std::to_wstring(cents / 100);
    const auto part = cents % 100;
    const auto fraction = std::wstring(part < 10 ? L"0" : L"") + std::to_wstring(part);
    if (currency == "PLN") return whole + L',' + fraction + L" zł";
    if (currency == "EUR") return whole + L',' + fraction + L" €";
    if (currency == "USD") return L'$' + whole + L'.' + fraction;
    if (currency == "GBP") return L'£' + whole + L'.' + fraction;
    if (currency == "BRL") return L"R$ " + whole + L',' + fraction;
    return whole + L'.' + fraction + L' ' + text_encoding::wideLenient(currency.substr(0, 3));
}

std::wstring titleKey(std::wstring_view title) {
    std::wstring key;
    for (wchar_t c : title) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
        if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c > 0x7F) key += c;
    }
    return key;
}

// Noon of the time's local day, for counting days between two times.
static std::time_t noonOf(int64_t time) {
    const std::time_t value = static_cast<std::time_t>(time);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &value) != 0) return value;
#else
    if (!localtime_r(&value, &local)) return value;
#endif
    local.tm_hour = 12; local.tm_min = local.tm_sec = 0; local.tm_isdst = -1;
    return std::mktime(&local);
}
// "12.11": the day an offer ends or begins, in local time.
std::wstring dayOf(int64_t time) {
    const std::time_t value = static_cast<std::time_t>(time);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &value) != 0) return {};
#else
    if (!localtime_r(&value, &local)) return {};
#endif
    wchar_t text[16];
    swprintf(text, std::size(text), L"%d.%02d", local.tm_mday, local.tm_mon + 1);
    return text;
}
// "kończy się dziś", "jeszcze 3 dni", "do 12.11"; empty without an end.
std::wstring untilText(int64_t ends, int64_t now) {
    if (ends <= now) return {};
    const auto days = std::lround(std::difftime(noonOf(ends), noonOf(now)) / 86400.0);
    if (days <= 0) return tr(L"kończy się dziś");
    if (days == 1) return tr(L"kończy się jutro");
    if (days <= 14) return std::wstring(tr(L"jeszcze ")) + std::to_wstring(days) + tr(L" dni");
    return std::wstring(tr(L"do ")) + dayOf(ends);
}

std::wstring withoutEdition(std::wstring_view title) {
    std::wstring text(title), lower = text;
    for (auto& c : lower) c = static_cast<wchar_t>(std::towlower(c));
    constexpr std::wstring_view last = L" edition";
    if (!lower.ends_with(last)) return text;
    for (const std::wstring_view mark : {L": ", L" - ", L" – "}) if (const auto at = lower.rfind(mark); at != lower.npos && at) return text.substr(0, at);
    // "Control Ultimate Edition": the words such an edition is called by.
    auto end = lower.size() - last.size();
    static constexpr std::wstring_view kinds[]{L" standard", L" deluxe", L" digital", L" complete", L" gold", L" ultimate", L" definitive", L" enhanced", L" special",
                                               L" premium", L" anniversary", L" goty", L" game of the year", L" legendary", L" royal", L" collector's"};
    for (bool cut = true; cut;) {
        cut = false;
        for (const auto kind : kinds) if (end > kind.size() && lower.substr(0, end).ends_with(kind)) { end -= kind.size(); cut = true; }
    }
    return end == lower.size() - last.size() ? text : text.substr(0, end);
}
void Owned::add(std::wstring_view title, const std::string& space) {
    for (auto key : {titleKey(title), titleKey(withoutEdition(title))}) if (!key.empty()) titles_.insert(std::move(key));
    if (!space.empty()) spaces_.insert(space);
}
bool Owned::has(const Offer& offer) const {
    return titles_.contains(titleKey(offer.title)) || titles_.contains(titleKey(withoutEdition(offer.title))) || (!offer.space.empty() && spaces_.contains(offer.space));
}

// Epic's own locales: "pl", "de" and "fr" without a country, the rest with one.
static std::wstring epicLocale(const Region& region) {
    return region.locale.starts_with(L"pl") || region.locale.starts_with(L"de") || region.locale.starts_with(L"fr") ? region.locale.substr(0, 2) : region.locale;
}

std::vector<Offer> parseEpic(std::string_view body, int64_t now, const Region& region) {
    std::vector<Offer> result;
    const auto document = json::parse(body, max_body);
    if (!document) return result;
    const auto& elements = at(at(at(at(*document, "data"), "Catalog"), "searchStore"), "elements");
    for (const auto& element : elements.elements) {
        Offer offer;
        offer.store = Store::epic; offer.where = L"Epic Games";
        offer.title = clean(text(element, "title"));
        // Free through a promotion only: a 0 % "discount price" window that is open now or announced.
        const auto window = [&](const json::Value& groups, bool upcoming) {
            for (const auto& group : groups.elements)
                for (const auto& promotion : at(group, "promotionalOffers").elements) {
                    const auto& setting = at(promotion, "discountSetting");
                    if (at(setting, "discountType").stringOr() != "PERCENTAGE" || at(setting, "discountPercentage").type != json::Value::Type::number ||
                        at(setting, "discountPercentage").numeric != 0) continue;
                    const auto starts = parseTime(at(promotion, "startDate").stringOr()), ends = parseTime(at(promotion, "endDate").stringOr());
                    if (!starts || !ends || ends <= now || (upcoming ? starts <= now : starts > now)) continue;
                    offer.starts = starts; offer.ends = ends;
                    return true;
                }
            return false;
        };
        const auto& promotions = at(element, "promotions");
        const bool current = window(at(promotions, "promotionalOffers"), false);
        if (!current && !window(at(promotions, "upcomingPromotionalOffers"), true)) continue;
        offer.since = offer.starts;
        if (current) offer.starts = 0;
        const auto word = [](std::string text) { return !text.empty() && text.size() <= 64 && text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == text.npos ? text : std::string{}; };
        offer.id = word(at(element, "id").stringOr()); offer.space = word(at(element, "namespace").stringOr());
        if (const auto type = at(element, "offerType").stringOr(); type == "ADD_ON" || type == "DLC") offer.kind = Kind::addon;
        offer.free = true; offer.discount = 100;
        const auto& total = at(at(element, "price"), "totalPrice");
        if (at(total, "originalPrice").type == json::Value::Type::number && at(total, "originalPrice").numeric > 0)
            offer.regular = money(static_cast<int64_t>(std::llround(at(total, "originalPrice").numeric)), at(total, "currencyCode").stringOr());
        std::wstring slug;
        for (const auto& mapping : at(at(element, "catalogNs"), "mappings").elements) if (slug.empty()) slug = text(mapping, "pageSlug");
        if (slug.empty()) slug = text(element, "productSlug");
        if (slug.empty()) slug = text(element, "urlSlug");
        if (const auto home = slug.find(L"/home"); home != slug.npos) slug.erase(home);
        if (slug.empty() || slug.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != slug.npos) offer.url = L"https://store.epicgames.com/free-games";
        else offer.url = std::wstring(L"https://store.epicgames.com/") + epicLocale(region) + L"/p/" + slug;
        for (const auto* wanted : {"OfferImageWide", "DieselStoreFrontWide", "Thumbnail"}) {
            for (const auto& image : at(element, "keyImages").elements)
                if (offer.image.empty() && at(image, "type").stringOr() == wanted && https(text(image, "url"))) offer.image = text(image, "url");
            if (!offer.image.empty()) break;
        }
        for (const auto& image : at(element, "keyImages").elements)
            if (const auto type = at(image, "type").stringOr(); offer.tall.empty() && (type == "OfferImageTall" || type == "DieselStoreFrontTall") && https(text(image, "url"))) offer.tall = text(image, "url");
        if (!offer.title.empty() && result.size() < max_offers) result.push_back(std::move(offer));
    }
    return result;
}

std::vector<Offer> parseSteam(std::string_view body) {
    std::vector<Offer> result;
    const auto document = json::parse(body, max_body);
    if (!document) return result;
    for (const auto& item : at(at(*document, "specials"), "items").elements) {
        const auto& id = at(item, "id");
        const auto& percent = at(item, "discount_percent");
        const auto& final_price = at(item, "final_price");
        if (id.type != json::Value::Type::number || id.numeric < 1 || id.numeric > 4294967295.0 || percent.type != json::Value::Type::number ||
            percent.numeric < 1 || percent.numeric > 100 || final_price.type != json::Value::Type::number) continue;
        Offer offer;
        offer.store = Store::steam; offer.where = L"Steam";
        offer.title = clean(text(item, "name"));
        offer.discount = static_cast<int>(percent.numeric);
        offer.free = final_price.numeric == 0;
        const auto currency = at(item, "currency").stringOr();
        offer.currency = currency; offer.amount = static_cast<int64_t>(std::llround(final_price.numeric));
        if (!offer.free) offer.price = money(offer.amount, currency);
        if (at(item, "original_price").type == json::Value::Type::number && at(item, "original_price").numeric > 0)
            offer.regular = money(static_cast<int64_t>(std::llround(at(item, "original_price").numeric)), currency);
        if (at(item, "discount_expiration").type == json::Value::Type::number) offer.ends = static_cast<int64_t>(at(item, "discount_expiration").numeric);
        // Type 0 is an app; 1 a package ("sub"), 2 a bundle.
        const int type = at(item, "type").intOr(0);
        offer.url = std::wstring(L"https://store.steampowered.com/") + (type == 1 ? L"sub/" : type == 2 ? L"bundle/" : L"app/") + std::to_wstring(static_cast<uint32_t>(id.numeric));
        for (const auto* wanted : {"large_capsule_image", "header_image"})
            if (offer.image.empty() && https(text(item, wanted))) offer.image = text(item, wanted);
        if (!offer.title.empty() && result.size() < max_offers) result.push_back(std::move(offer));
    }
    return result;
}

std::vector<Offer> parseGog(std::string_view body) {
    std::vector<Offer> result;
    const auto document = json::parse(body, max_body);
    if (!document) return result;
    for (const auto& product : at(*document, "products").elements) {
        const auto& price = at(product, "price");
        auto percent = text(price, "discount"); // "-75%"
        std::erase_if(percent, [](wchar_t c) { return c < L'0' || c > L'9'; });
        Offer offer;
        offer.store = Store::gog; offer.where = L"GOG";
        offer.title = clean(text(product, "title"));
        offer.url = text(product, "storeLink");
        offer.discount = percent.empty() || percent.size() > 3 ? 0 : std::min(100, std::stoi(percent));
        offer.price = clean(text(price, "final")); offer.regular = clean(text(price, "base"));
        const auto amount = at(at(price, "finalMoney"), "amount").stringOr();
        offer.free = !amount.empty() && amount.find_first_not_of("0.") == amount.npos;
        if (offer.free) { offer.discount = 100; offer.price.clear(); }
        if (https(text(product, "coverHorizontal"))) offer.image = text(product, "coverHorizontal");
        if (https(text(product, "galaxyBackgroundImage"))) offer.hero = text(product, "galaxyBackgroundImage");
        offer.amount = cents(amount); offer.currency = at(at(price, "finalMoney"), "currency").stringOr();
        if (const auto score = number(at(product, "reviewsRating")); score > 0 && score <= 50 && number(at(product, "reviewsCount")) >= 10) offer.rating = static_cast<int>(score * 2);
        if (offer.title.empty() || offer.discount < 1 || !offer.url.starts_with(L"https://www.gog.com/") || !https(offer.url)) continue;
        if (result.size() < max_offers) result.push_back(std::move(offer));
    }
    return result;
}

std::vector<Offer> parseGamerPower(std::string_view body, int64_t now) {
    std::vector<Offer> result;
    const auto document = json::parse(body, max_body);
    if (!document || document->type != json::Value::Type::array) return result;
    for (const auto& item : document->elements) {
        const auto type = at(item, "type").stringOr();
        if (at(item, "status").stringOr("Active") != "Active") continue;
        Offer offer;
        offer.kind = type == "Game" || type == "Early Access" ? Kind::game : Kind::addon;
        offer.free = true; offer.discount = 100;
        offer.title = clean(text(item, "title"));
        // "Flotsam (Epic Games) Giveaway", "Dwarven Realms (Steam) Key Giveaway": the game's own name.
        for (const std::wstring_view suffix : {L" Key Giveaway", L" Giveaway"})
            if (offer.title.ends_with(suffix)) offer.title.erase(offer.title.size() - suffix.size());
        if (offer.title.ends_with(L")")) if (const auto open = offer.title.rfind(L" ("); open != offer.title.npos && open > 0) offer.title.erase(open);
        offer.where = clean(text(item, "platforms"));
        if (offer.where.starts_with(L"PC, ")) offer.where.erase(0, 4);
        if (offer.where == L"PC") offer.where.clear();
        const auto lower = titleKey(offer.where);
        offer.store = lower.find(L"epic") != lower.npos ? Store::epic : lower.find(L"steam") != lower.npos ? Store::steam : lower.find(L"gog") != lower.npos ? Store::gog : lower.find(L"itchio") != lower.npos ? Store::itch : Store::other;
        offer.where += (offer.where.empty() ? L"" : L" · ") + std::wstring(L"GamerPower");
        offer.url = text(item, "open_giveaway_url");
        offer.image = https(text(item, "image")) ? text(item, "image") : std::wstring{};
        offer.regular = clean(text(item, "worth"));
        if (offer.regular == L"N/A") offer.regular.clear();
        offer.ends = parseTime(at(item, "end_date").stringOr());
        if (offer.title.empty() || !offer.url.starts_with(L"https://www.gamerpower.com/") || !https(offer.url) || (offer.ends && offer.ends <= now)) continue;
        if (result.size() < max_offers) result.push_back(std::move(offer));
    }
    return result;
}

std::vector<Offer> parseSteamQuery(std::string_view body, int64_t now) {
    std::vector<Offer> result;
    const auto document = json::parse(body, max_body);
    if (!document) return result;
    for (const auto& item : at(at(*document, "response"), "store_items").elements) {
        const auto& option = at(item, "best_purchase_option");
        const auto app = number(at(item, "appid")), amount = number(at(option, "final_price_in_cents"));
        const int off = percent(at(option, "discount_pct"));
        if (app < 1 || app > 4294967295ll || amount < 0 || !off || adultOnly(item)) continue;
        Offer offer;
        offer.store = Store::steam; offer.where = L"Steam";
        offer.title = clean(text(item, "name"));
        offer.url = L"https://store.steampowered.com/app/" + std::to_wstring(app);
        offer.steam_app = static_cast<uint32_t>(app);
        offer.discount = off; offer.free = amount == 0; offer.amount = amount;
        if (!offer.free) offer.price = clean(text(option, "formatted_final_price"));
        offer.regular = clean(text(option, "formatted_original_price"));
        for (const auto& discount : at(option, "active_discounts").elements)
            if (const auto end = number(at(discount, "discount_end_date")); end > now && (!offer.ends || end < offer.ends)) offer.ends = end;
        offer.rating = percent(at(at(at(item, "reviews"), "summary_filtered"), "percent_positive"));
        offer.image = steamAsset(item, "main_capsule");
        if (offer.image.empty()) offer.image = steamAsset(item, "header");
        offer.hero = steamAsset(item, "main_capsule_2x");
        if (!offer.title.empty() && result.size() < max_offers) result.push_back(std::move(offer));
    }
    return result;
}

std::vector<Offer> parseCheapShark(std::string_view body) {
    struct Shop { std::string_view id; const wchar_t* name; };
    // Steam's and GOG's own pages are read directly, with the player's prices.
    static constexpr Shop known[]{{"2", L"GamersGate"}, {"3", L"Green Man Gaming"}, {"11", L"Humble Store"}, {"13", L"Ubisoft Store"}, {"15", L"Fanatical"}, {"21", L"WinGameStore"},
                                  {"23", L"GameBillet"}, {"25", L"Epic Games"}, {"27", L"Gamesplanet"}, {"30", L"IndieGala"}};
    std::vector<Offer> result;
    const auto document = json::parse(body, max_body);
    if (!document || document->type != json::Value::Type::array) return result;
    for (const auto& item : document->elements) {
        const auto store = at(item, "storeID").stringOr(), deal = at(item, "dealID").stringOr();
        const auto shop = std::find_if(std::begin(known), std::end(known), [&](const Shop& one) { return one.id == store; });
        const auto amount = cents(at(item, "salePrice").stringOr()), regular = cents(at(item, "normalPrice").stringOr());
        if (shop == std::end(known) || amount < 0 || regular <= amount || deal.empty() || deal.size() > 200 ||
            deal.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789%-_.~+=/") != deal.npos) continue;
        Offer offer;
        offer.store = store == "25" ? Store::epic : Store::other; offer.where = shop->name;
        offer.title = clean(text(item, "title"));
        while (offer.title.starts_with(L"- ")) offer.title.erase(0, 2);
        offer.url = L"https://www.cheapshark.com/redirect?dealID=" + text_encoding::wideLenient(deal);
        offer.amount = amount; offer.currency = "USD"; offer.free = amount == 0;
        offer.discount = offer.free ? 100 : std::clamp(static_cast<int>(100 - amount * 100 / regular), 1, 99);
        if (!offer.free) offer.price = money(amount, "USD");
        offer.regular = money(regular, "USD");
        offer.rating = percent(at(item, "steamRatingPercent"));
        if (const auto app = number(at(item, "steamAppID")); app > 0 && app <= 4294967295ll) offer.steam_app = static_cast<uint32_t>(app);
        if (https(text(item, "thumb"))) offer.image = text(item, "thumb");
        if (!offer.title.empty() && result.size() < max_offers) result.push_back(std::move(offer));
    }
    return result;
}

std::vector<Offer> parseItch(std::string_view body, int64_t now) {
    std::vector<Offer> result;
    if (body.size() > max_body) return result;
    const auto field = [](std::string_view item, const std::string& tag) {
        const auto open = item.find('<' + tag + '>');
        if (open == item.npos) return std::string{};
        const auto from = open + tag.size() + 2, end = item.find("</" + tag + '>', from);
        std::string value(end == item.npos ? std::string_view{} : item.substr(from, end - from)), out;
        static constexpr std::pair<std::string_view, char> entities[]{{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&#39;", '\''}, {"&#039;", '\''}, {"&apos;", '\''}};
        for (size_t i = 0; i < value.size();) {
            const auto entity = std::find_if(std::begin(entities), std::end(entities), [&](const auto& one) { return value.compare(i, one.first.size(), one.first) == 0; });
            if (entity == std::end(entities)) out += value[i++]; else { out += entity->second; i += entity->first.size(); }
        }
        return out;
    };
    for (size_t at = body.find("<item>"); at != body.npos; at = body.find("<item>", at + 6)) {
        const auto end = body.find("</item>", at);
        if (end == body.npos || result.size() >= max_offers) break;
        const auto item = body.substr(at, end - at);
        Offer offer;
        offer.store = Store::itch; offer.where = L"itch.io";
        offer.title = clean(text_encoding::wideLenient(field(item, "plainTitle")));
        offer.url = text_encoding::wideLenient(field(item, "link"));
        offer.image = text_encoding::wideLenient(field(item, "imageurl"));
        if (!https(offer.image)) offer.image.clear();
        const auto host = offer.url.find(L'/', 8);
        if (offer.title.empty() || !https(offer.url) || host == offer.url.npos || !std::wstring_view(offer.url).substr(0, host).ends_with(L".itch.io")) continue;
        offer.amount = cents(field(item, "price")); offer.currency = field(item, "currency");
        if (offer.amount < 0) continue;
        const auto off = cents(field(item, "discountpercent")) / 100;
        const auto regular = cents(field(item, "fullPrice"));
        if (offer.amount == 0 && off < 100) { // Pay what you want: its "sale" changes nothing.
             offer.kind = Kind::online; offer.free = true; offer.discount = 0; }
        else if (off < 1 || off > 100) continue;
        else {
            offer.discount = static_cast<int>(off); offer.free = offer.amount == 0;
            if (!offer.free) offer.price = money(offer.amount, offer.currency);
            if (regular > 0) offer.regular = money(regular, offer.currency);
            // "Tue, 05 Jan 2027 18:00:00 GMT"
            const auto ends = field(item, "saleends");
            static constexpr std::string_view months = "JanFebMarAprMayJunJulAugSepOctNovDec";
            if (ends.size() >= 25) if (const auto month = months.find(std::string_view(ends).substr(8, 3)); month != months.npos && month % 3 == 0) {
                const auto two = std::to_string(month / 3 + 1);
                offer.ends = parseTime(ends.substr(12, 4) + '-' + (two.size() < 2 ? "0" : "") + two + '-' + ends.substr(5, 2) + ' ' + ends.substr(17, 8));
            }
            if (offer.ends && offer.ends <= now) continue;
        }
        result.push_back(std::move(offer));
    }
    return result;
}

std::vector<Offer> parseFreeToGame(std::string_view body) {
    std::vector<Offer> result;
    const auto document = json::parse(body, max_body);
    if (!document || document->type != json::Value::Type::array) return result;
    for (const auto& item : document->elements) {
        Offer offer;
        offer.kind = Kind::online; offer.free = true; offer.amount = 0;
        offer.title = clean(text(item, "title"));
        offer.url = text(item, "game_url");
        offer.where = L"FreeToGame";
        if (const auto genre = clean(text(item, "genre")); !genre.empty()) offer.where = genre + L" · FreeToGame";
        if (https(text(item, "thumbnail"))) offer.image = text(item, "thumbnail");
        if (offer.title.empty() || !offer.url.starts_with(L"https://www.freetogame.com/") || !https(offer.url)) continue;
        if (result.size() < 60) result.push_back(std::move(offer));
    }
    return result;
}

Feed combine(Sources sources, int64_t now) {
    Feed feed;
    std::set<std::wstring> seen;
    const auto add = [&](std::vector<Offer>& into, Offer offer) {
        if (!seen.insert(titleKey(offer.title) + (offer.starts > now ? L"/soon" : L"")).second) return;
        into.push_back(std::move(offer));
    };
    // The stores' own listings first: a giveaway the aggregator repeats is the same game.
    for (auto& offer : sources.epic) add(offer.starts > now ? feed.free_soon : offer.kind == Kind::addon ? feed.addons : feed.free_now, std::move(offer));
    for (auto* list : {&sources.steam, &sources.gog, &sources.shops, &sources.itch}) {
        for (auto& offer : *list) if (offer.free && offer.kind == Kind::game) add(feed.free_now, offer);
    }
    for (auto& offer : sources.giveaways) add(offer.kind == Kind::addon ? feed.addons : feed.free_now, std::move(offer));
    // Ending soonest first; those without an end date keep their order after them.
    std::stable_sort(feed.free_now.begin(), feed.free_now.end(), [](const Offer& a, const Offer& b) { return (a.ends ? a.ends : INT64_MAX) < (b.ends ? b.ends : INT64_MAX); });
    std::stable_sort(feed.free_soon.begin(), feed.free_soon.end(), [](const Offer& a, const Offer& b) { return a.starts < b.starts; });
    // Always free: the online games and itch.io's in turn.
    {
        std::vector<Offer> pages;
        for (auto& offer : sources.itch) if (offer.kind == Kind::online) pages.push_back(offer);
        for (size_t i = 0; i < std::max(sources.online.size(), pages.size()); ++i) {
            if (i < sources.online.size()) add(feed.online, std::move(sources.online[i]));
            if (i < pages.size()) add(feed.online, std::move(pages[i]));
        }
    }
    // Discounts: the stores in turn, each in its own order; one game once, where it is cheapest
    // (prices of two currencies are compared by their discounts).
    std::map<std::wstring, size_t> placed;
    size_t longest = 0;
    for (auto* list : {&sources.steam, &sources.gog, &sources.shops, &sources.itch}) {
        std::erase_if(*list, [](const Offer& offer) { return offer.free; });
        longest = std::max(longest, list->size());
    }
    for (size_t i = 0; i < longest; ++i) for (auto* list : {&sources.steam, &sources.gog, &sources.shops, &sources.itch}) {
        if (i >= list->size()) continue;
        auto& offer = (*list)[i];
        const auto [found, fresh] = placed.emplace(titleKey(offer.title), feed.deals.size());
        if (fresh) { feed.deals.push_back(std::move(offer)); continue; }
        auto& shown = feed.deals[found->second];
        if (!shown.currency.empty() && shown.currency == offer.currency ? offer.amount < shown.amount : offer.discount > shown.discount) {
            if (!offer.rating) offer.rating = shown.rating;
            shown = std::move(offer);
        }
    }
    return feed;
}

std::wstring shopName(const Offer& offer) {
    switch (offer.store) {
    case Store::epic: return L"Epic Games";
    case Store::steam: return L"Steam";
    case Store::gog: return L"GOG";
    case Store::itch: return L"itch.io";
    case Store::other: break;
    }
    const auto dot = offer.where.rfind(L" · ");
    return dot == offer.where.npos ? offer.where : offer.where.substr(dot + 3); // An aggregator's own name.
}

std::vector<std::pair<std::wstring, size_t>> shops(const Feed& feed) {
    std::map<std::wstring, size_t> counts;
    for (const auto* list : {&feed.free_now, &feed.free_soon, &feed.deals, &feed.addons, &feed.online}) for (const auto& offer : *list) ++counts[shopName(offer)];
    std::vector<std::pair<std::wstring, size_t>> result(counts.begin(), counts.end());
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    return result;
}

int64_t priceLimit(std::string_view currency, int level) {
    struct Limits { std::string_view currency; int64_t low, middle, high; };
    static constexpr Limits table[]{{"PLN", 20, 50, 100}, {"USD", 5, 12, 25}, {"EUR", 5, 12, 25}, {"GBP", 5, 12, 25}, {"CHF", 5, 12, 25}, {"CAD", 7, 17, 35}, {"AUD", 7, 17, 35},
                                    {"BRL", 25, 60, 120}, {"CZK", 120, 300, 600}, {"SEK", 50, 125, 250}, {"NOK", 50, 125, 250}, {"DKK", 35, 90, 180}, {"MXN", 100, 240, 480}, {"JPY", 750, 1800, 3700}};
    if (level < 1 || level > 3) return 0;
    for (const auto& one : table) if (one.currency == currency) return 100 * (level == 1 ? one.low : level == 2 ? one.middle : one.high);
    return 0;
}

std::vector<const Offer*> select(const Feed& feed, const Filter& filter, const std::set<std::wstring>& owned, int64_t now) {
    std::vector<std::wstring> words;
    for (size_t from = 0; from < filter.query.size();) {
        const auto end = std::min(filter.query.find(L' ', from), filter.query.size());
        if (auto word = titleKey(std::wstring_view(filter.query).substr(from, end - from)); !word.empty()) words.push_back(std::move(word));
        from = end + 1;
    }
    std::vector<const Offer*> result;
    const auto take = [&](const std::vector<Offer>& list) {
        for (const auto& offer : list) {
            if (!filter.shop.empty() && shopName(offer) != filter.shop) continue;
            if (filter.level) { // A price is asked about: only what has one, and what costs nothing.
                const auto limit = priceLimit(offer.currency, filter.level);
                if (!offer.free && (offer.amount < 0 || !limit || offer.amount > limit)) continue;
            }
            if (offer.discount < filter.discount) continue;
            const auto key = titleKey(offer.title);
            if (filter.hide_owned && owned.contains(key)) continue;
            if (!words.empty()) {
                const auto text = key + titleKey(offer.where);
                if (!std::all_of(words.begin(), words.end(), [&](const auto& word) { return text.find(word) != text.npos; })) continue;
            }
            result.push_back(&offer);
        }
    };
    const bool all = filter.show == Show::all;
    if (all || filter.show == Show::free) { take(feed.free_now); take(feed.free_soon); }
    if (all || filter.show == Show::deals) take(feed.deals);
    if (all || filter.show == Show::addons) take(feed.addons);
    if (all || filter.show == Show::online) take(feed.online);
    const auto order = [&](auto key) { std::stable_sort(result.begin(), result.end(), [&](const Offer* a, const Offer* b) { return key(*a) < key(*b); }); };
    switch (filter.sort) {
    case Sort::popular: break;
    case Sort::discount: order([](const Offer& offer) { return -offer.discount; }); break;
    case Sort::price: { // Of several currencies: in steps of each one's own low limit.
        order([](const Offer& offer) {
            if (offer.free) return 0.0;
            const auto unit = priceLimit(offer.currency, 1);
            return offer.amount < 0 || !unit ? 1e12 : static_cast<double>(offer.amount) / static_cast<double>(unit);
        });
        break;
    }
    case Sort::ending: order([&](const Offer& offer) { return offer.starts > now || !offer.ends ? INT64_MAX : offer.ends; }); break;
    case Sort::rating: order([](const Offer& offer) { return -offer.rating; }); break;
    case Sort::name: order([](const Offer& offer) { return titleKey(offer.title); }); break;
    }
    return result;
}

namespace {
bool code(std::string_view value, size_t length) {
    return value.size() == length && std::all_of(value.begin(), value.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}
// A source's body: the cached one while fresh, else the network's (kept), else the stale copy.
std::string body(const std::filesystem::path& cache, const wchar_t* name, const std::wstring& url, bool refresh, int64_t now, const Get& get, bool feed = false) {
    const auto file = cache / (std::wstring(name) + L".json"), stamp = cache / (std::wstring(name) + L".time");
    const auto cached = file_io::readText(file, max_body);
    int64_t fetched = 0;
    try { fetched = std::stoll(file_io::readText(stamp, 32)); } catch (...) {}
    if (!refresh && !cached.empty() && fetched <= now && now - fetched < cache_seconds) return cached;
    const auto reply = get ? get(url) : httpGet(url, feed ? L"Accept: application/rss+xml, application/xml\r\n" : L"Accept: application/json\r\n", max_body);
    const std::string_view received(reinterpret_cast<const char*>(reply.body.data()), reply.body.size());
    if (reply.status == 200 && !reply.body.empty() && !reply.truncated && (feed ? received.find("<rss") != received.npos : json::parse(received, max_body).has_value())) {
        std::error_code ec;
        std::filesystem::create_directories(cache, ec);
        const std::string fresh(reply.body.begin(), reply.body.end());
        if (atomic_file::write(file, fresh)) atomic_file::write(stamp, std::to_string(now));
        return fresh;
    }
    return cached;
}
}

Region systemRegion(std::wstring steam_language, std::wstring ui_locale) {
    Region region;
    region.steam_language = std::move(steam_language);
    region.locale = std::move(ui_locale);
#ifdef _WIN32
    wchar_t country[16]{}, currency[16]{};
    if (GetUserDefaultGeoName(country, static_cast<int>(std::size(country))) > 0) region.country = text_encoding::utf8Lenient(country);
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SINTLSYMBOL, currency, static_cast<int>(std::size(currency))) > 0) region.currency = text_encoding::utf8Lenient(currency);
#else
    // "pl_PL.UTF-8": the country after the underscore; its currency from a short table (else the euro).
    std::string locale;
    for (const char* name : {"LC_ALL", "LC_MONETARY", "LANG"}) if (const char* value = std::getenv(name); value && *value && locale.empty()) locale = value;
    if (const auto under = locale.find('_'); under != locale.npos && locale.size() >= under + 3) region.country = locale.substr(under + 1, 2);
    struct Money { const char* country; const char* currency; };
    static constexpr Money table[] = {{"US", "USD"}, {"PL", "PLN"}, {"GB", "GBP"}, {"BR", "BRL"}, {"CA", "CAD"}, {"AU", "AUD"}, {"CH", "CHF"},
                                      {"SE", "SEK"}, {"NO", "NOK"}, {"DK", "DKK"}, {"CZ", "CZK"}, {"JP", "JPY"}, {"MX", "MXN"}};
    region.currency = "EUR";
    for (const auto& entry : table) if (region.country == entry.country) region.currency = entry.currency;
#endif
    if (!code(region.country, 2)) region.country = "US";
    if (!code(region.currency, 3)) region.currency = "USD";
    return region;
}

std::wstring tilePicture(std::wstring url, bool large) {
    if (url.find(L'?') != url.npos) return url;
    if (url.starts_with(L"https://cdn1.epicgames.com/") || url.starts_with(L"https://cdn2.epicgames.com/")) return url + (large ? L"?h=720&resize=1&w=1280" : L"?h=360&resize=1&w=640");
    constexpr std::wstring_view gog = L"https://images.gog-statics.com/";
    if (url.starts_with(gog) && url.size() > gog.size() + 8 && url.find(L'_', gog.size()) == url.npos)
        if (const auto dot = url.rfind(L'.'); dot != url.npos && dot > gog.size()) return url.substr(0, dot) + (large ? L"_1600.jpg" : L"_product_tile_extended_432x243.jpg");
    return url;
}

static std::wstring epicUrl(const Region& region) {
    const auto country = text_encoding::wideLenient(code(region.country, 2) ? region.country : "US");
    return L"https://store-site-backend-static.ak.epicgames.com/freeGamesPromotions?locale=" + epicLocale(region) + L"&country=" + country + L"&allowCountries=" + country;
}
std::optional<std::vector<Offer>> loadEpic(const std::filesystem::path& cache, const Region& region, bool refresh, int64_t now, const Get& get) {
    const auto answer = body(cache, L"epic", epicUrl(region), refresh, now, get);
    if (answer.empty()) return {};
    return parseEpic(answer, now, region);
}

Feed load(const std::filesystem::path& cache, const Region& region, bool refresh, int64_t now, const Get& get) {
    const auto country = text_encoding::wideLenient(code(region.country, 2) ? region.country : "US");
    const auto currency = text_encoding::wideLenient(code(region.currency, 3) ? region.currency : "USD");
    const auto& steam_language = region.steam_language;
    const std::string context = "\"context\":{\"language\":\"" + text_encoding::utf8Lenient(steam_language) + "\",\"country_code\":\"" + text_encoding::utf8Lenient(country) + "\",\"steam_realm\":1}";
    const auto ask = [&](const wchar_t* name, std::wstring url, bool feed = false) {
        return std::async(get ? std::launch::deferred : std::launch::async, [&cache, &get, name, url = std::move(url), refresh, now, feed] { return body(cache, name, url, refresh, now, get, feed); });
    };
    auto epic = ask(L"epic", epicUrl(region));
    auto best = ask(L"steam-query", L"https://api.steampowered.com/IStoreQueryService/Query/v1/?input_json=" + url_encoding::component(
        "{\"query\":{\"start\":0,\"count\":100,\"sort\":10,\"filters\":{\"type_filters\":{\"include_games\":true},\"price_filters\":{\"exclude_free_items\":true,\"min_discount_percent\":20}}}," +
        context + ",\"data_request\":{\"include_assets\":true,\"include_reviews\":true}}"));
    auto special = ask(L"steam", L"https://store.steampowered.com/api/featuredcategories?cc=" + country + L"&l=" + steam_language);
    auto gog = ask(L"gog", L"https://catalog.gog.com/v1/catalog?limit=48&order=desc:trending&discounted=eq:true&productType=in:game,pack&countryCode=" +
                               country + L"&locale=" + region.locale + L"&currencyCode=" + currency);
    auto giveaways = ask(L"gamerpower-all", L"https://www.gamerpower.com/api/giveaways?platform=pc&sort-by=popularity");
    auto shops = ask(L"cheapshark", L"https://www.cheapshark.com/api/1.0/deals?pageSize=60&onSale=1&sortBy=DealRating&storeID=2,3,11,13,15,21,23,25,27,30");
    auto sale = ask(L"itch-sale", L"https://itch.io/games/on-sale.xml", true);
    auto open = ask(L"itch-free", L"https://itch.io/games/free/platform-windows.xml", true);
    auto online = ask(L"freetogame", L"https://www.freetogame.com/api/games?platform=pc&sort-by=popularity");

    bool any = false;
    const auto answer = [&](std::future<std::string>& source) { auto text = source.get(); any |= !text.empty(); return text; };
    Sources sources;
    sources.epic = parseEpic(answer(epic), now, region);
    sources.steam = parseSteamQuery(answer(best), now);
    { // Steam's own picks the best sellers do not have.
        std::set<std::wstring> known;
        for (auto& offer : sources.steam) { offer.currency = text_encoding::utf8Lenient(currency); known.insert(offer.url); }
        for (auto& offer : parseSteam(answer(special))) if (known.insert(offer.url).second) sources.steam.push_back(std::move(offer));
    }
    sources.gog = parseGog(answer(gog));
    sources.giveaways = parseGamerPower(answer(giveaways), now);
    sources.shops = parseCheapShark(answer(shops));
    sources.itch = parseItch(answer(sale), now);
    for (auto& offer : parseItch(answer(open), now)) if (offer.kind == Kind::online) sources.itch.push_back(std::move(offer));
    sources.online = parseFreeToGame(answer(online));

    // CheapShark has thumbnails only: Steam's art for the games it names.
    std::string ids;
    for (const auto& offer : sources.shops) if (offer.steam_app) ids += (ids.empty() ? "" : ",") + ("{\"appid\":" + std::to_string(offer.steam_app)) + "}";
    if (!ids.empty()) {
        const auto art = json::parse(body(cache, L"steam-items", L"https://api.steampowered.com/IStoreBrowseService/GetItems/v1/?input_json=" +
                                          url_encoding::component("{\"ids\":[" + ids + "]," + context + ",\"data_request\":{\"include_assets\":true}}"), refresh, now, get), max_body);
        if (art) for (const auto& item : at(at(*art, "response"), "store_items").elements) for (auto& offer : sources.shops) {
            if (!offer.steam_app || number(at(item, "appid")) != offer.steam_app) continue;
            if (adultOnly(item)) { offer.title.clear(); continue; }
            if (auto image = steamAsset(item, "main_capsule"); !image.empty()) offer.image = std::move(image);
            offer.hero = steamAsset(item, "main_capsule_2x");
        }
        std::erase_if(sources.shops, [](const Offer& offer) { return offer.title.empty(); });
    }
    auto feed = combine(std::move(sources), now);
    feed.unavailable = !any;
    return feed;
}
}
