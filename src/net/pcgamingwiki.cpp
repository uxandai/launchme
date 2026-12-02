#include "pcgamingwiki.hpp"
#include "json.hpp"
#include "url_encoding.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>
#include <sstream>

namespace pcgamingwiki {
namespace {

std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return std::string(s.substr(a, b - a));
}

// Strips simple MediaWiki markup like [[Unreal Engine 5|UE5]] or {{ref|...}} from a single field value.
std::string cleanWikiValue(std::string_view raw) {
    std::string out;
    int brace_depth = 0;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (i + 1 < raw.size() && raw[i] == '{' && raw[i + 1] == '{') { ++brace_depth; ++i; continue; }
        if (i + 1 < raw.size() && raw[i] == '}' && raw[i + 1] == '}' && brace_depth > 0) { --brace_depth; ++i; continue; }
        if (brace_depth > 0) continue;
        if (i + 1 < raw.size() && raw[i] == '[' && raw[i + 1] == '[') {
            const size_t close = raw.find("]]", i + 2);
            if (close != std::string_view::npos) {
                const auto inner = raw.substr(i + 2, close - (i + 2));
                const size_t bar = inner.rfind('|');
                out.append(bar != std::string_view::npos ? inner.substr(bar + 1) : inner);
                i = close + 1;
                continue;
            }
        }
        if (raw[i] == '<') {
            const size_t close = raw.find('>', i + 1);
            if (close != std::string_view::npos) { i = close; continue; }
        }
        out.push_back(raw[i]);
    }
    return trim(out);
}

std::string findWikiParam(std::string_view wikitext, std::string_view key_lower) {
    size_t pos = 0;
    while (pos < wikitext.size()) {
        size_t eol = wikitext.find('\n', pos);
        if (eol == std::string_view::npos) eol = wikitext.size();
        const auto line = wikitext.substr(pos, eol - pos);
        pos = eol < wikitext.size() ? eol + 1 : eol;
        const size_t bar = line.find('|');
        const size_t eq = bar != std::string_view::npos ? line.find('=', bar + 1) : std::string_view::npos;
        if (bar == std::string_view::npos || eq == std::string_view::npos) continue;
        const std::string k = ascii_text::lower(trim(line.substr(bar + 1, eq - bar - 1)));
        if (k == key_lower) {
            return cleanWikiValue(line.substr(eq + 1));
        }
    }
    return {};
}

std::vector<SaveFolder> parseSaveFolders(std::string_view wikitext) {
    std::vector<SaveFolder> out;
    size_t pos = 0;
    const std::string marker = "{{Game data/saves|";
    std::string low = ascii_text::lower(wikitext);
    const std::string low_marker = ascii_text::lower(marker);
    while ((pos = low.find(low_marker, pos)) != std::string::npos) {
        const size_t start = pos + marker.size();
        const size_t end = wikitext.find("}}", start);
        if (end == std::string_view::npos) break;
        const auto body = wikitext.substr(start, end - start);
        const size_t sep = body.find('|');
        if (sep != std::string_view::npos) {
            const std::string platform = trim(body.substr(0, sep));
            std::string path = trim(body.substr(sep + 1));
            if (const size_t sep2 = path.find('|'); sep2 != std::string::npos) path = trim(path.substr(0, sep2));
            if (!platform.empty() && !path.empty() && out.size() < 8) {
                out.push_back({text_encoding::wideLenient(platform), text_encoding::wideLenient(path)});
            }
        }
        pos = end + 2;
    }
    return out;
}

std::string supportString(Support s) {
    switch (s) {
    case Support::full: return "full";
    case Support::limited: return "limited";
    case Support::with_fix: return "with_fix";
    default: return "unknown";
    }
}

Support supportFromCache(std::string_view s) {
    if (s == "full") return Support::full;
    if (s == "limited") return Support::limited;
    if (s == "with_fix") return Support::with_fix;
    return Support::unknown;
}

std::string jsonEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c >= 0x20) out.push_back(static_cast<char>(c));
            break;
        }
    }
    return out;
}

std::wstring buildPageUrl(const std::wstring& title) {
    if (title.empty()) return {};
    std::wstring slug = title;
    std::replace(slug.begin(), slug.end(), L' ', L'_');
    return L"https://www.pcgamingwiki.com/wiki/" + url_encoding::component(slug);
}

HttpResponse defaultGet(const std::wstring& url) {
    return httpGet(url, L"Accept: application/json\r\nUser-Agent: Launchme/1.0 (https://github.com/uxandai/launchme)\r\n", 2u * 1024u * 1024u);
}

} // namespace

Support parseSupport(std::string_view value) {
    const std::string low = ascii_text::lower(trim(value));
    if (low == "true" || low == "always on" || low == "native") return Support::full;
    if (low == "limited") return Support::limited;
    if (low == "hackable" || low == "with fix" || low == "workaround") return Support::with_fix;
    return Support::unknown;
}

Facts parseWikitext(std::string_view wikitext, uint64_t page_id, std::wstring page_title) {
    Facts f;
    f.page_id = page_id;
    f.page_title = std::move(page_title);
    f.page_url = buildPageUrl(f.page_title);
    f.hdr = parseSupport(findWikiParam(wikitext, "hdr"));
    f.ultrawide = parseSupport(findWikiParam(wikitext, "ultrawide"));
    f.high_fps = parseSupport(findWikiParam(wikitext, "high frame rate"));
    if (f.high_fps == Support::unknown) f.high_fps = parseSupport(findWikiParam(wikitext, "120+ fps"));
    f.controller = parseSupport(findWikiParam(wikitext, "controller support"));
    if (f.controller == Support::unknown) f.controller = parseSupport(findWikiParam(wikitext, "full controller"));
    f.engine = text_encoding::wideLenient(findWikiParam(wikitext, "engine"));
    f.direct3d = text_encoding::wideLenient(findWikiParam(wikitext, "direct3d versions"));
    f.vulkan = text_encoding::wideLenient(findWikiParam(wikitext, "vulkan versions"));
    f.save_folders = parseSaveFolders(wikitext);
    f.version = parse_version;
    f.fetched_at = unix_time::now();
    return f;
}

std::optional<Facts> loadCache(const std::filesystem::path& file, uint64_t now_unix) {
    const auto text = file_io::readText(file, 256 * 1024);
    if (text.empty()) return std::nullopt;
    const auto parsed = json::parse(text);
    if (!parsed || parsed->type != json::Value::Type::object) return std::nullopt;
    const auto num = [&](const char* k) -> uint64_t {
        const auto* v = parsed->get(k);
        return v && v->type == json::Value::Type::number && v->numeric >= 0 ? static_cast<uint64_t>(v->numeric) : 0;
    };
    const auto str = [&](const char* k) -> std::string {
        const auto* v = parsed->get(k);
        return v && v->type == json::Value::Type::string ? v->text : std::string{};
    };
    if (num("version") != parse_version) return std::nullopt;
    const uint64_t fetched = num("fetched_at");
    if (fetched && now_unix > fetched && now_unix - fetched > cache_ttl_seconds) return std::nullopt;
    Facts f;
    f.page_id = num("page_id");
    f.page_title = text_encoding::wideLenient(str("page_title"));
    f.page_url = text_encoding::wideLenient(str("page_url"));
    f.hdr = supportFromCache(str("hdr"));
    f.ultrawide = supportFromCache(str("ultrawide"));
    f.high_fps = supportFromCache(str("high_fps"));
    f.controller = supportFromCache(str("controller"));
    f.engine = text_encoding::wideLenient(str("engine"));
    f.direct3d = text_encoding::wideLenient(str("direct3d"));
    f.vulkan = text_encoding::wideLenient(str("vulkan"));
    f.version = parse_version;
    f.fetched_at = fetched;
    if (const auto* saves = parsed->get("save_folders"); saves && saves->type == json::Value::Type::array) {
        for (const auto& item : saves->elements) {
            const auto* p = item.get("platform");
            const auto* d = item.get("path");
            if (p && d && p->type == json::Value::Type::string && d->type == json::Value::Type::string) {
                f.save_folders.push_back({text_encoding::wideLenient(p->text), text_encoding::wideLenient(d->text)});
            }
        }
    }
    return f;
}

bool saveCache(const std::filesystem::path& file, const Facts& f) {
    std::ostringstream out;
    out << "{\n"
        << "  \"version\": " << f.version << ",\n"
        << "  \"fetched_at\": " << f.fetched_at << ",\n"
        << "  \"page_id\": " << f.page_id << ",\n"
        << "  \"page_title\": \"" << jsonEscape(text_encoding::utf8Lenient(f.page_title)) << "\",\n"
        << "  \"page_url\": \"" << jsonEscape(text_encoding::utf8Lenient(f.page_url)) << "\",\n"
        << "  \"hdr\": \"" << supportString(f.hdr) << "\",\n"
        << "  \"ultrawide\": \"" << supportString(f.ultrawide) << "\",\n"
        << "  \"high_fps\": \"" << supportString(f.high_fps) << "\",\n"
        << "  \"controller\": \"" << supportString(f.controller) << "\",\n"
        << "  \"engine\": \"" << jsonEscape(text_encoding::utf8Lenient(f.engine)) << "\",\n"
        << "  \"direct3d\": \"" << jsonEscape(text_encoding::utf8Lenient(f.direct3d)) << "\",\n"
        << "  \"vulkan\": \"" << jsonEscape(text_encoding::utf8Lenient(f.vulkan)) << "\",\n"
        << "  \"save_folders\": [";
    for (size_t i = 0; i < f.save_folders.size(); ++i) {
        if (i) out << ",";
        out << "{\"platform\":\"" << jsonEscape(text_encoding::utf8Lenient(f.save_folders[i].platform))
            << "\",\"path\":\"" << jsonEscape(text_encoding::utf8Lenient(f.save_folders[i].path)) << "\"}";
    }
    out << "]\n}\n";
    return atomic_file::writeDurable(file, out.str());
}

std::optional<Facts> fetch(uint32_t steam_app_id, std::wstring_view title,
                           const std::filesystem::path& cache_file,
                           Transport transport) {
    const uint64_t now = unix_time::now();
    if (!cache_file.empty()) {
        if (auto cached = loadCache(cache_file, now)) return cached;
    }
    const auto get = transport ? transport : Transport(defaultGet);
    std::wstring resolved_title;
    uint64_t resolved_id = 0;

    // 1. Exact Steam AppID lookup via PCGamingWiki Cargo API.
    if (steam_app_id > 0) {
        const std::wstring url = L"https://www.pcgamingwiki.com/w/api.php?action=cargoquery&tables=Infobox_game"
                                 L"&fields=Infobox_game._pageName=Page,Infobox_game._pageID=PageID"
                                 L"&where=Infobox_game.Steam_AppID%20HOLDS%20%22" + std::to_wstring(steam_app_id) + L"%22&format=json";
        const auto resp = get(url);
        if (resp.status == 200 && !resp.body.empty()) {
            const std::string body(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
            if (const auto root = json::parse(body)) {
                if (const auto* rows = root->get("cargoquery"); rows && rows->type == json::Value::Type::array && !rows->elements.empty()) {
                    if (const auto* row = rows->elements.front().get("title")) {
                        if (const auto* page = row->get("Page"); page && page->type == json::Value::Type::string)
                            resolved_title = text_encoding::wideLenient(page->text);
                        if (const auto* pid = row->get("PageID"); pid && pid->type == json::Value::Type::string) {
                            try { resolved_id = std::stoull(pid->text); } catch (...) {}
                        }
                    }
                }
            }
        }
    }

    // 2. Fallback title search.
    if (resolved_title.empty() && !title.empty()) {
        const std::wstring url = L"https://www.pcgamingwiki.com/w/api.php?action=query&list=search&srlimit=1&srsearch=" +
                                 url_encoding::component(title) + L"&format=json";
        const auto resp = get(url);
        if (resp.status == 200 && !resp.body.empty()) {
            const std::string body(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
            if (const auto root = json::parse(body)) {
                if (const auto* q = root->get("query")) {
                    if (const auto* list = q->get("search"); list && list->type == json::Value::Type::array && !list->elements.empty()) {
                        const auto& hit = list->elements.front();
                        if (const auto* t = hit.get("title"); t && t->type == json::Value::Type::string)
                            resolved_title = text_encoding::wideLenient(t->text);
                        if (const auto* pid = hit.get("pageid"); pid && pid->type == json::Value::Type::number)
                            resolved_id = static_cast<uint64_t>(pid->numeric);
                    }
                }
            }
        }
    }

    if (resolved_title.empty()) return std::nullopt;

    // 3. Fetch wikitext revision and parse bare facts.
    const std::wstring wiki_url = L"https://www.pcgamingwiki.com/w/api.php?action=parse&prop=wikitext&format=json&page=" +
                                  url_encoding::component(resolved_title);
    const auto resp = get(wiki_url);
    if (resp.status != 200 || resp.body.empty()) return std::nullopt;
    const std::string body(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
    const auto root = json::parse(body);
    if (!root) return std::nullopt;
    const auto* parse = root->get("parse");
    if (!parse) return std::nullopt;
    const auto* wt = parse->get("wikitext");
    const auto* raw = wt ? wt->get("*") : nullptr;
    if (!raw || raw->type != json::Value::Type::string) return std::nullopt;
    if (!resolved_id) {
        if (const auto* pid = parse->get("pageid"); pid && pid->type == json::Value::Type::number)
            resolved_id = static_cast<uint64_t>(pid->numeric);
    }

    Facts facts = parseWikitext(raw->text, resolved_id, resolved_title);
    if (!cache_file.empty()) saveCache(cache_file, facts);
    return facts;
}

std::vector<std::wstring> factChips(const Facts& facts) {
    std::vector<std::wstring> chips;
    const auto pushSupport = [&](Support s, const wchar_t* label) {
        if (s == Support::full) chips.emplace_back(label);
        else if (s == Support::with_fix) chips.emplace_back(std::wstring(label) + L" (fix)");
        else if (s == Support::limited) chips.emplace_back(std::wstring(label) + L" (" + std::wstring(tr(L"częściowo")) + L")");
    };
    pushSupport(facts.hdr, L"HDR");
    pushSupport(facts.ultrawide, L"Ultrawide");
    pushSupport(facts.high_fps, L"120+ FPS");
    pushSupport(facts.controller, tr(L"Pad"));
    if (!facts.engine.empty() && facts.engine.size() <= 32) chips.push_back(facts.engine);
    return chips;
}

} // namespace pcgamingwiki
