#include "glance.hpp"
#include "json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/text_encoding.hpp"
#include "../artwork/image_codec.hpp"
#include "../artwork/image_compact.hpp"
#ifdef _WIN32
#include <Windows.h>
#include <winhttp.h>
#include <objbase.h>
#include <xmllite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#else
#include <curl/curl.h>
#include <expat.h>
#endif
#include <algorithm>
#include <cmath>
#include <fstream>
#include <unordered_set>
#include <sstream>
#include <chrono>

namespace glance {
namespace {
constexpr size_t max_feed = 1024 * 1024, max_image = 8 * 1024 * 1024;
std::wstring host(std::wstring_view url) {
    if (!url.starts_with(L"https://") || url.size() > 4096 || url.find_first_of(L"\r\n\t \\") != url.npos) return {};
#ifdef _WIN32
    const std::wstring copy(url);
    URL_COMPONENTS parts{sizeof(parts)};
    parts.dwHostNameLength = parts.dwUserNameLength = parts.dwPasswordLength = 1;
    if (!WinHttpCrackUrl(copy.c_str(), static_cast<DWORD>(copy.size()), 0, &parts) || parts.nPort != 443 ||
        parts.dwUserNameLength || parts.dwPasswordLength) return {};
    std::wstring result(parts.lpszHostName, parts.dwHostNameLength);
#else
    // libcurl's parser, with WinHttpCrackUrl's rules: port 443, no user name or password.
    struct Url { CURLU* handle = curl_url(); ~Url() { curl_url_cleanup(handle); } } parts;
    const auto part = [&](CURLUPart which, unsigned flags) -> std::optional<std::string> {
        char* value = nullptr;
        if (curl_url_get(parts.handle, which, &value, flags) != CURLUE_OK || !value) return std::nullopt;
        std::string text(value); curl_free(value); return text;
    };
    if (!parts.handle || curl_url_set(parts.handle, CURLUPART_URL, text_encoding::utf8(url).c_str(), 0) != CURLUE_OK ||
        part(CURLUPART_PORT, CURLU_DEFAULT_PORT) != "443" || part(CURLUPART_USER, 0) || part(CURLUPART_PASSWORD, 0)) return {};
    std::wstring result = text_encoding::wideLenient(part(CURLUPART_HOST, 0).value_or(""));
#endif
    std::transform(result.begin(), result.end(), result.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return result;
}
std::string read(const std::filesystem::path& file, size_t limit) {
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > limit) return {};
    std::string bytes(static_cast<size_t>(size), '\0');
    std::ifstream input(file, std::ios::binary);
    if (!input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) return {};
    return bytes;
}
std::wstring clean(std::wstring value, size_t limit = 240) {
    for (auto& c : value) if (c < 32) c = L' ';
    const auto start = value.find_first_not_of(L" \t\r\n");
    if (start == value.npos) return {};
    value = value.substr(start, value.find_last_not_of(L" \t\r\n") - start + 1);
    if (value.size() > limit) value.resize(limit);
    return value;
}
std::wstring field(const json::Value& value, const char* key) {
    const auto* found = value.get(key);
    return found ? text_encoding::wide(found->stringOr()) : L"";
}
bool fresh(const std::filesystem::path& file) {
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(file, error);
    if (error) return false;
    const auto age = std::filesystem::file_time_type::clock::now() - modified;
    return age >= decltype(age)::zero() && age < std::chrono::minutes(30);
}
bool steamNewsUrl(std::wstring_view url) {
    const auto h = host(url);
    return h == L"store.steampowered.com" || h == L"steamcommunity.com" ||
        (h == L"steamstore-a.akamaihd.net" && url.starts_with(L"https://steamstore-a.akamaihd.net/news/externalpost/"));
}
std::wstring attribute(std::wstring_view tag, std::wstring_view key) {
    size_t at = 0;
    while ((at = tag.find(key,at)) != tag.npos) {
        const size_t begin = at; at += key.size();
        if (begin && !iswspace(tag[begin-1])) continue;
        size_t eq = tag.find_first_not_of(L" \t\r\n",at);
        if (eq == tag.npos || tag[eq] != L'=') continue;
        size_t start = tag.find_first_not_of(L" \t\r\n",eq+1);
        if (start == tag.npos) return {};
        const auto quote = tag[start];
        if (quote != L'\'' && quote != L'"') continue;
        const auto end = tag.find(quote,start+1);
        if (end != tag.npos) return std::wstring(tag.substr(start+1,end-start-1));
    }
    return {};
}
std::wstring articleImage(std::wstring contents) {
    // Steam exports both [img]URL[/img] and [img src="..."][/img], plus HTML in older posts.
    for (size_t at = 0; at < contents.size();) {
        const auto bb = contents.find(L"[img",at), html = contents.find(L"<img",at);
        const auto begin = std::min(bb,html);
        if (begin == contents.npos) break;
        const bool bracket = begin == bb;
        const auto end = contents.find(bracket ? L']' : L'>',begin+4);
        if (end == contents.npos) break;
        std::wstring image;
        if (end-begin < 4096) image = attribute(std::wstring_view(contents).substr(begin+4,end-begin-4),L"src");
        if (bracket && image.empty()) {
            const auto close = contents.find(L"[/img]",end+1);
            if (close != contents.npos && close-end < 4096) image = clean(contents.substr(end+1,close-end-1),4096);
        }
        for (const auto* token : {L"{STEAM_CLAN_IMAGE}",L"{STEAM_CLAN_LOC_IMAGE}"})
            if (image.starts_with(token)) image.replace(0,wcslen(token),L"https://clan.akamai.steamstatic.com/images");
        for (size_t p = 0; (p = image.find(L"&amp;",p)) != image.npos;) image.replace(p,5,L"&");
        if (imageUrl(image)) return image;
        at = end+1;
    }
    return {};
}
bool validImage(std::span<const uint8_t> bytes) {
    if (bytes.empty() || bytes.size() > max_image) return false;
    return image_codec::decode(bytes,[](const image_codec::Info& info) -> std::optional<image_codec::Size> {
        if (info.width>16384 || info.height>16384 || uint64_t(info.width)*info.height>16*1024*1024) return {};
        const double scale = std::min(1.0,320.0/std::max(info.width,info.height));
        return image_codec::Size{std::max<uint32_t>(1,static_cast<uint32_t>(info.width*scale)),std::max<uint32_t>(1,static_cast<uint32_t>(info.height*scale))};
    }).has_value();
}
std::string metadata(const std::filesystem::path& file, const std::wstring& url, const Get& get,
                     ImageSession* session, const std::function<bool(const json::Value&)>& valid, bool refresh = false, bool* stale = nullptr) {
    if (session) if (const auto found = session->metadata.find(url); found != session->metadata.end()) return found->second;
    auto saved = read(file,max_feed);
    const auto accepted = [&](std::string_view bytes) { const auto root = json::parse(bytes,max_feed); return root && valid(*root); };
    if (!accepted(saved)) saved.clear();
    if (refresh || saved.empty() || !fresh(file)) {
        HttpBudget request(2500);
        const auto response = get(url,L"",max_feed);
        const std::string bytes(response.body.begin(),response.body.end());
        if (response.status == 200 && accepted(bytes)) {
            saved = bytes;
            if (!httpCancelled()) atomic_file::write(file,saved);
        } else if (stale) *stale=true;
    }
    if (session) session->metadata[url] = saved; // Failed optional metadata is tried once per pass/app.
    return saved;
}
}
namespace {
constexpr auto eurogamer_images = L"assetsio.gnwcdn.com";
constexpr Outlet polish[] = {
    {"eurogamer", L"Eurogamer.pl", L"https://www.eurogamer.pl/feed/news", L"www.eurogamer.pl", eurogamer_images},
    {"gryonline", L"GRYOnline.pl", L"https://www.gry-online.pl/rss/news.xml", L"www.gry-online.pl", L"www.gry-online.pl"},
    {"cdaction", L"CD-Action", L"https://cdaction.pl/feed", L"cdaction.pl", L"cdaction.pl"},
    {articles.data(), L"Eurogamer.pl", L"https://www.eurogamer.pl/feed/features", L"www.eurogamer.pl", eurogamer_images},
};
constexpr Outlet english_ones[] = {
    {"eurogamer", L"Eurogamer", L"https://www.eurogamer.net/feed/news", L"www.eurogamer.net", eurogamer_images},
    {"pcgamer", L"PC Gamer", L"https://www.pcgamer.com/rss/", L"www.pcgamer.com", L"cdn.mos.cms.futurecdn.net"},
    {"rps", L"Rock Paper Shotgun", L"https://www.rockpapershotgun.com/feed/news", L"www.rockpapershotgun.com", eurogamer_images},
    {"ign", L"IGN", L"https://feeds.feedburner.com/ign/games-all", L"www.ign.com", L"assets-prd.ignimgs.com"},
#ifdef __linux__
    {"gol", L"GamingOnLinux", L"https://www.gamingonlinux.com/article_rss.php", L"www.gamingonlinux.com", L"www.gamingonlinux.com"},
#endif
    {articles.data(), L"Eurogamer", L"https://www.eurogamer.net/feed/features", L"www.eurogamer.net", eurogamer_images},
};
constexpr Outlet german[] = {
    {"eurogamer", L"Eurogamer.de", L"https://www.eurogamer.de/feed/news", L"www.eurogamer.de", eurogamer_images},
    {"4p", L"4P", L"https://www.4p.de/feed", L"www.4p.de", L"www.4p.de"},
    {"pcgames", L"PC Games", L"https://www.pcgames.de/feed.cfm?menu_alias=home", L"www.pcgames.de", L"www.pcgames.de"},
    {articles.data(), L"Eurogamer.de", L"https://www.eurogamer.de/feed/features", L"www.eurogamer.de", eurogamer_images},
};
constexpr Outlet french[] = {
    {"jeuxvideo", L"jeuxvideo.com", L"https://www.jeuxvideo.com/rss/rss.xml", L"www.jeuxvideo.com", L"image.jeuxvideo.com"},
    {"gamekult", L"Gamekult", L"https://www.gamekult.com/feed.xml", L"www.gamekult.com", L"cdn.gamekult.com"},
    {"actugaming", L"ActuGaming", L"https://www.actugaming.net/feed/", L"www.actugaming.net", L"static.actugaming.net"},
    {"gameblog", L"Gameblog", L"https://www.gameblog.fr/rssmap/rss_all.xml", L"www.gameblog.fr", L"cdn-uploads.gameblog.fr"},
};
constexpr Outlet spanish[] = {
    {"eurogamer", L"Eurogamer.es", L"https://www.eurogamer.es/feed/news", L"www.eurogamer.es", eurogamer_images},
    {"3djuegos", L"3DJuegos", L"https://www.3djuegos.com/feedburner.xml", L"www.3djuegos.com", L"i.blogs.es"},
    {"vidaextra", L"VidaExtra", L"https://www.vidaextra.com/feedburner.xml", L"www.vidaextra.com", L"i.blogs.es"},
    {"ign", L"IGN España", L"https://es.ign.com/feed.xml", L"es.ign.com", L"sm.ign.com"},
    {articles.data(), L"Eurogamer.es", L"https://www.eurogamer.es/feed/features", L"www.eurogamer.es", eurogamer_images},
};
constexpr Outlet brazilian[] = {
    {"ign", L"IGN Brasil", L"https://br.ign.com/feed.xml", L"br.ign.com", L"sm.ign.com"},
    {"adrenaline", L"Adrenaline", L"https://www.adrenaline.com.br/feed/", L"www.adrenaline.com.br", L"www.adrenaline.com.br"},
    {"eurogamer", L"Eurogamer.pt", L"https://www.eurogamer.pt/feed/news", L"www.eurogamer.pt", eurogamer_images},
    {articles.data(), L"Eurogamer.pt", L"https://www.eurogamer.pt/feed/features", L"www.eurogamer.pt", eurogamer_images},
};
constexpr i18n::Language languages[] = {i18n::Language::pl, i18n::Language::en, i18n::Language::pt_br, i18n::Language::es, i18n::Language::de, i18n::Language::fr};
// The part of the cache's file names that says the language.
const wchar_t* tag(i18n::Language language) {
    switch (language) {
    case i18n::Language::pl: return L"pl-";
    case i18n::Language::pt_br: return L"pt-";
    case i18n::Language::es: return L"es-";
    case i18n::Language::de: return L"de-";
    case i18n::Language::fr: return L"fr-";
    default: return L"en-";
    }
}
const wchar_t* steamName(i18n::Language language) {
    switch (language) {
    case i18n::Language::pl: return L"polish";
    case i18n::Language::pt_br: return L"brazilian";
    case i18n::Language::es: return L"spanish";
    case i18n::Language::de: return L"german";
    case i18n::Language::fr: return L"french";
    default: return L"english";
    }
}
bool outletHost(std::wstring_view wanted, const wchar_t* Outlet::*field) {
    if (wanted.empty()) return false;
    for (const auto language : languages) for (const auto& outlet : outlets(language)) if (wanted == outlet.*field) return true;
    return false;
}
}
std::span<const Outlet> outlets(i18n::Language language) {
    switch (language) {
    case i18n::Language::pl: return polish;
    case i18n::Language::pt_br: return brazilian;
    case i18n::Language::es: return spanish;
    case i18n::Language::de: return german;
    case i18n::Language::fr: return french;
    default: return english_ones;
    }
}
bool articleUrl(std::wstring_view url) { return steamNewsUrl(url) || outletHost(host(url), &Outlet::site); }
bool imageUrl(std::wstring_view url) {
    const auto h = host(url);
    return h.ends_with(L".steamstatic.com") || h == L"steamcdn-a.akamaihd.net" || h == L"steamuserimages-a.akamaihd.net" || h == L"cdn1.epicgames.com" || h == L"cdn2.epicgames.com" || outletHost(h, &Outlet::images);
}
uint64_t parsePublished(std::wstring_view date) {
    std::wistringstream stream{std::wstring(date)};
    std::vector<std::wstring> words;
    for (std::wstring word; stream >> word && words.size() < 7;) words.push_back(word);
    if (!words.empty() && words[0].ends_with(L",")) words.erase(words.begin());
    if (words.size() < 4) return 0;
    const auto digits = [](std::wstring_view text) { return !text.empty() && text.size() <= 4 && text.find_first_not_of(L"0123456789") == text.npos ? std::stoi(std::wstring(text)) : -1; };
    static constexpr std::wstring_view names = L"janfebmaraprmayjunjulaugsepoctnovdec";
    auto name = words[1].substr(0, 3);
    for (auto& c : name) c = static_cast<wchar_t>(towlower(c));
    const auto at = name.size() == 3 ? names.find(name) : names.npos;
    const auto& clock = words[3];
    const int year = digits(words[2]), day = digits(words[0]), hour = clock.size() >= 5 ? digits(clock.substr(0, 2)) : -1, minute = clock.size() >= 5 ? digits(clock.substr(3, 2)) : -1;
    const int second = clock.size() == 8 ? digits(clock.substr(6, 2)) : 0;
    if (at == names.npos || at % 3 || year < 1990 || year > 2200 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) return 0;
    const std::chrono::year_month_day when{std::chrono::year(year), std::chrono::month(static_cast<unsigned>(at / 3 + 1)), std::chrono::day(static_cast<unsigned>(std::max(day, 0)))};
    if (!when.ok()) return 0;
    int64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::sys_days(when).time_since_epoch()).count() + hour * 3600 + minute * 60 + second;
    if (words.size() > 4 && words[4].size() == 5 && (words[4][0] == L'+' || words[4][0] == L'-')) {
        const int hours = digits(std::wstring_view(words[4]).substr(1, 2)), minutes = digits(std::wstring_view(words[4]).substr(3, 2));
        if (hours < 0 || minutes < 0) return 0;
        seconds -= (words[4][0] == L'+' ? 1 : -1) * (hours * 3600 + minutes * 60);
    }
    return static_cast<uint64_t>(std::max<int64_t>(0, seconds));
}
std::optional<std::vector<Item>> parseSteam(std::string_view bytes) {
    const auto root = json::parse(bytes, max_feed);
    const auto* group = root ? root->get("new_releases") : nullptr;
    const auto* items = group ? group->get("items") : nullptr;
    if (!items || items->type != json::Value::Type::array) return std::nullopt;
    std::vector<Item> result;
    std::unordered_set<int> ids;
    for (const auto& value : items->elements) {
        const auto* id_value = value.get("id");
        const int id = id_value ? id_value->intOr() : 0;
        auto title = clean(field(value, "name"));
        if (id <= 0 || title.empty() || !ids.insert(id).second) continue;
        auto image = field(value, "large_capsule_image");
        if (!imageUrl(image)) image = field(value, "header_image");
        if (!imageUrl(image)) image.clear();
        Item item;
        item.title = std::move(title); item.url = L"https://store.steampowered.com/app/" + std::to_wstring(id) + L"/"; item.image = std::move(image); item.source = L"Steam";
        const auto* type = value.get("type");
        if (!type || type->intOr(-1) == 0) item.app_id = static_cast<uint32_t>(id);
        for (const auto* key : {"header_image","small_capsule_image"})
            if (auto alternate = field(value,key); imageUrl(alternate) && alternate != item.image) item.fallback_images.push_back(std::move(alternate));
        result.push_back(std::move(item));
        if (result.size() == item_limit) break;
    }
    return result;
}
namespace {
constexpr auto media = L"http://search.yahoo.com/mrss/";
// What both readers below gather: the <item>s of the outlet, each link once.
struct RssItems {
    const Outlet& outlet;
    std::vector<Item> result = {};
    std::unordered_set<std::wstring> urls = {};
    Item item = {};
    std::wstring date = {}, body = {}, field = {};
    void open() { item = {}; date.clear(); body.clear(); }
    // A child of <item>. Pictures come as an attribute: the large ones first, a small one only when alone.
    void child(std::wstring_view tag, std::wstring_view space, std::wstring_view url) {
        field = space.empty() ? tag : L"";
        if (url.empty() || url.size() > 4096) return;
        if ((tag == L"content" && space == media) || (tag == L"enclosure" && space.empty())) { if (imageUrl(url)) { if (item.image.empty()) item.image = url; else if (item.image != url) item.fallback_images.emplace_back(url); } }
        else if (tag == L"thumbnail" && space == media && imageUrl(url)) item.fallback_images.emplace_back(url);
    }
    void text(std::wstring_view value) {
        constexpr size_t body_limit = 6000; // Its first words and picture are enough.
        if (field == L"description") { body.append(value.substr(0, body_limit - std::min(body_limit, body.size()))); return; }
        auto* target = field == L"title" ? &item.title : field == L"link" ? &item.url : field == L"pubDate" ? &date : nullptr;
        if (target && target->size() + value.size() <= 4096) target->append(value);
    }
    void close() {
        item.title = clean(plainText(item.title)); item.url = clean(std::move(item.url), 4096);
        if (item.title.empty() || host(item.url) != outlet.site || !urls.insert(item.url).second || result.size() >= outlet_limit) return;
        item.source = outlet.name; item.outlet = outlet.id;
        item.published = parsePublished(date);
        if (item.image.empty()) item.image = picture();
        if (item.image.empty() && !item.fallback_images.empty()) { item.image = item.fallback_images.front(); item.fallback_images.erase(item.fallback_images.begin()); }
        smaller(item.image);
        item.summary = clean(plainText(body), 260);
        if (item.summary.size() == 260) { // Cut between words.
            const auto space = item.summary.find_last_of(L' ');
            item.summary.resize(space == item.summary.npos ? 259 : space);
            item.summary += L'…';
        }
        result.push_back(std::move(item));
    }
private:
    // The article's picture in its description, for outlets that send it only there.
    std::wstring picture() const {
        for (size_t at = 0; (at = body.find(L"<img", at)) != body.npos;) {
            const auto end = body.find(L'>', at);
            if (end == body.npos) break;
            auto url = attribute(std::wstring_view(body).substr(at + 4, end - at - 4), L"src");
            for (size_t p = 0; (p = url.find(L"&amp;", p)) != url.npos;) url.replace(p, 5, L"&");
            if (imageUrl(url)) return url;
            at = end;
        }
        return {};
    }
    // The size a card needs, where the outlet's server makes one.
    static void smaller(std::wstring& url) {
        if (const auto at = url.find(L"&auto=webp"); at != url.npos) url.erase(at, 10); // WIC: request JPEG.
        const auto h = host(url);
        if (h == L"assets-prd.ignimgs.com" && url.find(L'?') == url.npos) url += L"?width=640&format=jpg&quality=80";
        else if (h == L"cdn.mos.cms.futurecdn.net") if (const auto at = url.find(L"-1920-80."); at != url.npos) url.replace(at, 9, L"-650-80.");
    }
};
}
#ifdef _WIN32
std::optional<std::vector<Item>> parseRss(std::string_view bytes, const Outlet& outlet) {
    if (bytes.empty() || bytes.size() > max_feed) return std::nullopt;
    using Microsoft::WRL::ComPtr;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), static_cast<UINT>(bytes.size())));
    ComPtr<IXmlReader> reader;
    if (!stream || FAILED(CreateXmlReader(__uuidof(IXmlReader), reinterpret_cast<void**>(reader.GetAddressOf()), nullptr)) ||
        FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) ||
        FAILED(reader->SetProperty(XmlReaderProperty_MaxElementDepth, 32)) || FAILED(reader->SetInput(stream.Get()))) return std::nullopt;
    RssItems items{outlet};
    bool rss = false, channel = false, in_item = false;
    UINT item_depth = 0;
    XmlNodeType type{};
    HRESULT status;
    while ((status = reader->Read(&type)) == S_OK) {
        const wchar_t* name = nullptr; UINT depth = 0;
        reader->GetLocalName(&name, nullptr); reader->GetDepth(&depth);
        const std::wstring_view tag = name ? name : L"";
        if (type == XmlNodeType_Element) {
            if (depth == 0 && tag == L"rss") rss = true;
            if (rss && depth == 1 && tag == L"channel") channel = true;
            if (channel && depth == 2 && tag == L"item") { in_item = !reader->IsEmptyElement(); item_depth = depth; items.open(); }
            if (in_item && depth == item_depth + 1) {
                const std::wstring child(tag); // The attribute's name takes the reader's place below.
                const wchar_t* ns = nullptr; reader->GetNamespaceUri(&ns, nullptr);
                const std::wstring space = ns ? ns : L"";
                std::wstring url;
                if (reader->MoveToAttributeByName(L"url", nullptr) == S_OK) {
                    const wchar_t* value = nullptr; reader->GetValue(&value, nullptr);
                    if (value) url = value;
                    reader->MoveToElement();
                }
                items.child(child, space, url);
            }
        } else if (in_item && (type == XmlNodeType_Text || type == XmlNodeType_CDATA) && depth == item_depth + 2) {
            const wchar_t* value = nullptr; UINT length = 0; reader->GetValue(&value, &length);
            if (value) items.text({value, length});
        } else if (type == XmlNodeType_EndElement && in_item && depth == item_depth + 1 && tag == L"item") {
            // XmlLite reports end elements at the depth inside the element being closed.
            in_item = false;
            items.close();
        }
    }
    if (FAILED(status) || !rss || !channel || in_item) return std::nullopt;
    return std::move(items.result);
}
#else
// Expat in place of XmlLite, with its settings: no DTD at all, at most 32 levels of elements.
// Elements are matched by local name (namespace URI and name are split by '\x01'); depth
// counts the open elements, so an <item> sits at 2 inside <rss><channel>.
std::optional<std::vector<Item>> parseRss(std::string_view bytes, const Outlet& outlet) {
    if (bytes.empty() || bytes.size() > max_feed) return std::nullopt;
    struct State {
        RssItems items;
        XML_Parser parser = XML_ParserCreateNS(nullptr, '\x01');
        bool rss = false, channel = false, in_item = false;
        unsigned depth = 0, item_depth = 0;
        explicit State(const Outlet& from) : items{from} {}
        State(const State&) = delete;
        State& operator=(const State&) = delete;
        ~State() { if (parser) XML_ParserFree(parser); }
        static std::string_view local(const XML_Char* name, std::string_view* ns = nullptr) {
            const std::string_view full(name);
            const auto split = full.find('\x01');
            if (ns) *ns = split == full.npos ? std::string_view{} : full.substr(0, split);
            return split == full.npos ? full : full.substr(split + 1);
        }
    } state(outlet);
    if (!state.parser) return std::nullopt;
    XML_SetUserData(state.parser, &state);
    XML_SetStartDoctypeDeclHandler(state.parser, [](void* data, const XML_Char*, const XML_Char*, const XML_Char*, int) {
        XML_StopParser(static_cast<State*>(data)->parser, XML_FALSE);
    });
    XML_SetElementHandler(state.parser, [](void* data, const XML_Char* name, const XML_Char** attributes) {
        auto& s = *static_cast<State*>(data);
        std::string_view ns;
        const auto tag = State::local(name, &ns);
        const unsigned depth = s.depth++;
        if (s.depth > 32) { XML_StopParser(s.parser, XML_FALSE); return; }
        if (depth == 0 && tag == "rss") s.rss = true;
        if (s.rss && depth == 1 && tag == "channel") s.channel = true;
        if (s.channel && depth == 2 && tag == "item") { s.in_item = true; s.item_depth = depth; s.items.open(); }
        if (s.in_item && depth == s.item_depth + 1) {
            std::wstring url;
            for (auto* at = attributes; at[0] && at[1]; at += 2) if (State::local(at[0]) == "url") url = text_encoding::wideLenient(at[1]);
            s.items.child(text_encoding::wideLenient(tag), text_encoding::wideLenient(ns), url);
        }
    }, [](void* data, const XML_Char* name) {
        auto& s = *static_cast<State*>(data);
        if (s.in_item && s.depth == s.item_depth + 1 && State::local(name) == "item") {
            s.in_item = false;
            s.items.close();
        }
        --s.depth;
    });
    XML_SetCharacterDataHandler(state.parser, [](void* data, const XML_Char* text, int length) {
        auto& s = *static_cast<State*>(data);
        if (s.in_item && s.depth == s.item_depth + 2 && length > 0) s.items.text(text_encoding::wideLenient(std::string_view(text, static_cast<size_t>(length))));
    });
    if (XML_Parse(state.parser, bytes.data(), static_cast<int>(bytes.size()), XML_TRUE) != XML_STATUS_OK ||
        !state.rss || !state.channel || state.in_item) return std::nullopt;
    return std::move(state.items.result);
}
#endif
namespace {
struct Page { std::optional<std::vector<Item>> items; bool answered = true; };
// A public address with its last good answer kept: read again after half an hour.
template <class Parse> Page keptPage(const std::filesystem::path& file, const std::wstring& url, bool refresh, const Get& get, uint32_t milliseconds, const Parse& parse) {
    auto saved = parse(read(file, max_feed));
    if (saved && !refresh && fresh(file)) return {std::move(saved)};
    HttpBudget budget(milliseconds);
    const auto response = get(url, L"", max_feed);
    if (response.status == 200) {
        const std::string text(response.body.begin(), response.body.end());
        if (auto items = parse(text)) {
            if (!httpCancelled()) atomic_file::write(file, text);
            return {std::move(items)};
        }
    }
    return {std::move(saved), false};
}
}
Feed loadSteam(i18n::Language language, const std::filesystem::path& cache, bool refresh, const Get& get) {
    auto page = keptPage(cache / (std::wstring(tag(language)) + L"0.feed"), std::wstring(L"https://store.steampowered.com/api/featuredcategories/?cc=pl&l=") + steamName(language),
                         refresh, get, 12000, [](std::string_view bytes) { return parseSteam(bytes); });
    Feed feed;
    feed.unavailable = !page.answered; feed.stale = !page.answered && page.items;
    if (page.items) feed.items = std::move(*page.items);
    return feed;
}

Feed loadNews(i18n::Language language, const std::filesystem::path& cache, bool refresh, const Get& get, std::string_view chip) {
    Feed feed;
    std::unordered_set<std::wstring> urls;
    size_t answered = 0, readable = 0;
    HttpBudget budget(20000);
    for (const auto& outlet : outlets(language)) {
        if (httpCancelled()) return {};
        auto page = keptPage(cache / L"news" / (std::wstring(tag(language)) + text_encoding::wide(outlet.id) + L".feed"), outlet.feed, refresh, get, 6000,
                             [&](std::string_view bytes) { return parseRss(bytes, outlet); });
        answered += page.answered; readable += page.items.has_value();
        if (!page.items) continue;
        if (!page.items->empty()) feed.chips.push_back({outlet.id, page.items->size()});
        // Long reads repeat what the outlet's news has: the page of everything shows it once.
        for (auto& item : *page.items) if (chip.empty() ? urls.insert(item.url).second : chip == outlet.id) feed.items.push_back(std::move(item));
    }
    const auto all = outlets(language).size();
    feed.partial = answered < all && readable;
    feed.unavailable = !answered; feed.stale = !answered && readable;
    if (!chip.empty() && feed.items.empty() && readable) return loadNews(language, cache, false, [](const auto&, const auto&, size_t) { return HttpResponse{}; }); // It is gone: everything.
    std::stable_sort(feed.items.begin(), feed.items.end(), [](const auto& a, const auto& b) { return a.published > b.published; });
    if (feed.items.size() > feed_limit) feed.items.resize(feed_limit);
    if (feed.chips.size() > 1) { feed.chips.insert(feed.chips.begin(), Chip{{}, feed.items.size()}); feed.chip = chip; }
    else feed.chips.clear();
    return feed;
}

ReleaseDate parseReleaseDate(std::wstring date) {
    ReleaseDate result; result.raw=clean(date,80); result.available=true;
    for (auto& c : date) { if (c==L',') c=L' '; c=static_cast<wchar_t>(towlower(c)); }
    std::wistringstream stream(date); std::vector<std::wstring> words; std::wstring word;
    while (stream>>word) words.push_back(word);
    const auto number=[](const std::wstring& text) {
        if (text.empty() || text.size()>4 || text.find_first_not_of(L"0123456789")!=text.npos) return 0;
        return std::stoi(text);
    };
    const auto month=[](const std::wstring& text) {
        static constexpr const wchar_t* names[]={L"january",L"february",L"march",L"april",L"may",L"june",L"july",L"august",L"september",L"october",L"november",L"december"};
        for (int i=0;i<12;++i) if (text==names[i] || text==std::wstring_view(names[i]).substr(0,3)) return i+1;
        return 0;
    };
    if (words.size()==3) {
        result.year=number(words[2]); result.month=month(words[1]); result.day=number(words[0]);
        if (!result.month) { result.month=month(words[0]); result.day=number(words[1]); }
        if (result.year>=1970 && result.year<=2200 && result.month>=1 && result.month<=12 && result.day>=1 && result.day<=31 &&
            std::chrono::year_month_day{std::chrono::year(result.year),std::chrono::month(result.month),std::chrono::day(result.day)}.ok())
            result.precision=ReleasePrecision::day;
    } else if (words.size()==2) {
        result.year=number(words[1]);
        if (result.year>=1970 && result.year<=2200) {
            if ((result.month=month(words[0]))!=0) result.precision=ReleasePrecision::month;
            else if (words[0].size()==2 && words[0][0]==L'q' && words[0][1]>=L'1' && words[0][1]<=L'4') {
                result.month=(words[0][1]-L'1')*3+1; result.precision=ReleasePrecision::quarter;
            }
        }
    } else if (words.size()==1) {
        result.year=number(words[0]);
        if (result.year>=1970 && result.year<=2200) result.precision=ReleasePrecision::year;
    }
    if (result.precision==ReleasePrecision::unknown) result.year=result.month=result.day=0;
    return result;
}

std::optional<std::vector<Item>> parseNews(std::string_view bytes, const OwnedGame& game) {
    const auto root = json::parse(bytes, max_feed);
    const auto* news = root ? root->get("appnews") : nullptr;
    const auto* app_id = news ? news->get("appid") : nullptr;
    const auto* items = news ? news->get("newsitems") : nullptr;
    if (!app_id || app_id->intOr() <= 0 || static_cast<uint32_t>(app_id->intOr()) != game.app_id ||
        !items || items->type != json::Value::Type::array) return std::nullopt;
    std::vector<Item> result;
    std::unordered_set<std::string> seen;
    for (const auto& value : items->elements) {
        const auto* id = value.get("gid"); const auto* date = value.get("date"); const auto* owner = value.get("appid");
        const std::string gid = id ? id->stringOr() : "";
        if (gid.empty() || gid.size() > 24 || gid.find_first_not_of("0123456789") != gid.npos ||
            !owner || owner->intOr() <= 0 || static_cast<uint32_t>(owner->intOr()) != game.app_id ||
            field(value,"feedname") != L"steam_community_announcements" || !date || date->type != json::Value::Type::number ||
            !std::isfinite(date->numeric) || date->numeric <= 0 || date->numeric > 4102444800.0) continue;
        Item item;
        item.title = clean(field(value,"title")); item.url = field(value,"url");
        if (item.title.empty() || !steamNewsUrl(item.url) || !seen.insert(gid).second) continue;
        item.id = gid; item.published = static_cast<uint64_t>(date->numeric); item.app_id = game.app_id;
        item.source = clean(game.name);
        if (item.source.empty()) item.source = L"Steam " + std::to_wstring(game.app_id);
        item.image = articleImage(field(value,"contents"));
        item.fallback_images.push_back(L"https://cdn.akamai.steamstatic.com/steam/apps/" + std::to_wstring(game.app_id) + L"/header.jpg");
        result.push_back(std::move(item));
        if (result.size() == 3) break;
    }
    return result;
}

std::wstring steamEventImage(std::string_view bytes, const Item& item, bool english) {
    const auto root = json::parse(bytes,max_feed);
    const auto* events = root ? root->get("events") : nullptr;
    if (!events || events->type != json::Value::Type::array || !item.app_id || item.id.empty()) return {};
    std::wstring image;
    size_t matches = 0;
    for (const auto& event : events->elements) {
        const auto* app = event.get("appid"); const auto* body = event.get("announcement_body");
        const auto* date = body ? body->get("posttime") : nullptr;
        if (!app || app->intOr() <= 0 || static_cast<uint32_t>(app->intOr()) != item.app_id || !body || !date ||
            date->type != json::Value::Type::number || date->numeric != static_cast<double>(item.published) || clean(field(*body,"headline")) != item.title) continue;
        if (++matches > 1) return {}; // API news gids and event gids differ: only an unambiguous exact title/date match.
        const auto data = json::parse(text_encoding::utf8(field(event,"jsondata")),max_feed);
        auto clan = field(*body,"clanid");
        if (clan.empty()) if (const auto* id = body->get("clanid"); id && id->intOr()>0) clan = std::to_wstring(id->intOr());
        if (!data || clan.empty() || clan.size()>10 || clan.find_first_not_of(L"0123456789") != clan.npos) continue;
        for (const auto* key : {"localized_capsule_image","localized_title_image"}) {
            const auto* values = data->get(key);
            if (!values || values->type != json::Value::Type::array) continue;
            for (size_t language : {english ? size_t{0} : size_t{12},size_t{0}}) {
                if (language >= values->elements.size()) continue;
                const auto file = text_encoding::wide(values->elements[language].stringOr());
                if (file.size()<44 || file.size()>46 || file.substr(0,40).find_first_not_of(L"0123456789abcdefABCDEF") != file.npos ||
                    (file.substr(40)!=L".jpg" && file.substr(40)!=L".png" && file.substr(40)!=L".jpeg" && file.substr(40)!=L".webp")) continue;
                image = L"https://clan.akamai.steamstatic.com/images/"+clan+L"/"+file;
                break;
            }
            if (!image.empty()) break;
        }
    }
    return image;
}

std::vector<OwnedGame> selectOwned(std::vector<OwnedGame> games) {
    std::erase_if(games,[](const auto& game) { return (!game.app_id && (game.key.empty() || game.title.empty())) || game.app_id > INT32_MAX; });
    std::sort(games.begin(),games.end(),[](const auto& a,const auto& b) {
        if (a.last_played != b.last_played) return a.last_played > b.last_played;
        if (a.installed != b.installed) return a.installed;
        return a.app_id != b.app_id ? a.app_id < b.app_id : a.key < b.key;
    });
    std::unordered_set<uint32_t> ids;
    std::erase_if(games,[&](const auto& game) { return game.app_id && !ids.insert(game.app_id).second; });
    return games;
}

Feed loadOwned(std::vector<OwnedGame> games, bool english, const std::filesystem::path& cache, bool refresh, const Get& get, const Match& match) {
    games = selectOwned(std::move(games));
    Feed result; result.games_total = games.size();
    HttpBudget budget(20000);
    // The most recent ones Steam knows; a game of another store by its match there, a few lookups at most.
    std::vector<OwnedGame> chosen;
    std::unordered_set<uint32_t> ids;
    size_t lookups = 0;
    for (auto& game : games) {
        if (chosen.size() >= owned_limit || httpCancelled()) break;
        if (!game.app_id) {
            if (!match || lookups >= 2 * owned_limit) continue;
            ++lookups;
            HttpBudget request_budget(2500);
            game.app_id = match(game);
        }
        if (game.app_id && ids.insert(game.app_id).second) chosen.push_back(std::move(game));
    }
    games = std::move(chosen);
    result.games_selected = games.size();
    std::unordered_set<std::string> seen;
    for (const auto& game : games) {
        if (httpCancelled()) break;
        const auto file = cache / L"steam-news" / ((english ? L"en-" : L"pl-") + std::to_wstring(game.app_id) + L".v2.json");
        auto saved = parseNews(read(file,max_feed),game);
        if (!saved) saved = parseNews(read(cache/L"steam-news"/((english ? L"en-" : L"pl-")+std::to_wstring(game.app_id)+L".json"),max_feed),game);
        auto items = saved;
        if (refresh || !saved || !fresh(file)) {
            HttpBudget request_budget(2500);
            const auto response = get(L"https://api.steampowered.com/ISteamNews/GetNewsForApp/v2/?appid=" + std::to_wstring(game.app_id) +
                L"&count=3&maxlength=0&feeds=steam_community_announcements&l=" + (english ? L"english" : L"polish"),L"",max_feed);
            const std::string text(response.body.begin(),response.body.end());
            items = response.status == 200 ? parseNews(text,game) : std::nullopt;
            if (items) { if (!httpCancelled()) atomic_file::write(file,text); }
            else { items = std::move(saved); result.stale = true; }
        }
        if (items) {
            ++result.games_checked;
            for (auto& item : *items) if (seen.insert(item.id).second) result.items.push_back(std::move(item));
        }
    }
    std::sort(result.items.begin(),result.items.end(),[](const auto& a,const auto& b) {
        return a.published != b.published ? a.published > b.published : a.id < b.id;
    });
    if (result.items.size() > item_limit) result.items.resize(item_limit);
    result.unavailable = !result.games_checked && result.games_selected > 0;
    return result;
}
std::vector<uint8_t> thumbnail(const Item& item, const std::filesystem::path& slot, const Get& get, bool english, ImageSession* session) {
    if (httpCancelled()) return {};
    HttpBudget budget(7500); // Per card: one slow download must not starve all later cards.
    std::vector<std::wstring> candidates;
    const auto add = [&](std::wstring url) {
        if (imageUrl(url) && std::find(candidates.begin(),candidates.end(),url)==candidates.end()) candidates.push_back(std::move(url));
    };
    if (item.app_id && !item.id.empty()) {
        const auto events = metadata(slot.parent_path()/L"steam-images"/(std::to_wstring(item.app_id)+L".events.json"),
            L"https://store.steampowered.com/events/ajaxgetpartnereventspageable/?appid="+std::to_wstring(item.app_id)+L"&offset=0&count=10&l=english",get,session,
            [](const auto& root) { const auto* events = root.get("events"); return events && events->type == json::Value::Type::array; });
        add(steamEventImage(events,item,english));
    }
    // The store's list has only the small, wider capsule: the header fits a card whole.
    const bool capsule = item.app_id && (item.image.find(L"capsule_231x87") != item.image.npos || item.image.find(L"capsule_sm_") != item.image.npos);
    if (!capsule) add(item.image);
    for (const auto& url : item.fallback_images) add(url);
    if (item.app_id) add(L"https://shared.fastly.steamstatic.com/store_item_assets/steam/apps/"+std::to_wstring(item.app_id)+L"/header.jpg");
    const auto key_file = slot.wstring() + L".url";
    const auto saved_key = read(key_file,4096);
    const auto tryImage = [&](const std::wstring& url) -> std::vector<uint8_t> {
        if (httpCancelled()) return {};
        const auto identity = text_encoding::utf8(url);
        if (saved_key == identity) {
            const auto saved = read(slot,max_image);
            if (validImage(std::span(reinterpret_cast<const uint8_t*>(saved.data()),saved.size()))) return {saved.begin(),saved.end()};
        }
        HttpBudget request(3000);
        const auto response = get(url,L"",max_image);
        if (response.status!=200 || httpCancelled() || !validImage(response.body)) return {};
        auto compact = compactImage(response.body,ImageRole::landscape);
        auto bytes = compact.empty() ? response.body : std::move(compact);
        std::error_code error; std::filesystem::remove(key_file,error);
        if (!error && atomic_file::write(slot,bytes)) atomic_file::write(key_file,identity);
        return bytes;
    };
    for (const auto& url : candidates) if (auto bytes = tryImage(url); !bytes.empty()) return bytes;
    // The Steam store now also uses content-addressed artwork; ask for the real header URL
    // instead of assuming the legacy /apps/<id>/header.jpg exists for every game.
    if (item.app_id && !httpCancelled()) {
        const auto id = std::to_string(item.app_id);
        const auto details = metadata(slot.parent_path()/L"steam-images"/(std::to_wstring(item.app_id)+L".store.json"),
            L"https://store.steampowered.com/api/appdetails?appids="+std::to_wstring(item.app_id)+L"&filters=basic",get,session,[&](const auto& root) {
                const auto* app = root.get(id); const auto* data = app ? app->get("data") : nullptr;
                return data && imageUrl(field(*data,"header_image"));
            });
        const auto root = json::parse(details,max_feed); const auto* app = root ? root->get(id) : nullptr;
        const auto* data = app ? app->get("data") : nullptr;
        if (data) if (auto bytes = tryImage(field(*data,"header_image")); !bytes.empty()) return bytes;
    }
    if (capsule) return tryImage(item.image);
    return {};
}
}
