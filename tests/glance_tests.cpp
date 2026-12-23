#include "../src/net/glance.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/system.hpp"
#include <iostream>
#ifdef _WIN32
#include <objbase.h>
#endif
#include "image_fixture.hpp"
#include <chrono>
#include <algorithm>
#include <map>

namespace {
constexpr auto steam = R"({"new_releases":{"items":[{"id":10,"name":"Nowa gra","large_capsule_image":"https://shared.akamai.steamstatic.com/a.jpg"},{"id":10,"name":"Duplicate"},{"id":-1,"name":"Invalid"}]},"coming_soon":{"items":[]}})";
using i18n::Language;
const glance::Outlet& polish(size_t index = 0) { return glance::outlets(Language::pl)[index]; }
constexpr auto rss = R"(<?xml version="1.0" encoding="UTF-8"?><rss version="2.0" xmlns:media="http://search.yahoo.com/mrss/"><channel>
<item><title>Zażółć &amp; gra</title><link>https://www.eurogamer.pl/news</link><pubDate>Tue, 13 Oct 2026 08:59:39 +0000</pubDate><media:content url="https://assetsio.gnwcdn.com/a.jpg?format=jpg&amp;auto=webp"/><description><![CDATA[<script>alert(1)</script>]]></description></item>
<item><title>Duplicate</title><link>https://www.eurogamer.pl/news</link></item><item><title>Unsafe</title><link>file:///C:/bad.exe</link></item></channel></rss>)";
HttpResponse response(std::string_view text) { return {200,{text.begin(),text.end()}}; }
std::string announcement(uint32_t app, uint64_t date, std::string gid = {}) {
    if (gid.empty()) gid = std::to_string(app)+"001";
    return "{\"appnews\":{\"appid\":"+std::to_string(app)+",\"newsitems\":[{\"appid\":"+std::to_string(app)+
        ",\"gid\":\""+gid+"\",\"title\":\"Aktualizacja gry\",\"url\":\"https://steamstore-a.akamaihd.net/news/externalpost/steam_community_announcements/"+gid+
        "\",\"feedname\":\"steam_community_announcements\",\"date\":"+std::to_string(date)+"}]}}";
}
std::string escapeJson(std::string_view text) {
    std::string result;
    for (const char c : text) {
        if (c=='"' || c=='\\') { result+='\\'; result+=c; }
        else if (c=='\n') result+="\\n"; else if (c=='\r') result+="\\r"; else if (c=='\t') result+="\\t"; else result+=c;
    }
    return result;
}
std::string searchRow(int id,std::string title,std::string date) {
    return "<a class=\"search_result_row ds_collapse_flag\" data-ds-appid=\""+std::to_string(id)+
        "\"><div class=\"search_capsule\"><img src=\"https://shared.fastly.steamstatic.com/a.jpg?t=1&amp;x=2\"></div>"
        "<span class=\"title\">"+title+"</span><div class=\"search_released responsive_secondrow\">\n "+date+" </div></a>";
}
std::string searchPage(std::string html,int total,int start=0) {
    return "{\"success\":1,\"start\":"+std::to_string(start)+",\"total_count\":"+std::to_string(total)+",\"results_html\":\""+escapeJson(html)+"\"}";
}
std::string dateText(std::chrono::sys_days date) {
    static constexpr const char* months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    const std::chrono::year_month_day d{date};
    return std::to_string(unsigned(d.day()))+" "+months[unsigned(d.month())-1]+", "+std::to_string(int(d.year()));
}
}
int main(int argc, char** argv) {
    if (glance::plainText(L"Nieod&zdot;a&lstrok;owane &amp; pi&eogon;kny &Oacute;s &bdquo;tak&rdquo; &unknown;") != L"Nieodżałowane & piękny Ós „tak” &unknown;") return 64;
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    const auto root = std::filesystem::temp_directory_path() / (L"launchme-glance-" + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path,ec); CoUninitialize(); } } cleanup{root};
    // Explicit opt-in smoke, never registered with CTest; no accounts or API keys.
    if (argc == 2 && std::string_view(argv[1]) == "--live") {
        for (int i = 0; i < glance::section_count; ++i) {
            const auto feed = i == static_cast<int>(glance::Section::owned) ?
                glance::loadOwned({{570,L"Dota 2",100,true},{730,L"Counter-Strike 2",90,true}},false,root,false) :
                i==static_cast<int>(glance::Section::upcoming) ? glance::loadUpcoming(root,false) :
                i==static_cast<int>(glance::Section::news) ? glance::loadNews(Language::pl,root,false) : glance::loadSteam(Language::pl,root,false);
            std::cout << "section=" << i << " items=" << feed.items.size() << " unavailable=" << feed.unavailable << '\n';
            if (feed.unavailable || feed.items.empty()) return 90+i;
            for (const auto& chip : feed.chips) std::cout << "  " << (chip.key.empty() ? "all" : chip.key) << ' ' << chip.count << '\n';
            if (i==static_cast<int>(glance::Section::upcoming) && feed.chips.size()<5) return 99;
            const auto image = glance::thumbnail(feed.items[0],root / (std::to_wstring(i)+L".img"));
            std::cout << "thumbnail_bytes=" << image.size() << '\n';
            if (image.empty()) return 94+i;
        }
        // Every outlet of every language: it answers, its links and pictures pass, the newest is of this month.
        bool good=true; int index=0;
        for (const auto language : {Language::pl,Language::en,Language::de,Language::es,Language::fr,Language::pt_br}) for (const auto& outlet : glance::outlets(language)) {
            const auto feed = glance::loadNews(language,root,false,httpGet,outlet.id);
            const bool own=!feed.items.empty() && feed.items[0].outlet==outlet.id;
            const auto pictures=std::count_if(feed.items.begin(),feed.items.end(),[](const auto& item) { return !item.image.empty(); });
            const auto image = own ? glance::thumbnail(feed.items[0],root/(L"outlet-"+std::to_wstring(index++)+L".img")) : std::vector<uint8_t>{};
            const bool fine=own && feed.items[0].published && !image.empty();
            std::cout << (fine ? "ok   " : "FAIL ") << int(language) << ' ' << outlet.id << " items=" << feed.items.size() << " pictures=" << pictures << " newest=" << (own ? feed.items[0].published : 0)
                      << " summary=" << (own ? feed.items[0].summary.size() : 0) << " bytes=" << image.size() << '\n';
            good=good && fine;
        }
        return good ? 0 : 98;
    }
    const auto games = glance::parseSteam(steam);
    if (!games || games->size() != 1 || (*games)[0].url != L"https://store.steampowered.com/app/10/") return 1;
    if (glance::parseSteam("{}") || glance::parseSteam("garbage")) return 2;
    const auto empty = glance::parseSteam(R"({"new_releases":{"items":[]}})");
    if (!empty || !empty->empty()) return 3;
    const auto news = glance::parseRss(rss,polish());
    if (!news || news->size()!=1 || (*news)[0].title != L"Zażółć & gra" || (*news)[0].published != 1791881979 || (*news)[0].outlet != "eurogamer" ||
        (*news)[0].source != L"Eurogamer.pl" || (*news)[0].image != L"https://assetsio.gnwcdn.com/a.jpg?format=jpg") {
        std::cerr << "RSS parsed=" << bool(news) << " count=" << (news ? news->size() : 0) << " allowed=" << glance::articleUrl(L"https://www.eurogamer.pl/news") << '\n';
        if (news && !news->empty()) std::wcerr << news->front().title << L" | " << news->front().published << L" | " << news->front().image << L'\n';
        return 4;
    }
    if (glance::parseRss("<html/>",polish()) || glance::parseRss("<rss><channel><item>",polish()) ||
        glance::parseRss("<!DOCTYPE rss [<!ENTITY x SYSTEM 'file:///C:/secret'>]><rss><channel><item><title>&x;</title></item></channel></rss>",polish())) return 5;
    // A picture only in the description, a small one beside a large one, entities written twice, another outlet's link.
    const auto gry = glance::parseRss(R"(<rss xmlns:media="http://search.yahoo.com/mrss/"><channel>
<item><title><![CDATA[Gra roku &#8211; l&#8217;aventure]]></title><link>https://www.gry-online.pl/a</link><pubDate>Tue, 22 Dec 2026 20:25:38 +0100</pubDate>
<description><![CDATA[<img src="https://evil.test/x.jpg"><img alt="" src="https://www.gry-online.pl/i/1.jpg?a=1&amp;b=2"> Pierwsze <b>słowa</b> artykułu.]]></description></item>
<item><title>Obce</title><link>https://www.eurogamer.pl/b</link></item>
<item><title>Miniatura</title><link>https://www.gry-online.pl/c</link><pubDate>Tue, 22 Dec 2026 20:42:26 GMT</pubDate><media:thumbnail url="https://www.gry-online.pl/small.jpg"/><enclosure url="https://www.gry-online.pl/large.jpg" type="image/jpeg"/></item>
</channel></rss>)",polish(1));
    if (!gry || gry->size()!=2 || (*gry)[0].title!=L"Gra roku – l’aventure" || (*gry)[0].image!=L"https://www.gry-online.pl/i/1.jpg?a=1&b=2" ||
        (*gry)[0].summary!=L"Pierwsze słowa artykułu." || (*gry)[0].published!=1797967538 || (*gry)[1].image!=L"https://www.gry-online.pl/large.jpg" ||
        (*gry)[1].fallback_images!=std::vector<std::wstring>{L"https://www.gry-online.pl/small.jpg"}) return 14;
    if (glance::parsePublished(L"22 Dec 2026 00:00") != 1797897600 || glance::parsePublished(L"yesterday") || glance::parsePublished(L"Tue, 32 Dec 2026 10:00:00 GMT") ||
        glance::parsePublished(L"Tue, 22 Dec 2026 26:00:00 GMT") || glance::parsePublished(L"")) return 15;
    // Every language has outlets of its own, each once, their addresses let through and nobody else's.
    for (const auto language : {Language::pl,Language::en,Language::de,Language::es,Language::fr,Language::pt_br}) {
        const auto list = glance::outlets(language);
        if (list.size()<3) return 16;
        for (size_t n=0;n<list.size();++n) {
            if (!glance::articleUrl(L"https://"+std::wstring(list[n].site)+L"/a") || !glance::imageUrl(L"https://"+std::wstring(list[n].images)+L"/a.jpg") ||
                glance::articleUrl(L"https://"+std::wstring(list[n].site)+L".evil.test/a") || !std::wstring_view(list[n].feed).starts_with(L"https://")) return 17;
            for (size_t m=0;m<n;++m) if (std::string_view(list[m].id)==list[n].id) return 18;
        }
    }
    for (const auto* url : {L"file:///C:/x", L"https://www.eurogamer.pl.evil.test/a", L"https://www.eurogamer.pl@evil.test/a", L"https://user:pass@www.eurogamer.pl/a", L"https://www.eurogamer.pl:444/a", L"javascript:alert(1)"})
        if (glance::articleUrl(url)) return 6;
    int calls = 0;
    const glance::Get get = [&](const auto&, const auto&, size_t) { ++calls; return response(steam); };
    const auto fresh = glance::loadSteam(Language::pl,root,false,get);
    if (calls!=1 || fresh.unavailable || fresh.items.size()!=1) return 7;
    const auto cached = glance::loadSteam(Language::pl,root,false,get);
    if (calls!=1 || cached.unavailable || cached.items.size()!=1) return 8;
    const glance::Get offline = [&](const auto&, const auto&, size_t) { ++calls; return HttpResponse{503}; };
    const auto stale = glance::loadSteam(Language::pl,root,true,offline);
    if (calls!=2 || !stale.stale || !stale.unavailable || stale.items.size()!=1) return 9;
    const auto missing = glance::loadNews(Language::pl,root,false,offline);
    if (!missing.unavailable || missing.stale || !missing.items.empty() || !missing.chips.empty()) return 10;
    calls=3; // However many outlets were asked.
    // Malformed refreshes must not destroy the last good cache.
    const auto invalid = glance::loadSteam(Language::pl,root,true,[](const auto&,const auto&,size_t) { return response("{bad"); });
    if (!invalid.stale || invalid.items.size()!=1) return 11;
    std::filesystem::last_write_time(root / L"pl-0.feed",std::filesystem::file_time_type::clock::now()-std::chrono::hours(1));
    glance::loadSteam(Language::pl,root,false,get);
    if (calls!=4) return 12;
    // Languages have distinct cache identities, and empty valid feeds are not failures.
    const auto english = glance::loadSteam(Language::en,root,false,get);
    if (calls!=5 || english.unavailable || english.items.size()!=1) return 13;
    // The outlets together, newest first; one of them by its chip; one that is silent does not take the rest away.
    int news_calls=0; bool silent=false;
    const glance::Get outlets_get = [&](const std::wstring& url,const auto&,size_t) {
        ++news_calls;
        const auto item=[](const char* host,int id,int hour) {
            return "<item><title>N"+std::to_string(id)+"</title><link>https://"+std::string(host)+"/"+std::to_string(id)+"</link><pubDate>Tue, 22 Dec 2026 "+(hour<10 ? "0" : "")+std::to_string(hour)+":00:00 +0000</pubDate></item>";
        };
        std::string body;
        if (url.find(L"gry-online")!=url.npos) { if (silent) return HttpResponse{503}; body=item("www.gry-online.pl",1,9)+item("www.gry-online.pl",2,12); }
        else if (url.find(L"cdaction")!=url.npos) body=item("cdaction.pl",3,10);
        else if (url.find(L"/feed/news")!=url.npos) body=item("www.eurogamer.pl",4,11)+item("www.eurogamer.pl",5,8);
        else body=item("www.eurogamer.pl",5,8)+item("www.eurogamer.pl",6,7); // Long reads: one of them is in the news too.
        return response("<rss><channel>"+body+"</channel></rss>");
    };
    const auto titles=[](const glance::Feed& feed) { std::wstring all; for (const auto& item : feed.items) all+=item.title; return all; };
    const auto everything=glance::loadNews(Language::pl,root/L"n",false,outlets_get);
    if (news_calls!=4 || titles(everything)!=L"N2N4N3N1N5N6" || everything.chips.size()!=5 || everything.chips[0]!=glance::Chip{"",6} || everything.chips[1]!=glance::Chip{"eurogamer",2} || everything.partial) return 60;
    if (titles(glance::loadNews(Language::pl,root/L"n",false,outlets_get,"gryonline"))!=L"N2N1" || titles(glance::loadNews(Language::pl,root/L"n",false,outlets_get,"articles"))!=L"N5N6" || news_calls!=4) return 61;
    const auto gone=glance::loadNews(Language::pl,root/L"n",false,outlets_get,"closed");
    if (titles(gone)!=titles(everything) || !gone.chip.empty()) return 62;
    silent=true;
    const auto partial=glance::loadNews(Language::pl,root/L"n2",false,outlets_get);
    if (!partial.partial || partial.unavailable || partial.stale || partial.items.size()!=4 || partial.chips.size()!=4) return 63;
    // Official developer news, exact app ownership, source URL and date validation.
    const auto personal = glance::parseNews(announcement(570,1791332561),{570,L"Dota 2"});
    if (!personal || personal->size()!=1 || personal->front().app_id!=570 || personal->front().source!=L"Dota 2" ||
        personal->front().published!=1791332561) return 20;
    if (glance::parseNews(announcement(730,1791332561),{570,L"Dota 2"}) || glance::parseNews("{}",{570,L"Dota 2"})) return 21;
    auto publisher = announcement(570,1791332561);
    const auto tag = publisher.rfind("steam_community_announcements"); publisher.replace(tag,29,"third_party");
    const auto third_party = glance::parseNews(publisher,{570,L"Dota 2"});
    if (!third_party || !third_party->empty()) return 22;
    std::vector<uint32_t> requested;
    const glance::Get news_get = [&](const std::wstring& url,const auto&,size_t) {
        const auto at = url.find(L"appid=");
        if (at == url.npos || url.find(L"feeds=steam_community_announcements") == url.npos) return HttpResponse{400};
        const auto app = static_cast<uint32_t>(std::stoul(url.substr(at+6))); requested.push_back(app);
        return response(announcement(app,1700000000+app));
    };
    auto owned = glance::loadOwned({{570,L"Dota 2",200,true},{730,L"CS2",100,false},{570,L"Duplicate",0,false}},false,root,false,news_get);
    if (requested != std::vector<uint32_t>{570,730} || owned.games_total!=2 || owned.games_checked!=2 || owned.items.size()!=2 ||
        owned.items[0].app_id!=730 || owned.items[1].app_id!=570) return 23; // Sort by publication, not play history.
    requested.clear();
    owned = glance::loadOwned({{570,L"Renamed",0,true}},false,root,false,news_get);
    if (!requested.empty() || owned.items.size()!=1 || owned.items[0].app_id!=570 || owned.items[0].source!=L"Renamed") return 24;
    owned = glance::loadOwned({{570,L"Dota 2",0,true}},false,root,true,offline);
    if (!owned.stale || owned.unavailable || owned.items.size()!=1) return 25;
    owned = glance::loadOwned({},false,root,true,news_get);
    if (!requested.empty() || !owned.items.empty() || owned.games_total) return 26;
    std::vector<glance::OwnedGame> many;
    for (uint32_t i = 0; i < 30; ++i) many.push_back({1000+i,L"Game",i,true});
    owned = glance::loadOwned(many,false,root,false,news_get);
    if (requested.size()!=glance::owned_limit || requested.front()!=1029 || requested.back()!=1018 ||
        owned.games_total!=30 || owned.games_selected!=glance::owned_limit || owned.games_checked!=glance::owned_limit || owned.items.size()!=glance::owned_limit) return 27;
    requested.clear();
    std::atomic_bool cancelled{true};
    { HttpCancellation scope(cancelled); owned = glance::loadOwned(many,false,root,true,news_get); }
    if (!requested.empty() || !owned.items.empty()) return 28;
    // Another store's game: by the app it is known to be, or asked once by its title; an unknown one leaves its
    // place to the next, and the same game owned twice is read once.
    requested.clear();
    std::vector<std::wstring> asked;
    const std::vector<glance::OwnedGame> mixed{{0,L"Alan Wake 2",900,true,"epic:heron",L"Alan Wake 2"},{0,L"Hades",800,true,"epic:min",L"Hades"},
        {1145360,L"Hades",700,true},{1091500,L"Cyberpunk 2077",600,true,"gog:1423049311",L"Cyberpunk 2077"},{0,L"No key",950,true}};
    const glance::Match match = [&](const glance::OwnedGame& game) { asked.push_back(game.title); return game.title == L"Hades" ? 1145360u : 0u; };
    owned = glance::loadOwned(mixed,false,root/L"mixed",false,news_get,match);
    if (requested != std::vector<uint32_t>{1145360,1091500} || asked != std::vector<std::wstring>{L"Alan Wake 2",L"Hades"} ||
        owned.games_total!=4 || owned.games_selected!=2 || owned.items.size()!=2) return 29;
    requested.clear();
    owned = glance::loadOwned(mixed,false,root/L"mixed-2",false,news_get); // Nobody to ask: only the known ones.
    if (requested != std::vector<uint32_t>{1145360,1091500}) return 29;
    // Both Steam image syntaxes, including the localized clan placeholder.
    auto with_image = announcement(570,1791332561);
    const auto add_contents = [&](std::string value) {
        auto text = with_image;
        const auto at = text.find("\"date\":"); text.insert(at,"\"contents\":\""+value+"\",");
        return glance::parseNews(text,{570,L"Dota 2"});
    };
    const std::string hash(40,'a');
    const auto bb = add_contents("[img]{STEAM_CLAN_IMAGE}/3703047/"+hash+".png[/img]");
    const auto loc = add_contents("[img src=\\\"{STEAM_CLAN_LOC_IMAGE}/3703047/"+hash+".png\\\"][/img]");
    const auto expected_image = L"https://clan.akamai.steamstatic.com/images/3703047/"+std::wstring(40,L'a')+L".png";
    if (!bb || !loc || bb->size()!=1 || loc->size()!=1 || bb->front().image!=expected_image || loc->front().image!=expected_image) return 30;
    if (glance::imageUrl(L"https://clan.akamai.steamstatic.com.evil.test/a.png")) return 31;
    const std::string events = "{\"events\":[{\"appid\":570,\"announcement_body\":{\"headline\":\"Aktualizacja gry\",\"posttime\":1791332561,\"clanid\":\"3703047\"},"
        "\"jsondata\":\"{\\\"localized_capsule_image\\\":[\\\""+hash+".png\\\"]}\"}]}";
    if (glance::steamEventImage(events,personal->front(),false)!=expected_image) return 32;
    auto mismatch = personal->front(); ++mismatch.published;
    if (!glance::steamEventImage(events,mismatch,false).empty()) return 33;
    const auto png = pngFixture(120,48,32);
    glance::Item thumbnail; thumbnail.image = L"https://shared.akamai.steamstatic.com/broken.png";
    thumbnail.fallback_images = {L"https://shared.fastly.steamstatic.com/good.png"};
    int bad_calls=0, good_calls=0;
    const glance::Get images = [&](const std::wstring& url,const auto&,size_t) {
        if (url == thumbnail.image) { ++bad_calls; return response("<html>not an image</html>"); }
        ++good_calls; return HttpResponse{200,png};
    };
    const auto image_file = root/L"thumbnail.img";
    if (glance::thumbnail(thumbnail,image_file,images)!=png || bad_calls!=1 || good_calls!=1) return 34;
    if (glance::thumbnail(thumbnail,image_file,images)!=png || good_calls!=1) return 35; // Reuse the good fallback cache.
    atomic_file::write(image_file,std::string_view("broken cached image"));
    if (glance::thumbnail(thumbnail,image_file,images)!=png || good_calls!=2) return 36;
    // An article banner can be present only in the event metadata, not its body.
    glance::ImageSession image_session;
    int metadata_calls=0;
    const glance::Get event_get = [&](const std::wstring& url,const auto&,size_t) {
        if (url.find(L"/events/")!=url.npos) { ++metadata_calls; return response(events); }
        if (url == expected_image) return HttpResponse{200,png};
        return HttpResponse{404};
    };
    if (glance::thumbnail(personal->front(),root/L"event-1.img",event_get,false,&image_session)!=png ||
        glance::thumbnail(personal->front(),root/L"event-2.img",event_get,false,&image_session)!=png || metadata_calls!=1) return 37;
    // Content-addressed store headers replace the legacy path after an actual download failure.
    glance::Item moved; moved.app_id = 10; moved.image = L"https://cdn.akamai.steamstatic.com/steam/apps/10/header.jpg";
    const std::wstring hashed = L"https://shared.fastly.steamstatic.com/store_item_assets/steam/apps/10/hash/header.jpg";
    const glance::Get moved_get = [&](const std::wstring& url,const auto&,size_t) {
        if (url.find(L"/api/appdetails")!=url.npos) return response(R"({"10":{"success":true,"data":{"header_image":"https://shared.fastly.steamstatic.com/store_item_assets/steam/apps/10/hash/header.jpg"}}})");
        if (url==hashed) return HttpResponse{200,png};
        return HttpResponse{404};
    };
    if (glance::thumbnail(moved,root/L"moved.img",moved_get)!=png) return 38;
    atomic_file::write(root/L"legacy"/L"steam-news"/L"pl-570.json",announcement(570,1791332561));
    const auto migrated = glance::loadOwned({{570,L"Dota 2",0,true}},false,root/L"legacy",false,offline);
    if (migrated.items.size()!=1 || !migrated.stale || migrated.unavailable) return 39;
    using Precision=glance::ReleasePrecision;
    const auto leap=glance::parseReleaseDate(L"29 Feb, 2028");
    if (leap.precision!=Precision::day || leap.day!=29 || leap.month!=2 || leap.year!=2028) return 40;
    for (const auto* text : {L"29 Feb, 2027",L"31 Apr, 2027",L"9999 Jan, 2027",L"14 Marmalade, 2027",L"Coming soon",L"To be announced"})
        if (glance::parseReleaseDate(text).precision!=Precision::unknown) return 41;
    if (glance::parseReleaseDate(L"October 2027").precision!=Precision::month ||
        glance::parseReleaseDate(L"Q4 2027").precision!=Precision::quarter || glance::parseReleaseDate(L"2028").precision!=Precision::year) return 42;
    const auto catalog=glance::parseUpcomingSearch(searchPage(searchRow(31,"Tidy &amp; Bright &#x1F680;", "20 Oct, 2027"),1));
    if (!catalog || catalog->items.size()!=1 || catalog->items[0].title!=L"Tidy & Bright \U0001F680" ||
        catalog->items[0].image!=L"https://shared.fastly.steamstatic.com/a.jpg?t=1&x=2" || catalog->items[0].release.day!=20) return 43;
    if (glance::parseUpcomingSearch(searchPage("<html>Sign in</html>",100)) || glance::parseUpcomingSearch("{}")) return 44;
    const auto empty_search=glance::parseUpcomingSearch(searchPage("",0));
    if (!empty_search || !empty_search->items.empty()) return 45;
    const auto now=system_info::localTime();
    const auto today=std::chrono::sys_days(std::chrono::year(now.year)/now.month/now.day);
    const auto wanted_html=searchRow(31,"Later",dateText(today+std::chrono::days(10)))+searchRow(33,"Year",std::to_string(now.year+1))+searchRow(34,"Unknown","Coming soon")+
        searchRow(36,"Far",dateText(today+std::chrono::days(400)));
    const auto popular_html=searchRow(32,"First",dateText(today+std::chrono::days(2)))+searchRow(31,"Later",dateText(today+std::chrono::days(10)))+searchRow(35,"Past",dateText(today-std::chrono::days(1)));
    const auto recent_html=searchRow(40,"Released today",dateText(today))+searchRow(41,"Released yesterday",dateText(today-std::chrono::days(1)))+
        searchRow(42,"Too old",dateText(today-std::chrono::days(31)));
    int release_calls=0;
    const glance::Get release_get=[&](const std::wstring& url,const auto&,size_t) {
        ++release_calls;
        if (url.find(L"/search/results/")==url.npos) return HttpResponse{400};
        return response(url.find(L"popularnew")!=url.npos ? searchPage(recent_html,3) : url.find(L"popularwishlist")!=url.npos ? searchPage(wanted_html,4) : searchPage(popular_html,3));
    };
    const auto soon=glance::loadUpcoming(root/L"timeline",false,release_get);
    if (soon.chip!="near" || soon.items.size()!=2 || soon.partial || release_calls!=3 || soon.items[0].app_id!=32 || soon.items[1].app_id!=31 || soon.items[1].rank!=1) return 46;
    release_calls=0;
    const auto out=glance::loadUpcoming(root/L"timeline",false,release_get,"recent");
    if (release_calls || out.chip!="recent" || out.items.size()!=2 || out.items[0].app_id!=40 || !out.items[0].release.recent || out.items[1].app_id!=41) return 47; // Chips ask nobody.
    const auto old_calendar=glance::loadUpcoming(root/L"timeline",true,offline);
    if (!old_calendar.stale || old_calendar.unavailable || old_calendar.items.size()!=2) return 48;
    const auto no_calendar=glance::loadUpcoming(root/L"no-calendar",false,offline);
    if (!no_calendar.unavailable || !no_calendar.items.empty()) return 49;
    // The calendar: 23 December 2026 is today.
    const auto entry=[](uint32_t id,const wchar_t* date,int rank=0,bool recent=false) {
        glance::Item item; item.app_id=id; item.title=L"Game"; item.release=glance::parseReleaseDate(date); item.release.recent=recent; item.rank=rank; return item;
    };
    const std::vector<glance::Item> found{entry(1,L"24 Dec, 2026"),entry(2,L"December 2026"),entry(3,L"5 Jan, 2027",9),entry(4,L"January 2027",2),entry(5,L"30 Jan, 2027",5),
        entry(6,L"Q1 2027",3),entry(7,L"2027",1),entry(8,L"2 Dec, 2027",8),entry(9,L"To be announced",4),entry(10,L"To be announced"),entry(11,L"2026",7),
        entry(12,L"22 Dec, 2026",6),entry(13,L"Q3 2026"),entry(14,L"20 Dec, 2026",0,true),entry(15,L"24 Dec, 2026",11),entry(15,L"23 Dec, 2026",0,true),entry(16,L"2028"),entry(16,L"3 Mar, 2027",12)};
    const auto ids=[&](const char* chip) { std::string all; for (const auto& item : glance::calendar(found,20261223,chip).items) all+=std::to_string(item.app_id)+' '; return all; };
    std::string keys; for (const auto& chip : glance::calendar(found,20261223).chips) keys+=chip.key+':'+std::to_string(chip.count)+' ';
    if (keys!="near:3 wanted:9 2027-01:3 2027-03:1 later:4 undated:1 recent:2 ") { std::cerr << keys << '\n'; return 50; }
    if (ids("near")!="1 3 2 " && ids("near")!="1 2 3 ") { std::cerr << ids("near") << '\n'; return 51; }
    if (ids("wanted")!="7 4 6 9 5 11 8 3 16 " || ids("2027-01")!="3 5 4 " || ids("2027-03")!="16 " || ids("later")!="11 6 8 7 " || ids("recent")!="15 14 ") {
        std::cerr << ids("wanted") << '|' << ids("2027-01") << '|' << ids("later") << '|' << ids("recent") << '\n'; return 52;
    }
    if (glance::calendar(found,20261223,"2031-01").chip!="near" || !glance::calendar({},20261223).chips.empty()) return 53;
    // Three hundred games of one day do not push the others out, nor the wanted.
    std::vector<glance::Item> dense;
    for (uint32_t n=0;n<300;++n) dense.push_back(entry(1000+n,L"24 Dec, 2026"));
    for (uint32_t n=0;n<10;++n) dense.push_back(entry(2000+n,(std::to_wstring(3+n)+L" Jan, 2027").c_str()));
    dense.push_back(entry(3000,L"24 Dec, 2026",40));
    const auto spread=glance::calendar(std::move(dense),20261223);
    if (spread.items.size()!=glance::feed_limit || std::count_if(spread.items.begin(),spread.items.end(),[](const auto& item) { return item.app_id>=2000; })!=11) return 54;
    std::cout << "Glance parsers, source URLs, UTF-8, cache TTL, stale fallback and refresh passed\n";
}
