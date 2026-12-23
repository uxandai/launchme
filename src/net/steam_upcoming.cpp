// Steam's public search catalog, not featuredcategories.coming_soon (a tiny promotion strip).
// Dates and artwork arrive with the rows, avoiding a request/deadline per title.
#include "glance.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/system.hpp"
#include "json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/text_encoding.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <climits>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace glance {
namespace {
constexpr size_t max_page = 2*1024*1024;
constexpr int page_size = 100;
std::wstring trim(std::wstring_view text) { return std::wstring(ascii_text::trim(text)); }
size_t tagEnd(std::wstring_view html,size_t at) {
    wchar_t quote=0;
    for (;at<html.size();++at) {
        const auto c=html[at];
        if (quote) { if (c==quote) quote=0; }
        else if (c==L'\'' || c==L'"') quote=c;
        else if (c==L'>') return at;
    }
    return html.npos;
}
std::wstring attr(std::wstring_view tag,std::wstring_view key) {
    size_t at=0;
    while (at<tag.size()) {
        while (at<tag.size() && !iswalnum(tag[at]) && tag[at]!=L'-') ++at;
        const size_t name=at;
        while (at<tag.size() && (iswalnum(tag[at]) || tag[at]==L'-' || tag[at]==L'_' || tag[at]==L':')) ++at;
        const auto attribute=tag.substr(name,at-name);
        while (at<tag.size() && iswspace(tag[at])) ++at;
        if (at==tag.size() || tag[at]!=L'=') continue;
        ++at; while (at<tag.size() && iswspace(tag[at])) ++at;
        if (at==tag.size()) break;
        const wchar_t quote=tag[at];
        const bool quoted=quote==L'\'' || quote==L'"';
        if (quoted) ++at;
        const size_t start=at;
        while (at<tag.size() && (quoted ? tag[at]!=quote : !iswspace(tag[at]) && tag[at]!=L'>')) ++at;
        const auto value=tag.substr(start,at-start);
        if (quoted && at<tag.size()) ++at;
        if (attribute==key) return std::wstring(value);
    }
    return {};
}
bool hasClass(std::wstring_view tag,std::wstring_view wanted) {
    const auto classes=attr(tag,L"class"); size_t at=0;
    while (at<classes.size()) {
        while (at<classes.size() && iswspace(classes[at])) ++at;
        const auto start=at; while (at<classes.size() && !iswspace(classes[at])) ++at;
        if (std::wstring_view(classes).substr(start,at-start)==wanted) return true;
    }
    return false;
}
// Letters by name: some outlets write "Nieod&zdot;a&lstrok;owane". Sorted by name.
struct Letter { std::wstring_view name; uint32_t point; };
constexpr Letter letters[]={
    {L"AElig",0xc6}, {L"Aacute",0xc1}, {L"Abreve",0x102}, {L"Acirc",0xc2}, {L"Agrave",0xc0}, {L"Amacr",0x100}, {L"Aogon",0x104}, {L"Aring",0xc5},
    {L"Atilde",0xc3}, {L"Auml",0xc4}, {L"Cacute",0x106}, {L"Ccaron",0x10c}, {L"Ccedil",0xc7}, {L"Ccirc",0x108}, {L"Cdot",0x10a}, {L"Dcaron",0x10e},
    {L"Dstrok",0x110}, {L"ENG",0x14a}, {L"ETH",0xd0}, {L"Eacute",0xc9}, {L"Ecaron",0x11a}, {L"Ecirc",0xca}, {L"Edot",0x116}, {L"Egrave",0xc8},
    {L"Emacr",0x112}, {L"Eogon",0x118}, {L"Euml",0xcb}, {L"Gbreve",0x11e}, {L"Gcedil",0x122}, {L"Gcirc",0x11c}, {L"Gdot",0x120}, {L"Hcirc",0x124},
    {L"Hstrok",0x126}, {L"IJlig",0x132}, {L"Iacute",0xcd}, {L"Icirc",0xce}, {L"Idot",0x130}, {L"Igrave",0xcc}, {L"Imacr",0x12a}, {L"Iogon",0x12e},
    {L"Itilde",0x128}, {L"Iuml",0xcf}, {L"Jcirc",0x134}, {L"Kcedil",0x136}, {L"Lacute",0x139}, {L"Lcaron",0x13d}, {L"Lcedil",0x13b},
    {L"Lmidot",0x13f}, {L"Lstrok",0x141}, {L"Nacute",0x143}, {L"Ncaron",0x147}, {L"Ncedil",0x145}, {L"Ntilde",0xd1}, {L"OElig",0x152},
    {L"Oacute",0xd3}, {L"Ocirc",0xd4}, {L"Odblac",0x150}, {L"Ograve",0xd2}, {L"Omacr",0x14c}, {L"Oslash",0xd8}, {L"Otilde",0xd5}, {L"Ouml",0xd6},
    {L"Racute",0x154}, {L"Rcaron",0x158}, {L"Rcedil",0x156}, {L"Sacute",0x15a}, {L"Scaron",0x160}, {L"Scedil",0x15e}, {L"Scirc",0x15c},
    {L"THORN",0xde}, {L"Tcaron",0x164}, {L"Tcedil",0x162}, {L"Tstrok",0x166}, {L"Uacute",0xda}, {L"Ubreve",0x16c}, {L"Ucirc",0xdb}, {L"Udblac",0x170},
    {L"Ugrave",0xd9}, {L"Umacr",0x16a}, {L"Uogon",0x172}, {L"Uring",0x16e}, {L"Utilde",0x168}, {L"Uuml",0xdc}, {L"Wcirc",0x174}, {L"Yacute",0xdd},
    {L"Ycirc",0x176}, {L"Yuml",0x178}, {L"Zacute",0x179}, {L"Zcaron",0x17d}, {L"Zdot",0x17b}, {L"aacute",0xe1}, {L"abreve",0x103}, {L"acirc",0xe2},
    {L"aelig",0xe6}, {L"agrave",0xe0}, {L"amacr",0x101}, {L"angst",0xc5}, {L"aogon",0x105}, {L"aring",0xe5}, {L"atilde",0xe3}, {L"auml",0xe4},
    {L"bdquo",0x201e}, {L"bull",0x2022}, {L"cacute",0x107}, {L"ccaron",0x10d}, {L"ccedil",0xe7}, {L"ccirc",0x109}, {L"cdot",0x10b}, {L"copy",0xa9},
    {L"dcaron",0x10f}, {L"deg",0xb0}, {L"dstrok",0x111}, {L"eacute",0xe9}, {L"ecaron",0x11b}, {L"ecirc",0xea}, {L"edot",0x117}, {L"egrave",0xe8},
    {L"emacr",0x113}, {L"eng",0x14b}, {L"eogon",0x119}, {L"eth",0xf0}, {L"euml",0xeb}, {L"euro",0x20ac}, {L"gbreve",0x11f}, {L"gcirc",0x11d},
    {L"gdot",0x121}, {L"hcirc",0x125}, {L"hellip",0x2026}, {L"hstrok",0x127}, {L"iacute",0xed}, {L"icirc",0xee}, {L"iexcl",0xa1}, {L"igrave",0xec},
    {L"ijlig",0x133}, {L"imacr",0x12b}, {L"imath",0x131}, {L"inodot",0x131}, {L"iogon",0x12f}, {L"iquest",0xbf}, {L"itilde",0x129}, {L"iuml",0xef},
    {L"jcirc",0x135}, {L"kcedil",0x137}, {L"kgreen",0x138}, {L"lacute",0x13a}, {L"laquo",0xab}, {L"lcaron",0x13e}, {L"lcedil",0x13c},
    {L"ldquo",0x201c}, {L"lmidot",0x140}, {L"lsquo",0x2018}, {L"lstrok",0x142}, {L"mdash",0x2014}, {L"micro",0xb5}, {L"middot",0xb7},
    {L"nacute",0x144}, {L"napos",0x149}, {L"ncaron",0x148}, {L"ncedil",0x146}, {L"ndash",0x2013}, {L"ntilde",0xf1}, {L"oacute",0xf3}, {L"ocirc",0xf4},
    {L"odblac",0x151}, {L"oelig",0x153}, {L"ograve",0xf2}, {L"omacr",0x14d}, {L"ordf",0xaa}, {L"ordm",0xba}, {L"oslash",0xf8}, {L"otilde",0xf5},
    {L"ouml",0xf6}, {L"racute",0x155}, {L"raquo",0xbb}, {L"rcaron",0x159}, {L"rcedil",0x157}, {L"rdquo",0x201d}, {L"reg",0xae}, {L"rsquo",0x2019},
    {L"sacute",0x15b}, {L"sbquo",0x201a}, {L"scaron",0x161}, {L"scedil",0x15f}, {L"scirc",0x15d}, {L"sect",0xa7}, {L"szlig",0xdf}, {L"tcaron",0x165},
    {L"tcedil",0x163}, {L"thorn",0xfe}, {L"trade",0x2122}, {L"tstrok",0x167}, {L"uacute",0xfa}, {L"ubreve",0x16d}, {L"ucirc",0xfb}, {L"udblac",0x171},
    {L"ugrave",0xf9}, {L"umacr",0x16b}, {L"uogon",0x173}, {L"uring",0x16f}, {L"utilde",0x169}, {L"uuml",0xfc}, {L"wcirc",0x175}, {L"yacute",0xfd},
    {L"ycirc",0x177}, {L"yuml",0xff}, {L"zacute",0x17a}, {L"zcaron",0x17e}, {L"zdot",0x17c},
};
std::wstring entities(std::wstring_view text) {
    std::wstring result;
    for (size_t at=0;at<text.size();) {
        if (text[at]!=L'&') { result+=text[at++]; continue; }
        const auto end=text.find(L';',at+1);
        if (end==text.npos || end-at>14) { result+=text[at++]; continue; }
        const auto name=text.substr(at+1,end-at-1); uint32_t point=0;
        if (name==L"amp") point=L'&'; else if (name==L"quot") point=L'"'; else if (name==L"apos" || name==L"#39") point=L'\'';
        else if (name==L"lt") point=L'<'; else if (name==L"gt") point=L'>'; else if (name==L"nbsp") point=L' ';
        else if (name.starts_with(L"#")) {
            const bool hex=name.size()>2 && (name[1]==L'x' || name[1]==L'X');
            const auto digits=name.substr(hex ? 2 : 1); const uint32_t base=hex ? 16 : 10;
            for (const auto c : digits) {
                const int value=c>=L'0' && c<=L'9' ? c-L'0' : c>=L'a' && c<=L'f' ? c-L'a'+10 : c>=L'A' && c<=L'F' ? c-L'A'+10 : -1;
                if (value<0 || static_cast<uint32_t>(value)>=base || point>0x10ffff/base) { point=0; break; }
                point=point*base+value;
            }
        }
        else if (const auto* found=std::lower_bound(std::begin(letters),std::end(letters),name,[](const Letter& letter,std::wstring_view wanted) { return letter.name<wanted; });
                 found!=std::end(letters) && found->name==name) point=found->point;
        if (point<32 || point>0x10ffff || (point>=0xd800 && point<=0xdfff)) { result+=text[at++]; continue; }
        if (point<=0xffff || sizeof(wchar_t)==4) result+=static_cast<wchar_t>(point); // UTF-32 on Linux.
        else { point-=0x10000; result+=static_cast<wchar_t>(0xd800+(point>>10)); result+=static_cast<wchar_t>(0xdc00+(point&1023)); }
        at=end+1;
    }
    return result;
}
std::wstring plain(std::wstring_view html) {
    std::wstring text;
    for (size_t at=0;at<html.size();) {
        if (html[at]==L'<') { const auto end=tagEnd(html,at+1); if (end==html.npos) { text+=html.substr(at); break; } at=end+1; }
        else { const auto c=html[at++]; text+=iswspace(c) ? L' ' : c; }
    }
    return trim(entities(text));
}
std::optional<std::wstring> classText(std::wstring_view row,std::wstring_view key) {
    for (size_t at=0;(at=row.find(L'<',at))!=row.npos;) {
        const auto end=tagEnd(row,at+1); if (end==row.npos) return std::nullopt;
        size_t name_end=at+1; while (name_end<end && iswalnum(row[name_end])) ++name_end;
        const auto name=row.substr(at+1,name_end-at-1);
        if (!name.empty() && hasClass(row.substr(name_end,end-name_end),key)) {
            const auto close=row.find(L"</"+std::wstring(name),end+1);
            if (close==row.npos) return std::nullopt;
            return plain(row.substr(end+1,close-end-1));
        }
        at=end+1;
    }
    return std::nullopt;
}
std::wstring firstImage(std::wstring_view row) {
    const auto at=row.find(L"<img"); if (at==row.npos) return {};
    const auto end=tagEnd(row,at+4); if (end==row.npos) return {};
    auto image=entities(attr(row.substr(at+4,end-at-4),L"src"));
    return imageUrl(image) ? image : L"";
}
// The review summary's tooltip: "Very Positive<br>94% of the 1,234 user reviews for this game are positive."
void reviewSummary(std::wstring_view row,Item& item) {
    for (size_t at=0;(at=row.find(L'<',at))!=row.npos;) {
        const auto end=tagEnd(row,at+1); if (end==row.npos) return;
        const auto tag=row.substr(at+1,end-at-1);
        if (!hasClass(tag,L"search_review_summary")) { at=end+1; continue; }
        const auto summary=entities(attr(tag,L"data-tooltip-html"));
        const auto percent=summary.find(L'%');
        if (percent==summary.npos) return;
        size_t start=percent; while (start && iswdigit(summary[start-1])) --start;
        if (start==percent || percent-start>3) return;
        const int share=std::stoi(summary.substr(start,percent-start));
        if (share>100) return;
        item.review_percent=share;
        const auto of=summary.find(L" of the ",percent);
        if (of==summary.npos) return;
        uint64_t count=0; bool any=false;
        for (size_t i=of+8;i<summary.size() && count<=UINT32_MAX;++i) {
            const auto c=summary[i];
            if (c>=L'0' && c<=L'9') { count=count*10+static_cast<uint64_t>(c-L'0'); any=true; }
            else if (c!=L',' && c!=L'.') break;
        }
        if (any && count<=UINT32_MAX) item.review_count=static_cast<uint32_t>(count);
        return;
    }
}
std::string readPage(const std::filesystem::path& file) {
    std::error_code error; const auto size=std::filesystem::file_size(file,error);
    if (error || size>max_page) return {};
    std::string bytes(static_cast<size_t>(size),'\0'); std::ifstream input(file,std::ios::binary);
    if (!input.read(bytes.data(),static_cast<std::streamsize>(bytes.size()))) return {};
    return bytes;
}
bool freshPage(const std::filesystem::path& file) {
    std::error_code error; const auto stamp=std::filesystem::last_write_time(file,error);
    if (error) return false;
    const auto age=std::filesystem::file_time_type::clock::now()-stamp;
    return age>=decltype(age)::zero() && age<std::chrono::minutes(30);
}
std::optional<UpcomingPage> page(const std::filesystem::path& file,const std::wstring& url,int start,bool refresh,const Get& get,bool& stale) {
    auto saved=parseUpcomingSearch(readPage(file));
    if (saved && saved->start!=start) saved.reset();
    if (saved && !refresh && freshPage(file)) return saved;
    HttpBudget budget(3500); const auto response=get(url,L"",max_page);
    const std::string bytes(response.body.begin(),response.body.end());
    auto result=response.status==200 ? parseUpcomingSearch(bytes) : std::nullopt;
    if (result && result->start==start) {
        if (!httpCancelled()) atomic_file::write(file,bytes);
        return result;
    }
    stale=bool(saved); return saved;
}
int dateKey(const ReleaseDate& date) { return date.year*10000+date.month*100+date.day; }
int key(std::chrono::sys_days day) {
    const std::chrono::year_month_day d{day};
    return int(d.year())*10000+unsigned(d.month())*100+unsigned(d.day());
}
std::chrono::sys_days day(int ymd) {
    return std::chrono::year_month_day{std::chrono::year(ymd/10000),std::chrono::month(ymd/100%100),std::chrono::day(ymd%100)};
}
}

std::optional<UpcomingPage> parseUpcomingSearch(std::string_view bytes) {
    const auto root=json::parse(bytes,max_page);
    const auto* success=root ? root->get("success") : nullptr;
    const auto* source=root ? root->get("results_html") : nullptr;
    const auto* total=root ? root->get("total_count") : nullptr;
    const auto* start=root ? root->get("start") : nullptr;
    if (!success || !(success->flag || success->intOr()==1) || !source || source->type!=json::Value::Type::string ||
        !total || total->intOr(-1)<0 || !start || start->intOr(-1)<0) return std::nullopt;
    UpcomingPage result; result.total=total->intOr(); result.start=start->intOr();
    const auto html=text_encoding::wide(source->text);
    if (html.empty() && !source->text.empty()) return std::nullopt;
    std::unordered_set<uint32_t> seen;
    for (size_t at=0;(at=html.find(L"<a",at))!=html.npos;) {
        if (at+2>=html.size() || !iswspace(html[at+2])) { at+=2; continue; }
        const auto end=tagEnd(html,at+2); if (end==html.npos) return std::nullopt;
        const auto tag=std::wstring_view(html).substr(at+2,end-at-2);
        if (!hasClass(tag,L"search_result_row")) { at=end+1; continue; }
        const auto close=html.find(L"</a>",end+1); if (close==html.npos) return std::nullopt;
        const auto content=std::wstring_view(html).substr(end+1,close-end-1); at=close+4;
        const auto id=attr(tag,L"data-ds-appid");
        if (id.empty() || id.size()>10 || id.find_first_not_of(L"0123456789")!=id.npos) continue;
        const auto numeric=std::stoull(id); if (!numeric || numeric>INT32_MAX || !seen.insert(static_cast<uint32_t>(numeric)).second) continue;
        const auto title=classText(content,L"title"), date=classText(content,L"search_released");
        if (!title || title->empty() || !date) return std::nullopt; // Markup drift must not become an empty successful cache.
        Item item; item.app_id=static_cast<uint32_t>(numeric); item.title=title->substr(0,240);
        item.release=parseReleaseDate(*date); item.source=L"Steam";
        item.url=L"https://store.steampowered.com/app/"+id+L"/"; item.image=firstImage(content);
        reviewSummary(content,item);
        result.items.push_back(std::move(item));
        if (result.items.size()>200) return std::nullopt;
    }
    if (result.items.empty() && result.start<result.total) return std::nullopt;
    return result;
}

std::wstring plainText(std::wstring_view html) { return plain(html); }

Feed calendar(std::vector<Item> found,int today,std::string_view chip) {
    const auto now=day(today); const int month=today/100, last=key(now+std::chrono::days(near_days)), first=key(now-std::chrono::days(near_days-1));
    const auto after=[](int ym,int months) { const int total=ym/100*12+ym%100-1+months; return total/12*100+total%12+1; };
    // One entry a game: the released row over an outdated coming-soon one, a day over "2027", with the best place among the wanted.
    std::vector<Item> games; std::unordered_map<uint32_t,size_t> known;
    for (auto& item : found) {
        if (!item.app_id) continue;
        const auto [at,added]=known.try_emplace(item.app_id,games.size());
        if (added) { games.push_back(std::move(item)); continue; }
        auto& kept=games[at->second];
        if (item.rank && (!kept.rank || item.rank<kept.rank)) kept.rank=item.rank;
        const auto better=[](const ReleaseDate& d) { return d.recent ? 2 : d.precision==ReleasePrecision::day ? 1 : 0; };
        if (better(item.release)>better(kept.release)) { item.rank=kept.rank; kept=std::move(item); }
    }
    // The month its date ends in, for what has no day: a quarter and a year belong to their last one.
    const auto ends=[](const ReleaseDate& d) { return d.year*100+(d.precision==ReleasePrecision::year ? 12 : d.precision==ReleasePrecision::quarter ? d.month+2 : d.month); };
    const auto dated=[](const Item& item) { return item.release.precision==ReleasePrecision::day; };
    std::map<std::string,std::vector<const Item*>> pages;
    const int horizon=after(month,month_chips);
    for (const auto& item : games) {
        const auto& date=item.release;
        if (date.recent) { if (dated(item) && dateKey(date)>=first && dateKey(date)<=today) pages["recent"].push_back(&item); continue; }
        if (date.precision==ReleasePrecision::unknown) {
            if (item.rank) { pages["undated"].push_back(&item); pages["wanted"].push_back(&item); }
            continue;
        }
        if (dated(item) ? dateKey(date)<today : ends(date)<month) continue; // The date has passed: a page nobody corrected.
        if (item.rank) pages["wanted"].push_back(&item);
        const int in=ends(date); const bool monthly=dated(item) || date.precision==ReleasePrecision::month;
        if (dated(item) ? dateKey(date)<=last : monthly && in==month) pages["near"].push_back(&item);
        if (!monthly || in>horizon) pages["later"].push_back(&item);
        else if (in>month) pages[std::to_string(in/100)+(in%100<10 ? "-0" : "-")+std::to_string(in%100)].push_back(&item);
    }
    std::vector<std::string> order{"near","wanted"};
    for (const auto& [name,list] : pages) { (void)list; if (name[0]>='0' && name[0]<='9') order.push_back(name); }
    for (const auto* name : {"later","undated","recent"}) order.emplace_back(name);
    Feed feed;
    for (const auto& name : order) if (const auto at=pages.find(name); at!=pages.end()) feed.chips.push_back({name,std::min(at->second.size(),feed_limit)});
    if (feed.chips.empty()) return feed;
    feed.chip=feed.chips.front().key;
    for (const auto& one : feed.chips) if (one.key==chip) feed.chip=one.key;
    auto list=std::move(pages[feed.chip]);
    // The wanted first, then in the order Steam gave them, a few a day before many of one.
    std::stable_sort(list.begin(),list.end(),[](const auto* a,const auto* b) { return (a->rank ? a->rank : INT32_MAX)<(b->rank ? b->rank : INT32_MAX); });
    std::vector<const Item*> chosen;
    if (list.size()<=feed_limit) chosen=std::move(list);
    else {
        std::map<int,int> taken; std::vector<bool> used(list.size(),false);
        for (int a_day=1;chosen.size()<feed_limit;++a_day) for (size_t i=0;i<list.size() && chosen.size()<feed_limit;++i) {
            if (used[i]) continue;
            auto& count=taken[dated(*list[i]) ? dateKey(list[i]->release) : 0];
            if (!list[i]->rank && count>=a_day) continue;
            ++count; used[i]=true; chosen.push_back(list[i]);
        }
    }
    const bool wanted=feed.chip=="wanted" || feed.chip=="undated", recent=feed.chip=="recent";
    if (!wanted) std::stable_sort(chosen.begin(),chosen.end(),[&](const auto* a,const auto* b) {
        const auto when=[&](const Item& item) { return dated(item) ? dateKey(item.release) : ends(item.release)*100+(item.release.precision==ReleasePrecision::month ? 97 : item.release.precision==ReleasePrecision::quarter ? 98 : 99); };
        return recent ? when(*a)>when(*b) : when(*a)<when(*b);
    });
    for (const auto* item : chosen) feed.items.push_back(*item);
    return feed;
}

Feed loadUpcoming(const std::filesystem::path& cache,bool refresh,const Get& get,std::string_view chip) {
    const auto now=system_info::localTime(); const int today=now.year*10000+now.month*100+now.day;
    // Stable English source dates; the renderer localizes their structured values.
    struct Source { const wchar_t* key; const wchar_t* filter; int pages; };
    static constexpr Source sources[]={{L"wanted",L"popularwishlist",5},{L"popular",L"popularcomingsoon",2},{L"new",L"popularnew",4}};
    std::vector<Item> found; int available=0; bool partial=false,stale=false;
    HttpBudget budget(30000);
    for (const auto& source : sources) for (int index=0;index<source.pages;++index) {
        if (httpCancelled()) return {};
        const int start=index*page_size; bool old=false;
        const auto file=cache/(L"calendar-v2-"+std::wstring(source.key)+L"-"+std::to_wstring(start)+L".json");
        const auto url=L"https://store.steampowered.com/search/results/?query&start="+std::to_wstring(start)+L"&count=100&dynamic_data=&filter="+
            source.filter+L"&category1=998&infinite=1&cc=pl&l=english";
        auto data=page(file,url,start,refresh,get,old);
        if (!data) { partial=true; break; }
        ++available; stale=stale || old; partial=partial || old;
        int place=start;
        for (auto& item : data->items) {
            ++place;
            if (&source==&sources[0]) item.rank=place;
            item.release.recent=&source==&sources[2];
            found.push_back(std::move(item));
        }
        if (start+page_size>=data->total) break;
    }
    auto result=calendar(std::move(found),today,chip);
    result.unavailable=available==0; result.stale=stale; result.partial=partial && available;
    return result;
}
}
