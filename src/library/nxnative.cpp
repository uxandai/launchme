#include "nxnative.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "game_index.hpp"
#include "mac_build.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace nxnative {
namespace fs = std::filesystem;
namespace {
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;
constexpr int system_major = 26, system_minor = 6, xcode_major = 27;

std::string str(const json::Value& value, std::string_view name) {
    const auto* found = value.get(name);
    return found && found->type == json::Value::Type::string && found->text.size() <= 16384 ? found->text : std::string{};
}
double number(const json::Value& value, std::string_view name, double fallback) {
    const auto* found = value.get(name);
    return found && found->type == json::Value::Type::number ? found->numeric : fallback;
}
bool flag(const json::Value& value, std::string_view name) {
    const auto* found = value.get(name);
    return found && found->type == json::Value::Type::boolean && found->flag;
}
std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return out;
}
bool hex(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); });
}
bool titleId(std::string_view text) { return text.size() == 16 && hex(text) && text[0] == '0' && (text[1] == '1' || text[1] == '4'); } // Switch, Switch 2.
uint64_t valueOf(std::string_view id) { return titleId(id) ? std::strtoull(std::string(id).c_str(), nullptr, 16) : 0; }
std::string extensionOf(const fs::path& path) {
    auto extension = ascii_text::lower(utf8Lenient(path.extension().wstring()));
    return extension.empty() ? extension : extension.substr(1);
}
bool gameFile(const fs::path& path) {
    const auto extension = extensionOf(path);
    for (const char* one : {"nsp", "nsz", "xci", "xcz", "nup"}) if (extension == one) return true;
    return false;
}
// Runs of exactly sixteen hex digits that can be a title ID.
void idsIn(std::string_view text, std::vector<std::string>& out) {
    for (size_t at = 0; at < text.size();) {
        size_t end = at;
        while (end < text.size() && hex(text.substr(end, 1))) ++end;
        if (end - at == 16 && titleId(text.substr(at, 16))) {
            const auto id = upper(text.substr(at, 16));
            if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
        }
        at = std::max(end, at + 1);
    }
}
// An .nsp is a PFS0 archive: its tickets are named by rights ID, which starts with the title's ID.
void ticketIds(const fs::path& path, std::vector<std::string>& out) {
    std::ifstream file(path, std::ios::binary);
    std::array<unsigned char, 16> head{};
    if (!file.read(reinterpret_cast<char*>(head.data()), 16) || std::string_view(reinterpret_cast<char*>(head.data()), 4) != "PFS0") return;
    const auto word = [&](size_t at) { return uint32_t{head[at]} | uint32_t{head[at + 1]} << 8 | uint32_t{head[at + 2]} << 16 | uint32_t{head[at + 3]} << 24; };
    const uint32_t files = word(4), names = word(8);
    if (!files || files > 4096 || !names || names > 1024 * 1024) return;
    std::string table(names, '\0');
    file.seekg(16 + static_cast<std::streamoff>(files) * 24);
    if (!file.read(table.data(), static_cast<std::streamsize>(names))) return;
    for (size_t at = 0; at < table.size();) {
        const auto end = std::min(table.find('\0', at), table.size());
        const std::string_view name(table.data() + at, end - at);
        if (name.size() == 36 && name.ends_with(".tik")) idsIn(name.substr(0, 16), out);
        at = end + 1;
    }
}
}

std::vector<fs::path> gameFiles(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    size_t seen = 0;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && ++seen < 4000; it.increment(ec)) {
        std::error_code one;
        if (it->is_directory(one)) { if (it.depth() >= 2) it.disable_recursion_pending(); continue; }
        if (gameFile(it->path()) && !it->path().filename().wstring().starts_with(L"._")) out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}
bool dump(const fs::path& folder) {
    std::error_code ec;
    return fs::is_directory(folder / L"exefs", ec) || fs::is_directory(folder / L"base" / L"exefs", ec);
}

namespace {
struct Tier { std::string_view name; const char* group; uint64_t rank; };
constexpr Tier tiers[]{{"Verified", "works", 7}, {"Plays on Mac", "works", 6}, {"Playable", "works", 5}, {"Reported working", "works", 4},
                       {"Partial", "partial", 3}, {"Profile only", "listed", 2}, {"Doesn't run yet", "broken", 1}};

json::Value texts(std::initializer_list<const char*> values) {
    auto list = json::array();
    for (const auto* value : values) list.elements.push_back(json::string(value));
    return list;
}
// The installer's questions, as a port's own setup description would put them (recomp_manifest.hpp).
// Its texts are the tab's own (src/app/nxnative.cpp), by the names here.
std::string manifestFor(const std::string& id, bool second) {
    auto root = json::object();
    root.properties["format"] = json::number(1);
    auto& inputs = root.properties["inputs"] = json::array();
    const auto input = [&](const char* name, const char* role, json::Value extensions, bool folder, bool optional, const std::string& check) {
        auto one = json::object();
        one.properties["id"] = json::string(name); one.properties["role"] = json::string(role);
        one.properties["optional"] = json::boolean(optional);
        auto& formats = one.properties["formats"] = json::array();
        auto file = json::object();
        file.properties["type"] = json::string("file"); file.properties["extensions"] = std::move(extensions);
        formats.elements.push_back(std::move(file));
        if (folder) { auto place = json::object(); place.properties["type"] = json::string("folder"); formats.elements.push_back(std::move(place)); }
        auto wanted = json::object(); wanted.properties["nx"] = json::string(check);
        one.properties["check"] = std::move(wanted);
        inputs.elements.push_back(std::move(one));
    };
    if (second) input("game", "game", texts({"nup"}), true, false, id);
    else {
        input("game", "game", texts({"nsp", "xci", "nsz", "xcz"}), true, false, id);
        input("update", "update", texts({"nsp", "nsz"}), false, true, id);
        input("dlc", "dlc", texts({"nsp", "nsz"}), true, true, id);
        input("keys", "key", texts({"keys"}), false, false, "keys");
    }
    auto& options = root.properties["prepare"] = json::object();
    auto& list = options.properties["options"] = json::array();
    for (const char* name : {"fast", "keep"}) {
        auto one = json::object();
        one.properties["id"] = json::string(name); one.properties["label"] = json::string(name);
        list.elements.push_back(std::move(one));
    }
    return json::serialize(root);
}
}

fs::path saves(std::string_view game_id) {
    const char* home = std::getenv("HOME");
    if (!home || *home != '/' || !game_id.starts_with("nx-")) return {};
    // The title ID in capitals or not: the folder that is there.
    std::error_code ec;
    for (fs::directory_iterator it(fs::path(home) / "Library" / "Application Support" / "nxnative", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code item;
        if (ascii_text::lower(utf8Lenient(it->path().filename().wstring())) == game_id.substr(3) && fs::is_directory(it->path() / "save", item))
            return it->path() / "save";
    }
    return {};
}

std::string gameId(std::string_view title_id) { return "nx-" + ascii_text::lower(title_id); }

std::optional<recomp::Catalog> parseList(std::string_view bytes) {
    const auto root = json::parse(bytes, recomp::max_catalog);
    const auto* games = root ? root->get("games") : nullptr;
    if (!games || games->type != json::Value::Type::array) return {};
    recomp::Catalog list;
    list.origins = {{"switch", L"Nintendo Switch"}, {"switch2", L"Nintendo Switch 2"}};
    for (const auto& entry : games->elements) {
        const auto id = str(entry, "id");
        recomp::App app;
        app.name = wideLenient(str(entry, "name")).substr(0, 300);
        app.id = gameId(id);
        if (!titleId(id) || app.name.empty() || list.index.contains(app.id)) continue;
        if (const auto* platforms = entry.get("platforms"); platforms && !platforms->elements.empty() &&
            std::none_of(platforms->elements.begin(), platforms->elements.end(), [](const auto& one) { return one.text == "Mac"; })) continue;
        const bool second = flag(entry, "switch2");
        app.engine = engine_name; app.repo = repository; app.author = L"nxnative";
        app.origin = second ? "switch2" : "switch";
        const auto tier_name = str(entry, "tier");
        const auto* tier = std::find_if(std::begin(tiers), std::end(tiers), [&](const auto& one) { return one.name == tier_name; });
        app.genre = tier == std::end(tiers) ? "listed" : tier->group;
        app.downloads = tier == std::end(tiers) ? 2 : tier->rank; // Its place in "Najlepiej działające"; never shown as a number.
        if (auto update = str(entry, "update"); !update.empty() && !update.starts_with("None")) app.version = update.substr(0, 60);
        app.updated = str(entry, "profileDate").substr(0, 40);
        app.needs = wideLenient(str(entry, "fps")).substr(0, 60); // Shown as a fact of its own.
        app.description = wideLenient(str(entry, "engine")).substr(0, 1200);
        if (const auto* notes = entry.get("notes")) for (const auto& note : notes->elements)
            if (note.type == json::Value::Type::string && app.steps.size() < 8) app.steps.push_back(wideLenient(note.text).substr(0, 300));
        if (const auto* issues = entry.get("issues")) for (const auto& issue : issues->elements) {
            const auto count = static_cast<int64_t>(number(issue, "n", 0));
            const auto where = str(issue, "r");
            const wchar_t* place = where == "nx" ? L"https://github.com/seedds/nxnative/issues/" : where == "app" ? L"https://github.com/LNPANDY/NX2Apple/issues/" : nullptr;
            if (!flag(issue, "open") || count <= 0 || !place || app.issues.size() >= 6) continue;
            app.issues.emplace_back(wideLenient(str(issue, "t")).substr(0, 200), place + std::to_wstring(count));
        }
        app.mac.pattern = "*"; app.mac.easy = app.genre == "works";
        app.mac.manifest = manifestFor(upper(id), second);
        app.search = game_index::fold(app.name + L' ' + wideLenient(id));
        list.index.emplace(app.id, list.apps.size());
        list.apps.push_back(std::move(app));
    }
    if (list.apps.empty()) return {};
    return list;
}
recomp::Source listSource() { return {L"https://raw.githubusercontent.com/heyflorin/nx-game-list/main/data/data.json", L"nxnative-list", parseList}; }

// ---- The player's files -------------------------------------------------------------------------

Part partOf(std::string_view title_id) {
    const auto low = valueOf(title_id) & 0x1FFF;
    return low == 0x800 ? Part::update : low & 0x1000 ? Part::dlc : Part::base;
}
bool sameGame(std::string_view a, std::string_view b) {
    const auto left = valueOf(a), right = valueOf(b);
    return left && right && (left & ~uint64_t{0x1FFF}) == (right & ~uint64_t{0x1FFF});
}
std::vector<std::string> titleIds(const fs::path& path) {
    std::vector<std::string> out;
    std::error_code ec;
    idsIn(utf8Lenient(path.filename().wstring()), out);
    if (fs::is_directory(path, ec)) {
        for (const auto& file : gameFiles(path)) { const auto before = out.size(); idsIn(utf8Lenient(file.filename().wstring()), out); if (out.size() == before) ticketIds(file, out); }
    } else if (out.empty()) ticketIds(path, out);
    return out;
}

recomp::Checked check(const recomp::Input& input, const fs::path& path) {
    using recomp::Verdict;
    if (input.check.nx == "keys") { // Only that it is a list of keys; nothing of it is kept or shown.
        std::ifstream file(path);
        std::string line;
        for (int i = 0; i < 400 && std::getline(file, line); ++i) {
            const auto sign = line.find('=');
            if (sign != line.npos && ascii_text::trim(std::string_view(line).substr(0, sign)) == "header_key") return {Verdict::good, {}};
        }
        return {Verdict::wrong_kind, {}};
    }
    std::error_code ec;
    if (fs::is_directory(path, ec) && gameFiles(path).empty() && !dump(path)) return {Verdict::wrong_kind, {}};
    const auto found = titleIds(path);
    if (found.empty()) return {Verdict::unchecked, {}};
    const auto own = std::find_if(found.begin(), found.end(), [&](const auto& id) { return sameGame(id, input.check.nx); });
    if (own == found.end()) return {Verdict::wrong_game, found.front()};
    // An update alone where the game itself belongs, and the other way round.
    const auto wanted = input.role == recomp::Input::Role::update ? Part::update : input.role == recomp::Input::Role::dlc ? Part::dlc : Part::base;
    if (std::none_of(found.begin(), found.end(), [&](const auto& id) { return sameGame(id, input.check.nx) && partOf(id) == wanted; })) return {Verdict::wrong_kind, *own};
    return {Verdict::good, {}};
}
int suits(const recomp::Input& input, const fs::path& path) {
    if (input.check.nx == "keys") return extensionOf(path) == "keys" ? 60 : 0;
    const auto verdict = check(input, path).verdict;
    return verdict == recomp::Verdict::good ? 60 : verdict == recomp::Verdict::unchecked && input.role == recomp::Input::Role::game ? 10 : 0;
}

int64_t recommended(std::string_view update) {
    const auto at = update.rfind("(v");
    if (at == update.npos) return -1;
    int64_t value = 0; bool any = false;
    for (size_t i = at + 2; i < update.size() && update[i] >= '0' && update[i] <= '9' && value < 1'000'000'000'000; ++i) { value = value * 10 + (update[i] - '0'); any = true; }
    return any ? value : -1;
}
std::map<std::string, Owned> scan(const fs::path& folder, const std::function<bool()>& cancelled) {
    std::map<std::string, Owned> out;
    const auto idOf = [](std::string_view title) { // The game's own ID, also from an update's or an add-on's.
        char text[24]{};
        std::snprintf(text, sizeof text, "%016llX", static_cast<unsigned long long>(valueOf(title) & ~uint64_t{0x1FFF}));
        return gameId(text);
    };
    const auto versionOf = [](std::string_view name) {
        const auto at = name.find("[v");
        int64_t value = 0;
        if (at != name.npos) for (size_t i = at + 2; i < name.size() && name[i] >= '0' && name[i] <= '9' && value < 1'000'000'000'000; ++i) value = value * 10 + (name[i] - '0');
        return value;
    };
    for (const auto& file : gameFiles(folder)) {
        if (cancelled && cancelled()) break;
        const auto name = utf8Lenient(file.filename().wstring());
        auto ids = titleIds(file);
        if (ids.empty()) idsIn(utf8Lenient(file.parent_path().filename().wstring()), ids); // One folder per game.
        if (ids.empty()) continue;
        auto& one = out[idOf(ids.front())];
        const auto version = versionOf(name);
        // A package holding the game with its update and add-ons counts as the game.
        const bool base = std::any_of(ids.begin(), ids.end(), [](const auto& id) { return partOf(id) == Part::base; });
        if (base) { if (one.base.empty()) one.base = file; one.version = std::max(one.version, version); }
        else if (partOf(ids.front()) == Part::update) { if (one.update.empty() || version > one.version) one.update = file; one.version = std::max(one.version, version); }
        else { one.dlc = one.add_ons++ ? file.parent_path() : file; } // Several: their folder, of which a build takes this game's.
    }
    // Unpacked Switch 2 games: a folder each, with the ID in its name.
    std::error_code ec;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (!it->is_directory(one) || !dump(it->path())) continue;
        std::vector<std::string> ids;
        idsIn(utf8Lenient(it->path().filename().wstring()), ids);
        if (!ids.empty()) if (auto& owned = out[idOf(ids.front())]; owned.base.empty()) owned.base = it->path();
    }
    return out;
}

// ---- Pictures and facts -------------------------------------------------------------------------

namespace {
constexpr int64_t art_seconds = 30 * 24 * 3600;
constexpr size_t max_art = 256 * 1024 * 1024;
// Pictures come only from the shop's own host.
std::string shopPicture(const std::string& url) { return url.starts_with("https://img-eshop.cdn.nintendo.net/") && url.size() < 300 ? url : std::string{}; }
// Two editions of one game share their pictures: "Game – Nintendo Switch 2 Edition + Extra" is "Game".
std::wstring plainName(std::wstring name) {
    for (const wchar_t* mark : {L" \u2013 Nintendo Switch 2 Edition", L": Nintendo Switch 2 Edition", L" - Nintendo Switch 2 Edition"}) if (const auto at = name.find(mark); at != name.npos) name.resize(at);
    std::erase_if(name, [](wchar_t c) { return c == L'\u2122' || c == L'\u00AE'; });
    return game_index::fold(name);
}
}

std::map<std::string, Art> reduceArt(std::string_view titledb, const recomp::Catalog& list) {
    std::map<std::string, std::string> wanted;       // Title ID → App::id.
    std::multimap<std::wstring, std::string> names;  // Those looked for by name too.
    for (const auto& app : list.apps) { wanted[upper(std::string_view(app.id).substr(3))] = app.id; names.emplace(plainName(app.name), app.id); }
    std::map<std::string, Art> exact, similar;
    // One object per game, one line per value (90 MB in all: read by line, not built as a tree).
    Art art; std::string id, name; bool list_open = false;
    const auto text = [](std::string_view line) { // "key": "value", → value.
        const auto start = line.find(": ");
        if (start == line.npos) return std::string{};
        auto value = line.substr(start + 2);
        if (value.ends_with(',')) value.remove_suffix(1);
        const auto parsed = json::parse(value);
        return parsed && parsed->type == json::Value::Type::string ? parsed->text : parsed && parsed->type == json::Value::Type::number ? std::to_string(static_cast<int64_t>(parsed->numeric)) : std::string{};
    };
    for (size_t at = 0; at < titledb.size();) {
        const auto end = std::min(titledb.find('\n', at), titledb.size());
        auto line = titledb.substr(at, end - at);
        at = end + 1;
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.starts_with("    }")) { // The end of a game.
            if (!art.banner.empty() || !art.icon.empty()) {
                if (const auto found = wanted.find(id); found != wanted.end()) exact.try_emplace(found->second, art);
                else if (!name.empty()) for (auto [it, last] = names.equal_range(plainName(wideLenient(name))); it != last; ++it) similar.try_emplace(it->second, art);
            }
            art = {}; id.clear(); name.clear(); list_open = false;
            continue;
        }
        if (list_open) {
            const auto item = ascii_text::trim(line);
            if (item.starts_with(']')) { list_open = false; continue; }
            if (const auto word = text(std::string("x: ") + std::string(item)); !word.empty() && word != "Other" && art.genres.size() < 80) art.genres += (art.genres.empty() ? "" : ", ") + word;
            continue;
        }
        if (!line.starts_with("        \"")) continue;
        line.remove_prefix(9);
        const auto key = line.substr(0, line.find('"'));
        if (key == "bannerUrl") art.banner = shopPicture(text(line));
        else if (key == "iconUrl") art.icon = shopPicture(text(line));
        else if (key == "id") id = upper(text(line));
        else if (key == "name") name = text(line);
        else if (key == "publisher") art.publisher = text(line).substr(0, 120);
        else if (key == "intro") art.intro = text(line).substr(0, 300);
        else if (key == "releaseDate") art.released = text(line).substr(0, 8);
        else if (key == "category" && line.ends_with('[')) list_open = true;
    }
    exact.merge(similar);
    return exact;
}
void applyArt(recomp::Catalog& list, const std::map<std::string, Art>& art) {
    for (auto& app : list.apps) if (const auto found = art.find(app.id); found != art.end()) {
        const auto& one = found->second;
        app.cover = one.icon; app.hero = one.banner;
        app.publisher = wideLenient(one.publisher); app.genres = wideLenient(one.genres); app.summary = wideLenient(one.intro);
        if (one.released.size() == 8) app.released = one.released.substr(0, 4) + "-" + one.released.substr(4, 2) + "-" + one.released.substr(6);
    }
}
std::map<std::string, Art> keptArt(const fs::path& folder, int64_t now, bool& stale) {
    std::map<std::string, Art> out;
    stale = true;
    const auto root = json::parse(file_io::readText(folder / L"nxnative-art.json", 16 * 1024 * 1024), 16 * 1024 * 1024);
    const auto* games = root ? root->get("games") : nullptr;
    if (!games) return out;
    const auto at = static_cast<int64_t>(number(*root, "at", 0));
    stale = now < at || now - at > art_seconds;
    for (const auto& [id, item] : games->properties)
        out[id] = {shopPicture(str(item, "icon")), shopPicture(str(item, "banner")), str(item, "publisher"), str(item, "genres"), str(item, "intro"), str(item, "released")};
    return out;
}
std::map<std::string, Art> fetchArt(const fs::path& folder, const recomp::Catalog& list, int64_t now, const recomp::Download& download) {
    const auto file = folder / L"titledb.new";
    std::error_code ec;
    fs::create_directories(folder, ec);
    fs::remove(file, ec); fs::remove(file.wstring() + L".part", ec);
    const bool arrived = download ? download(art_url, file) : httpDownloadFile(art_url, L"Accept: application/json\r\n", file, max_art, 10 * 60 * 1000, false).status == 200;
    std::map<std::string, Art> out;
    if (arrived) out = reduceArt(file_io::readText(file, max_art), list);
    fs::remove(file, ec);
    if (out.empty()) return out;
    auto root = json::object();
    root.properties["at"] = json::number(static_cast<double>(now));
    auto& games = root.properties["games"] = json::object();
    for (const auto& [id, art] : out) {
        auto item = json::object();
        for (const auto& [key, value] : {std::pair{"icon", &art.icon}, {"banner", &art.banner}, {"publisher", &art.publisher}, {"genres", &art.genres}, {"intro", &art.intro}, {"released", &art.released}})
            if (!value->empty()) item.properties[key] = json::string(*value);
        games.properties[id] = std::move(item);
    }
    atomic_file::write(folder / L"nxnative-art.json", json::serialize(root));
    return out;
}

// ---- A built game's settings --------------------------------------------------------------------

bool Setting::valid(std::string_view text) const {
    if (kind != Kind::range) return std::any_of(options.begin(), options.end(), [&](const auto& one) { return one.first == text; });
    char* end = nullptr;
    const std::string copy(text);
    const double value_of = std::strtod(copy.c_str(), &end);
    return !copy.empty() && end && !*end && value_of >= low - 1e-9 && value_of <= high + 1e-9;
}
void Setting::move(int direction) {
    if (kind != Kind::range) {
        if (options.empty()) return;
        const auto at = std::find_if(options.begin(), options.end(), [&](const auto& one) { return one.first == value; });
        const auto count = static_cast<int>(options.size());
        value = options[static_cast<size_t>(((at == options.end() ? 0 : static_cast<int>(at - options.begin()) + direction) % count + count) % count)].first;
        return;
    }
    const double steps = std::round((std::strtod(value.c_str(), nullptr) - low) / step) + direction;
    char text[32]{};
    std::snprintf(text, sizeof text, "%.4f", std::clamp(low + steps * step, low, high));
    value = text;
    while (value.ends_with('0')) value.pop_back();
    if (value.ends_with('.')) value += '0'; // "1.0", as nxnative writes its defaults.
}
std::wstring Setting::shown() const {
    if (kind != Kind::range) for (const auto& [text, label] : options) if (text == value) return label;
    return wideLenient(value);
}
std::vector<Setting> parseSettings(std::string_view text) {
    std::vector<Setting> out;
    const auto root = json::parse(text);
    const auto* list = root ? root->get("settings") : nullptr;
    if (!list || number(*root, "schema", 1) != 1) return out;
    for (const auto& item : list->elements) {
        Setting one;
        one.env = str(item, "env"); one.fallback = str(item, "default");
        const auto kind = str(item, "kind");
        const bool name = one.env.starts_with("DM_") && std::all_of(one.env.begin(), one.env.end(), [](char c) { return c == '_' || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); });
        if (!name || out.size() >= 200) continue;
        if (kind == "choice") { if (const auto* options = item.get("options")) for (const auto& option : options->elements) if (option.elements.size() == 2) one.options.emplace_back(option.elements[0].text, wideLenient(option.elements[1].text)); }
        else if (kind == "toggle") { one.kind = Setting::Kind::toggle; one.options = {{str(item, "on"), L"on"}, {str(item, "off"), L"off"}}; }
        else if (kind == "range") { one.kind = Setting::Kind::range; one.low = number(item, "min", 0); one.high = number(item, "max", 0); one.step = number(item, "step", 0); if (one.step <= 0 || one.high <= one.low) continue; }
        else continue;
        if (one.kind != Setting::Kind::range && one.options.size() < 2) continue;
        one.section = str(item, "section"); one.needs = str(item, "needs");
        one.label = wideLenient(str(item, "label")).substr(0, 120); one.note = wideLenient(str(item, "note")).substr(0, 300);
        one.basic = str(item, "level") == "basic";
        one.value = one.fallback;
        out.push_back(std::move(one));
    }
    return out;
}
bool visible(const std::vector<Setting>& all, const Setting& one) {
    const auto sign = one.needs.find('=');
    if (sign == one.needs.npos) return true;
    const auto parent = std::find_if(all.begin(), all.end(), [&](const auto& other) { return other.env == std::string_view(one.needs).substr(0, sign); });
    return parent == all.end() || parent->value == std::string_view(one.needs).substr(sign + 1);
}
void applyChoices(std::vector<Setting>& all, std::string_view exported) {
    for (auto& one : all) {
        const auto key = exported.find("<key>launcher." + one.env + "</key>");
        if (key == exported.npos) continue;
        const auto start = exported.find('<', key + one.env.size() + 20);
        if (start == exported.npos || !exported.substr(start).starts_with("<string>")) continue;
        const auto end = exported.find("</string>", start);
        if (end == exported.npos) continue;
        if (const auto value = exported.substr(start + 8, end - start - 8); one.valid(value)) one.value = value;
    }
}

// ---- This Mac -----------------------------------------------------------------------------------

bool atLeast(std::string_view version, int major, int minor) {
    int parts[2]{};
    size_t at = 0;
    for (int& part : parts) {
        while (at < version.size() && version[at] >= '0' && version[at] <= '9' && part < 100000) part = part * 10 + (version[at++] - '0');
        if (at < version.size() && version[at] == '.') ++at; else break;
    }
    return parts[0] != major ? parts[0] > major : parts[1] >= minor;
}
std::vector<Need> needs(const Machine& machine) {
    return {{Need::Kind::chip, machine.apple_silicon, {}},
            {Need::Kind::system, atLeast(machine.system, system_major, system_minor), machine.system},
            {Need::Kind::xcode, atLeast(machine.xcode_version, xcode_major, 0), machine.xcode_version},
            {Need::Kind::brew, !machine.brew.empty() || (machine.known && machine.packages.empty()), {}}};
}
bool able(const Machine& machine) {
    const auto all = needs(machine);
    return machine.known && std::all_of(all.begin(), all.end(), [](const auto& need) { return need.met; });
}

// ---- What is there already ----------------------------------------------------------------------

std::vector<fs::path> usualFolders() {
    std::vector<fs::path> out;
#ifdef __APPLE__
    out.emplace_back("/Applications");
    if (const char* home = std::getenv("HOME"); home && *home == '/') for (const auto* place : {"Applications", "Games"}) out.push_back(fs::path(home) / place);
#endif
    return out;
}
std::vector<Found> findApps(const std::vector<fs::path>& folders) {
    std::vector<Found> out;
    size_t seen = 0;
    const auto look = [&](const fs::path& app) {
        const auto id = upper(mac_build::property(app, "DMTitleID"));
        if (!titleId(id) || std::any_of(out.begin(), out.end(), [&](const auto& one) { return one.title_id == id; }) || mac_build::programOf(app).empty()) return;
        auto name = wideLenient(mac_build::property(app, "CFBundleDisplayName"));
        if (name.empty()) name = wideLenient(mac_build::property(app, "CFBundleName"));
        out.push_back({id, name.empty() ? app.stem().wstring() : name.substr(0, 200), app});
    };
    const std::function<void(const fs::path&, int)> walk = [&](const fs::path& folder, int depth) {
        std::error_code ec;
        for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && ++seen < 6000; it.increment(ec)) {
            std::error_code one;
            if (!it->is_directory(one)) continue;
            if (extensionOf(it->path()) == "app") look(it->path());
            else if (depth > 0 && !it->is_symlink(one) && !it->path().filename().wstring().ends_with(L"_build")) walk(it->path(), depth - 1);
        }
    };
    for (const auto& folder : folders) walk(folder, 1); // NX Play and nxnative leave the application in the game's own folder.
    return out;
}
recomp::Installed installedOf(const Found& found) {
    recomp::Installed game;
    game.id = gameId(found.title_id); game.name = found.name; game.system = recomp::System::mac;
    game.folder = found.app.parent_path(); game.program = mac_build::programOf(found.app);
    game.environment = {{L"DM_LAUNCHER", L"0"}};
    game.files = {utf8Lenient(found.app.filename().wstring())};
    game.foreign = game.ready = true;
    return game;
}
}
