#include "recomp_catalog.hpp"
#include "../net/http.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "game_index.hpp"

#include <algorithm>
#include <cwctype>
#include <tuple>

namespace recomp {
namespace fs = std::filesystem;
namespace {
using text_encoding::wideLenient;

std::string str(const json::Value& value, std::string_view name, size_t limit = 4096) {
    const auto* found = value.get(name);
    if (!found || found->type != json::Value::Type::string) return {};
    return found->text.size() > limit ? std::string{} : found->text;
}
std::wstring wstr(const json::Value& value, std::string_view name, size_t limit = 16384) { return wideLenient(str(value, name, limit)); }
// Descriptions come from projects' pages: their Markdown marks (_name_, **name**, `name`, [name](link)) are not text.
std::wstring prose(const json::Value& value, std::string_view name) {
    const auto text = wstr(value, name);
    const auto word = [](wchar_t c) { return c && (std::iswalnum(c) || c > 127); };
    std::wstring out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i], before = i ? text[i - 1] : 0, after = i + 1 < text.size() ? text[i + 1] : 0;
        if (c == L'`') continue;
        if (c == L'*' && (word(before) || word(after) || before == L'*' || after == L'*')) continue;
        if (c == L'_' && word(before) != word(after)) continue; // snake_case keeps its own.
        if (c == L'#' && (!before || before == L'\n' || before == L'#') && (after == L'#' || after == L' ')) continue;
        if (c == L'[') if (const auto close = text.find(L"](", i); close != text.npos && text.find(L'\n', i) > close) if (const auto end = text.find(L')', close); end != text.npos) {
            out.append(text, i + 1, close - i - 1);
            i = end;
            continue;
        }
        if (c == L' ' && (out.empty() || out.back() == L'\n')) continue;
        out += c;
    }
    return out;
}
bool flag(const json::Value& value, std::string_view name) {
    const auto* found = value.get(name);
    return found && found->type == json::Value::Type::boolean && found->flag;
}
uint64_t count(const json::Value& value, std::string_view name) {
    const auto* found = value.get(name);
    return found && found->type == json::Value::Type::number && found->numeric > 0 && found->numeric < 1e15 ? static_cast<uint64_t>(found->numeric) : 0;
}
// Pictures come only from the catalogue's own hosts.
std::string picture(const json::Value& value, std::string_view name) {
    auto url = str(value, name, 1024);
    return url.starts_with("https://recompstore.com/") || url.starts_with("https://recomplauncher.com/") ? url : std::string{};
}
bool sha(std::string_view text) {
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
bool fileName(std::string_view name) {
    return !name.empty() && name.size() < 256 && name != "." && name != ".." &&
           std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == '/' || c == '\\' || c == ':' || c == '"' || c == '<' || c == '>' || c == '|' || c == '?' || c == '*'; });
}

bool easySetup(const json::Value& manifest) {
    const auto* inputs = manifest.get("inputs");
    const auto* prepare = manifest.get("prepare");
    return (inputs && !inputs->elements.empty()) || (prepare && prepare->type == json::Value::Type::object) || manifest.get("game");
}

Build buildOf(const json::Value& entry, const char* system) {
    Build build;
    build.tag = str(entry, "tag", 200);
    if (auto own = str(entry, std::string(system) + "_tag", 200); !own.empty()) build.tag = std::move(own);
    if (const auto* assets = entry.get("assets")) build.pattern = str(*assets, system, 300);
    if (const auto* files = entry.get("files")) if (const auto* file = files->get(system)) {
        build.file = str(*file, "name", 300);
        build.sha256 = ascii_text::lower(str(*file, "sha256", 80));
        build.scan = str(*file, "scan", 20);
        if (!fileName(build.file)) build.file.clear();
        if (!sha(build.sha256)) build.sha256.clear();
    }
    const json::Value* manifest = nullptr;
    if (const auto* own = entry.get("launcher_for")) manifest = own->get(system);
    if (!manifest) manifest = entry.get("launcher");
    if (build.present() && manifest && manifest->type == json::Value::Type::object) {
        build.manifest = json::serialize(*manifest);
        build.easy = easySetup(*manifest);
    }
    return build;
}

std::string escapePath(std::string_view text) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
        else { out += '%'; out += digits[c >> 4]; out += digits[c & 15]; }
    }
    return out;
}
bool repository(std::string_view repo) {
    const auto slash = repo.find('/');
    return slash != repo.npos && slash > 0 && slash + 1 < repo.size() && repo.size() < 200 && repo.find("..") == repo.npos &&
           std::all_of(repo.begin(), repo.end(), [](unsigned char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '/'; });
}
}

bool validId(std::string_view id) {
    return !id.empty() && id.size() <= 120 && id.front() != '.' && id.front() != '-' && id.back() != '.' &&
           std::all_of(id.begin(), id.end(), [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'; });
}

const App* Catalog::find(const std::string& id) const {
    const auto found = index.find(id);
    return found == index.end() ? nullptr : &apps[found->second];
}
std::wstring Catalog::originName(const std::string& id) const {
    for (const auto& [key, name] : origins) if (key == id) return name;
    return wideLenient(id);
}

std::optional<Catalog> parseCatalog(std::string_view bytes) {
    const auto root = json::parse(bytes, max_catalog);
    if (!root || root->type != json::Value::Type::object) return {};
    const auto* apps = root->get("apps");
    if (!apps || apps->type != json::Value::Type::array || apps->elements.empty()) return {};
    Catalog result;
    result.updated = str(*root, "updated", 64);
    if (const auto* origins = root->get("origins")) for (const auto& origin : origins->elements)
        if (auto id = str(origin, "id", 32), name = str(origin, "name", 64); !id.empty() && !name.empty()) result.origins.emplace_back(id, wideLenient(name));
    if (const auto* titles = root->get("titles")) for (const auto& title : titles->elements) {
        const auto id = str(title, "id", 200);
        auto pick = str(title, "pick", 200);
        if (id.empty()) continue;
        if (pick.starts_with("pc:")) result.picks[id] = pick.substr(3);
        result.titles[id] = wstr(title, "name", 300);
    }
    if (const auto* banner = root->get("banner")) for (const auto& id : banner->elements) if (id.type == json::Value::Type::string) result.featured.push_back(id.text);
    result.apps.reserve(apps->elements.size());
    for (const auto& entry : apps->elements) {
        App app;
        app.id = str(entry, "id", 120);
        app.name = wstr(entry, "name", 300);
        app.repo = str(entry, "repo", 200);
        if (!validId(app.id) || app.name.empty() || !repository(app.repo) || result.index.contains(app.id)) continue;
        app.host = str(entry, "host", 40);
        app.game = wstr(entry, "game", 300);
        app.author = wstr(entry, "author", 200);
        app.origin = str(entry, "origin", 32);
        if (auto tid = str(entry, "title_id", 16); tid.size() == 8 && std::all_of(tid.begin(), tid.end(), [](unsigned char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); })) {
            for (char& c : tid) if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
            app.title_id = std::move(tid);
        }
        app.achievements_folder = str(entry, "achievements_folder", 260);
        app.version = str(entry, "version", 80);
        app.size = str(entry, "size", 40);
        app.updated = str(entry, "released_at", 40);
        if (app.updated.empty()) app.updated = str(entry, "released", 40);
        app.added = str(entry, "added", 40);
        app.description = prose(entry, "description");
        if (app.description.empty()) app.description = prose(entry, "blurb");
        app.needs = prose(entry, "needs");
        app.note = prose(entry, "player_note");
        app.license = wstr(entry, "license", 200);
        if (const auto* steps = entry.get("setup_steps")) for (const auto& step : steps->elements)
            if (step.type == json::Value::Type::string && app.steps.size() < 12) app.steps.push_back(wideLenient(step.text));
        app.genre = str(entry, "genre", 40);
        if (const auto* about = entry.get("about"); about && about->type == json::Value::Type::object) {
            app.summary = prose(*about, "summary");
            app.developer = wstr(*about, "developer", 300);
            app.publisher = wstr(*about, "publisher", 300);
            app.released = str(*about, "released", 40);
            app.rating = static_cast<int>(std::min<uint64_t>(100, count(*about, "rating")));
            if (const auto* genres = about->get("genres")) for (const auto& genre : genres->elements)
                if (genre.type == json::Value::Type::string) app.genres += (app.genres.empty() ? L"" : L", ") + wideLenient(genre.text);
        }
        app.downloads = count(entry, "downloads");
        app.stars = count(entry, "stars");
        app.cover = picture(entry, "cover"); app.hero = picture(entry, "hero"); app.logo = picture(entry, "logo"); app.icon = picture(entry, "icon");
        app.group = str(entry, "title", 200);
        if (const auto* order = entry.get("order"); order && order->type == json::Value::Type::number) app.order = static_cast<int>(std::clamp(order->numeric, 0.0, 1e6));
        app.windows = buildOf(entry, "windows");
        app.gnu = buildOf(entry, "linux");
        app.mac = buildOf(entry, "macos");
        app.soon = flag(entry, "soon");
        app.handheld = entry.get("handheld") && flag(entry, "handheld");
        const auto* ai = entry.get("ai");
        app.ai = ai && ai->type == json::Value::Type::object;
        app.search = game_index::fold(app.name + L' ' + app.game + L' ' + app.author);
        result.index.emplace(app.id, result.apps.size());
        result.apps.push_back(std::move(app));
    }
    if (result.apps.empty()) return {};
    return result;
}

std::optional<Catalog> parseList(std::string_view bytes) {
    static constexpr std::pair<std::string_view, const char*> consoles[]{{"Xbox 360", "x360"}, {"Xbox", "xbox"}, {"PS1", "ps1"}, {"PS2", "ps2"}, {"PS3", "ps3"}, {"PS4", "ps4"}, {"PSP", "psp"},
        {"N64", "n64"}, {"GameCube", "gc"}, {"Wii", "wii"}, {"Wii U", "wiiu"}, {"Switch", "switch"}};
    const auto root = json::parse(bytes, max_catalog);
    if (!root || root->type != json::Value::Type::array) return {};
    Catalog result;
    for (const auto& entry : root->elements) {
        App app;
        app.stage = str(entry, "stage", 40);
        if (app.stage != "Working" && app.stage != "Beta" && app.stage != "Early") continue; // Offline, taken down.
        const auto url = str(entry, "url", 300);
        for (const auto& [start, host] : {std::pair<std::string_view, const char*>{"https://github.com/", ""}, {"https://gitlab.com/", "gitlab"}})
            if (url.starts_with(start)) { app.repo = url.substr(start.size()); app.host = host; }
        while (app.repo.ends_with('/')) app.repo.pop_back();
        if (app.repo.ends_with(".git")) app.repo.resize(app.repo.size() - 4);
        app.id = "list-" + str(entry, "id", 110);
        app.name = wstr(entry, "project", 300); app.game = wstr(entry, "game", 300);
        if (app.name.empty()) app.name = app.game;
        if (!validId(app.id) || app.id == "list-" || app.name.empty() || !repository(app.repo) || std::count(app.repo.begin(), app.repo.end(), '/') != 1 || result.index.contains(app.id)) continue;
        if (const auto* systems = entry.get("platforms")) for (const auto& system : systems->elements) {
            const auto add = [&](System value) { if (std::find(app.listed.begin(), app.listed.end(), value) == app.listed.end()) app.listed.push_back(value); };
            if (system.text == "Windows") add(System::windows);
            else if (system.text == "Linux" || system.text == "SteamOS" || system.text == "Steam Deck") add(System::gnu_linux);
            else if (system.text == "macOS") add(System::mac);
        }
        if (app.listed.empty()) continue; // Phones, browsers and consoles.
        app.origin = "other";
        const auto console = str(entry, "console", 40);
        for (const auto& [name, id] : consoles) if (console == name) app.origin = id;
        app.author = wideLenient(app.repo.substr(0, app.repo.find('/')));
        app.description = prose(entry, "note");
        app.added = str(entry, "added", 40);
        app.search = game_index::fold(app.name + L' ' + app.game + L' ' + app.author);
        result.index.emplace(app.id, result.apps.size());
        result.apps.push_back(std::move(app));
    }
    if (result.apps.empty()) return {};
    return result;
}

void merge(Catalog& into, Catalog more) {
    std::set<std::string> projects;
    std::map<std::wstring, size_t> games; // Console and name → a port of that game.
    const auto key = [](const App& app) { return wideLenient(app.origin) + L'|' + game_index::fold(app.title()); };
    for (size_t i = 0; i < into.apps.size(); ++i) { projects.insert(ascii_text::lower(into.apps[i].repo)); games.emplace(key(into.apps[i]), i); }
    for (auto& app : more.apps) {
        if (into.index.contains(app.id) || !projects.insert(ascii_text::lower(app.repo)).second) continue;
        if (const auto known = games.find(key(app)); known != games.end()) {
            auto& other = into.apps[known->second];
            if (other.group.empty()) other.group = "game-" + other.id;
            app.group = other.group; app.genre = other.genre;
            app.cover = other.cover; app.hero = other.hero; app.logo = other.logo;
        } else games.emplace(key(app), into.apps.size());
        into.index.emplace(app.id, into.apps.size());
        into.apps.push_back(std::move(app));
    }
}

std::optional<System> systemFor(const App& app, System host) {
    if (app.build(host).present()) return host;
    if (host != System::windows && app.windows.present()) return System::windows;
    return {};
}
bool listedFor(const App& app, System host) {
    return std::any_of(app.listed.begin(), app.listed.end(), [&](System system) { return system == host || system == System::windows; });
}
bool blocked(const Build& build) { return build.scan == "red"; }

std::wstring projectUrl(const App& app) {
    if (!repository(app.repo)) return {};
    return (app.host == "gitlab" ? L"https://gitlab.com/" : L"https://github.com/") + wideLenient(app.repo);
}
std::wstring downloadUrl(const App& app, const Build& build, const std::string& file) {
    if (!repository(app.repo) || !fileName(file) || build.tag.empty()) return {};
    if (!app.host.empty() && app.host != "gitlab" && app.host != "github") return {};
    // A tag may hold a slash ("release/1.2"): GitHub takes it as %2F.
    const auto base = projectUrl(app);
    return app.host == "gitlab" ? base + L"/-/releases/" + wideLenient(escapePath(build.tag)) + L"/downloads/" + wideLenient(escapePath(file)) :
                                  base + L"/releases/download/" + wideLenient(escapePath(build.tag)) + L"/" + wideLenient(escapePath(file));
}

bool matches(std::string_view pattern, std::string_view name) {
    size_t p = 0, n = 0, star = pattern.npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && pattern[p] == '*') { star = p++; mark = n; }
        else if (p < pattern.size() && ascii_text::lower(pattern[p]) == ascii_text::lower(name[n])) { ++p; ++n; }
        else if (star != pattern.npos) { p = star + 1; n = ++mark; }
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

uint64_t sizeBytes(std::string_view text) {
    double value = 0, scale = 1;
    size_t at = 0;
    bool fraction = false, any = false;
    for (; at < text.size(); ++at) {
        const char c = text[at];
        if (c >= '0' && c <= '9') { any = true; if (fraction) { scale /= 10; value += (c - '0') * scale; } else value = value * 10 + (c - '0'); }
        else if ((c == '.' || c == ',') && !fraction) fraction = true;
        else break;
    }
    if (!any) return 0;
    const auto unit = ascii_text::lower(ascii_text::trim(text.substr(at)));
    const double factor = unit.starts_with("g") ? 1024.0 * 1024 * 1024 : unit.starts_with("m") ? 1024.0 * 1024 : unit.starts_with("k") ? 1024.0 : 1.0;
    return static_cast<uint64_t>(value * factor);
}

std::vector<size_t> versionsOf(const Catalog& catalog, const App& app, System host) {
    std::vector<size_t> found;
    const auto own = catalog.index.find(app.id);
    if (app.group.empty()) { if (own != catalog.index.end()) found.push_back(own->second); return found; }
    for (size_t i = 0; i < catalog.apps.size(); ++i)
        if (catalog.apps[i].group == app.group && (systemFor(catalog.apps[i], host) || listedFor(catalog.apps[i], host) || catalog.apps[i].id == app.id)) found.push_back(i);
    const auto pick = catalog.picks.find(app.group);
    std::stable_sort(found.begin(), found.end(), [&](size_t a, size_t b) {
        const auto &left = catalog.apps[a], &right = catalog.apps[b];
        const bool first = pick != catalog.picks.end() && left.id == pick->second, second = pick != catalog.picks.end() && right.id == pick->second;
        return first != second ? first : left.downloads > right.downloads;
    });
    return found;
}

std::vector<Entry> select(const Catalog& catalog, const Filter& filter, System host, const std::set<std::string>& installed) {
    std::vector<std::wstring> words; // Split first: folding drops the spaces.
    for (size_t at = 0; at < filter.query.size();) {
        const auto start = filter.query.find_first_not_of(L" \t", at);
        if (start == filter.query.npos) break;
        const auto end = std::min(filter.query.find_first_of(L" \t", start), filter.query.size());
        if (auto word = game_index::fold(std::wstring_view(filter.query).substr(start, end - start)); !word.empty()) words.push_back(std::move(word));
        at = end;
    }
    const auto fits = [&](const App& app) {
        const auto system = systemFor(app, host);
        if (!system && !listedFor(app, host)) return false;
        if (!filter.origin.empty() && app.origin != filter.origin) return false;
        if (!filter.genre.empty() && app.genre != filter.genre) return false;
        if (filter.easy && (!system || !app.build(*system).easy)) return false;
        if (filter.no_ai && app.ai) return false;
        if (filter.native && system != host && std::find(app.listed.begin(), app.listed.end(), host) == app.listed.end()) return false;
        if (filter.installed && !installed.contains(app.id)) return false;
        return std::all_of(words.begin(), words.end(), [&](const auto& word) { return app.search.find(word) != app.search.npos; });
    };
    std::vector<Entry> result;
    std::unordered_map<std::string, size_t> groups;
    for (size_t i = 0; i < catalog.apps.size(); ++i) {
        const auto& app = catalog.apps[i];
        if (!fits(app)) continue;
        if (app.group.empty()) { result.push_back({i, {i}}); continue; }
        if (const auto known = groups.find(app.group); known != groups.end()) { result[known->second].versions.push_back(i); continue; }
        groups.emplace(app.group, result.size());
        result.push_back({i, {i}});
    }
    for (auto& entry : result) {
        if (entry.versions.size() < 2) continue;
        const auto pick = catalog.picks.find(catalog.apps[entry.app].group);
        const auto rank = [&](size_t i) {
            const auto& app = catalog.apps[i];
            return std::tuple(installed.contains(app.id), app.listed.empty(), host == System::mac && systemFor(app, host) == host, pick != catalog.picks.end() && app.id == pick->second, app.downloads);
        };
        std::stable_sort(entry.versions.begin(), entry.versions.end(), [&](size_t a, size_t b) { return rank(a) > rank(b); });
        entry.app = entry.versions.front();
    }
    // A group stands where its best port does: its sums would favour games with many small ports.
    const auto best = [&](const Entry& entry, auto value) {
        auto top = value(catalog.apps[entry.app]);
        for (const auto i : entry.versions) top = std::max(top, value(catalog.apps[i]));
        return top;
    };
    const auto descending = [&](auto value) {
        std::vector<std::pair<decltype(value(catalog.apps[0])), Entry>> keyed;
        for (auto& entry : result) keyed.emplace_back(best(entry, value), std::move(entry));
        std::stable_sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 0; i < keyed.size(); ++i) result[i] = std::move(keyed[i].second);
    };
    switch (filter.sort) {
    case Sort::popular: descending([](const App& app) { return app.downloads; }); break;
    case Sort::stars: descending([](const App& app) { return app.stars; }); break;
    case Sort::added: descending([](const App& app) { return app.added; }); break;
    case Sort::updated: descending([](const App& app) { return app.updated; }); break;
    case Sort::name:
        std::stable_sort(result.begin(), result.end(), [&](const Entry& a, const Entry& b) {
            return game_index::fold(catalog.apps[a.app].title()) < game_index::fold(catalog.apps[b.app].title()); });
        break;
    }
    return result;
}

Loaded loadCatalog(const fs::path& folder, int64_t now, int64_t max_age, const Download& download, const Source& source) {
    Loaded loaded;
    const auto file = folder / (source.name + L".json"), stamp = folder / (source.name + L".checked");
    std::error_code ec;
    fs::create_directories(folder, ec);
    int64_t checked = 0;
    if (const auto text = file_io::readText(stamp, 64); !text.empty()) try { checked = std::stoll(text); } catch (...) { checked = 0; }
    const bool fresh = checked > 0 && now >= checked && now - checked < max_age && file_io::isFile(file);
    if (!fresh) {
        const auto incoming = folder / (source.name + L".new");
        fs::remove(incoming, ec); fs::remove(incoming.wstring() + L".part", ec); // Never resumed: the catalogue changes in between.
        const bool arrived = download ? download(source.url, incoming) :
            httpDownloadFile(source.url, L"Accept: application/json\r\n", incoming, max_catalog, 90 * 1000, false).status == 200;
        if (arrived) if (auto parsed = source.parse(file_io::readText(incoming, max_catalog))) {
            // Only a catalogue that reads replaces the one at hand.
            if (atomic_file::replace(incoming, file)) atomic_file::write(stamp, std::to_string(now));
            loaded.catalog = std::move(parsed); loaded.fetched = true;
            return loaded;
        }
        fs::remove(incoming, ec);
        loaded.failed = true;
    }
    loaded.catalog = source.parse(file_io::readText(file, max_catalog));
    if (checked > 0 && now > checked) loaded.age = now - checked;
    if (!loaded.catalog && fresh) { fs::remove(stamp, ec); return loadCatalog(folder, now, 0, download, source); } // A damaged copy.
    return loaded;
}
}
