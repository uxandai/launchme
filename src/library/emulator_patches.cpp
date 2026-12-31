// The patches PCSX2, DuckStation, RPCS3, Xenia Canary and PPSSPP bring or download: 60 FPS, widescreen, fixes.
// Each keeps the list and the player's choice its own way; only the choice is ever written.
//   PCSX2        patches.zip and patches/<serial>_<crc>*.pnach; the choice: gamesettings/<serial>_<crc>.ini [Patches] Enable
//   DuckStation  patches.zip and patches/<serial>*.cht; gamesettings/<serial>.ini [Patches] Enable
//   RPCS3        patches/patch.yml (Patch Manager); patch_config.yml: hash, patch, title, serial, version, Enabled
//   Xenia        patches/<title id> - <name>.patch.toml, is_enabled in the file itself
//   PPSSPP       PSP/Cheats/cheat.db; PSP/Cheats/<serial>.ini, _C1 on and _C0 off
#include "emulator_mods_internal.hpp"
#include "game_serials.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/hashing.hpp"
#include "../platform/zip_archive.hpp"
#include "../net/json.hpp"

#include <cstring>
#include <map>

namespace emulator_mods::detail {
namespace {
constexpr size_t list_limit = 48 * 1024 * 1024; // A whole cheat.db.

std::string upper(std::string_view text) {
    std::string result(text);
    for (auto& ch : result) if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    return result;
}

bool same(std::string_view a, std::string_view b) { return ascii_text::lower(a) == ascii_text::lower(b); }

// "SLUS20312" -> "SLUS-20312", the way these programs write it.
std::string dashed(const std::wstring& serial) {
    auto text = utf8Lenient(serial);
    if (text.size() == 9) text.insert(4, "-");
    return text;
}

void add(Profile& profile, std::string_view name, std::string_view author) {
    name = trim(name);
    if (name.empty() || name.size() > 200) return;
    auto wide = wideLenient(name);
    if (std::any_of(profile.options.begin(), profile.options.end(), [&](const Option& option) { return option.name == wide; })) return;
    profile.options.push_back({std::move(wide), std::string(trim(author))});
}

// ---- INI: a list kept as repeated "Enable = name" lines -----------------------------------------

std::set<std::string> enabledList(std::string_view text) {
    std::set<std::string> result;
    std::string_view section;
    for (const auto raw : lines(text)) {
        const auto line = trim(raw);
        if (line.starts_with('[')) { section = line; continue; }
        const auto equal = line.find('=');
        if (section == "[Patches]" && equal != line.npos && trim(line.substr(0, equal)) == "Enable") result.emplace(trim(line.substr(equal + 1)));
    }
    return result;
}

std::string changeList(const Option& option, const std::string& text) {
    const auto nl = newline(text), name = utf8Lenient(option.name);
    std::string result(text.starts_with(bom) ? bom : "");
    std::string_view section;
    bool placed = false;
    for (const auto raw : lines(text)) {
        const auto line = trim(raw);
        if (line.starts_with('[')) section = line;
        else if (const auto equal = line.find('='); section == "[Patches]" && equal != line.npos &&
                 trim(line.substr(0, equal)) == "Enable" && trim(line.substr(equal + 1)) == name) continue;
        result.append(raw).append(nl);
        if (line == "[Patches]" && !option.enabled && !placed) { result += "Enable = " + name + nl; placed = true; }
    }
    if (!option.enabled && !placed) result += (result.empty() ? "" : nl) + "[Patches]" + nl + "Enable = " + name + nl;
    return result;
}

std::string iniValue(std::string_view text, std::string_view wanted, std::string_view key) {
    std::string_view section;
    for (const auto raw : lines(text)) {
        const auto line = trim(raw);
        if (line.starts_with('[')) { section = line; continue; }
        const auto equal = line.find('=');
        if (section == wanted && equal != line.npos && same(trim(line.substr(0, equal)), key)) return std::string(trim(line.substr(equal + 1)));
    }
    return {};
}

fs::path configured(const fs::path& base, std::string_view settings, std::string_view key, std::string_view fallback) {
    const auto value = iniValue(settings, "[Folders]", key);
    const fs::path path(wideLenient(value.empty() ? fallback : std::string_view(value)));
    return path.is_absolute() ? path : base / path;
}

// "[Name]" opens a patch, "author=" and the like describe it; lines before the first one are its file's.
void sections(Profile& profile, std::string_view text) {
    std::string name, author;
    const auto flush = [&] { add(profile, name, author); author.clear(); };
    for (const auto raw : lines(text)) {
        const auto line = trim(raw);
        if (line.size() > 2 && line.front() == '[' && line.back() == ']') {
            flush();
            name = line.substr(1, line.size() - 2);
        } else if (const auto equal = line.find('='); equal != line.npos && same(trim(line.substr(0, equal)), "author")) author = trim(line.substr(equal + 1));
    }
    flush();
}

// The list the program ships: beside it, in its bundle, its package or its Flatpak.
std::vector<fs::path> shipped(const fs::path& program, const char* package, const fs::path& fetched) {
    std::vector<fs::path> result{program.parent_path() / "resources" / "patches.zip"};
    auto bundle = program;
    while (bundle.has_relative_path() && bundle.extension() != ".app") bundle = bundle.parent_path();
    if (bundle.extension() == ".app") result.push_back(bundle / "Contents" / "Resources" / "patches.zip");
#if !defined(_WIN32) && !defined(__APPLE__)
    const auto name = utf8Lenient(program.stem().wstring());
    result.push_back(program.parent_path().parent_path() / "share" / name / "resources" / "patches.zip");
    const auto files = fs::path("/var/lib/flatpak/app") / package / "current" / "active" / "files";
    for (const auto& folder : {files / "bin", files / "share" / name}) result.push_back(folder / "resources" / "patches.zip");
#else
    (void)package;
#endif
    if (!fetched.empty()) result.push_back(fetched);
    return result;
}

std::vector<fs::path> filesOf(const fs::path& folder) {
    std::vector<fs::path> found;
    std::error_code ec;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code item;
        if (it->is_regular_file(item)) found.push_back(it->path());
    }
    std::sort(found.begin(), found.end());
    return found;
}

// The lists for this game, the player's own files first: name of the file, its text.
std::vector<std::pair<std::string, std::string>> gameLists(const fs::path& own, const std::vector<fs::path>& archives, const std::string& serial, std::string_view extension) {
    std::vector<std::pair<std::string, std::string>> result;
    const auto fits = [&](std::string_view name) {
        return name.size() > serial.size() && same(name.substr(0, serial.size()), serial) && (name[serial.size()] == '_' || name[serial.size()] == '.') &&
               name.size() > extension.size() && same(name.substr(name.size() - extension.size()), extension);
    };
    for (const auto& file : filesOf(own))
        if (const auto name = utf8Lenient(file.filename().wstring()); fits(name)) result.emplace_back(name, file_io::readText(file, limit));
    for (const auto& file : archives) {
        if (!file_io::isFile(file)) continue;
        zip_archive::Reader archive;
        if (!archive.open(file)) continue;
        for (const auto& entry : archive.entries()) {
            const auto slash = entry.name.rfind('/');
            const auto name = slash == entry.name.npos ? entry.name : entry.name.substr(slash + 1);
            if (!entry.folder && fits(name)) if (auto text = archive.read(entry.name, limit)) result.emplace_back(name, std::move(*text));
        }
        break;
    }
    return result;
}

// ---- PCSX2 ---------------------------------------------------------------------------------------

std::string upperHex(uint32_t value) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string text(8, '0');
    for (int i = 7; i >= 0; --i, value >>= 4) text[static_cast<size_t>(i)] = digits[value & 15];
    return text;
}

// PCSX2 names a game by its program too: every 32-bit word of the disc's ELF, XORed.
std::string discCrc(const fs::path& rom) {
    const auto cnf = game_serials::isoFile(rom, "SYSTEM.CNF", 4096);
    if (!cnf) return {};
    for (const auto raw : lines(*cnf)) {
        const auto line = trim(raw);
        if (!line.starts_with("BOOT2")) continue;
        auto file = line.substr(std::min(line.size(), line.find('=') + 1));
        if (const auto colon = file.find(':'); colon != file.npos) file.remove_prefix(colon + 1);
        file = trim(file.substr(0, file.find(';')));
        while (file.starts_with('\\') || file.starts_with('/')) file.remove_prefix(1);
        std::string inner(file);
        std::replace(inner.begin(), inner.end(), '\\', '/');
        const auto elf = inner.empty() ? std::nullopt : game_serials::isoFile(rom, inner, 64 * 1024 * 1024);
        if (!elf) return {};
        uint32_t crc = 0;
        for (size_t at = 0; at + 4 <= elf->size(); at += 4) {
            uint32_t word = 0;
            std::memcpy(&word, elf->data() + at, 4); // Little-endian, as every computer this runs on.
            crc ^= word;
        }
        return upperHex(crc);
    }
    return {};
}

// Launchme's own copy of a list the emulator carries where it cannot be read (an AppImage).
fs::path fetchedList(Format format, const fs::path& lists) {
    return lists.empty() ? fs::path{} : lists / (format == Format::pcsx2 ? "pcsx2-patches.zip" : "duckstation-patches.zip");
}
bool noneOf(const std::vector<fs::path>& archives) { return std::none_of(archives.begin(), archives.end(), [](const auto& file) { return file_io::isFile(file); }); }

// PCSX2's GLCE v34 index covers compressed discs too. Reject stale entries and unknown layouts.
std::string cachedDisc(const fs::path& base, const fs::path& rom, std::wstring& serial) {
    std::error_code ec;
    const auto size = fs::file_size(rom, ec);
    if (ec || !size) return {};
    const auto stamp = fs::last_write_time(rom, ec);
    if (ec) return {};
#ifdef _WIN32
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::clock_cast<std::chrono::system_clock>(stamp).time_since_epoch()).count();
#else
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
        decltype(stamp)::clock::to_sys(stamp).time_since_epoch()).count();
#endif
    const auto data = file_io::readText(base / "cache" / "gamelist.cache", list_limit);
    if (data.size() < 8 || data.compare(0, 4, "GLCE") != 0) return {};
    auto u32 = [&](size_t at) {
        uint32_t n;
        std::memcpy(&n, data.data() + at, 4);
        return n;
    };
    if (u32(4) != 34) return {};
    auto path = rom.lexically_normal();
    const auto name = utf8Lenient(path.make_preferred().wstring());
    if (name.empty()) return {};
    for (auto pos = data.find(name, 12); pos != data.npos; pos = data.find(name, pos + 1)) {
        if (u32(pos - 4) != name.size()) continue;
        size_t at = pos + name.size();
        if (data.size() - at < 18 || u32(at) != 10) continue;
        const auto id = data.substr(at + 4, 10);
        at += 14;
        const auto title = u32(at);
        at += 4;
        if (title > data.size() - at || data.size() - at - title < 30) continue;
        at += title + 10;
        uint64_t bytes, modified;
        std::memcpy(&bytes, data.data() + at, 8);
        std::memcpy(&modified, data.data() + at + 8, 8);
        if (bytes != size || modified != static_cast<uint64_t>(seconds)) continue;
        const auto found = game_serials::serialHead(wideLenient(id));
        if (found.empty() || dashed(found) != id || (!serial.empty() && found != serial)) continue;
        serial = found;
        const auto crc = u32(at + 16);
        return crc ? upperHex(crc) : std::string{};
    }
    return {};
}

void readPcsx2(Profile& profile, const fs::path& base, const emulator_saves::GameQuery& game, const fs::path& own) {
    auto crc = discCrc(game.rom);
    if (crc.empty()) crc = cachedDisc(base, game.rom, profile.serial);
    if (profile.serial.empty()) return;
    const auto settings = file_io::readText(base / "inis" / "PCSX2.ini", limit);
    const auto serial = dashed(profile.serial);
    profile.folder = configured(base, settings, "Patches", "patches");
    const auto games = configured(base, settings, "GameSettings", "gamesettings");
    const auto archives = shipped(game.program, "net.pcsx2.PCSX2", fetchedList(profile.format, own));
    const auto lists = gameLists(profile.folder, archives, serial, ".pnach");
    profile.list_missing = lists.empty() && noneOf(archives);
    // "SLUS-20312_6EA9DDA9.pnach": which of the game's editions this is. Not a plain image: only when there is one.
    const auto crcOf = [&](std::string_view name) {
        const auto from = serial.size() + 1;
        return name.size() >= from + 8 && number(name.substr(from, 8), 16) ? upper(name.substr(from, 8)) : std::string{};
    };
    if (crc.empty()) {
        std::set<std::string> known;
        for (const auto& file : filesOf(games))
            if (const auto name = utf8Lenient(file.filename().wstring()); name.size() == serial.size() + 13 && same(name.substr(0, serial.size() + 1), serial + "_"))
                known.insert(crcOf(name));
        if (known.empty()) for (const auto& [name, text] : lists) known.insert(crcOf(name));
        known.erase("");
        if (known.size() != 1) return;
        crc = *known.begin();
    }
    for (const auto& [name, text] : lists) if (crcOf(name) == crc) sections(profile, text);
    profile.file = games / wideLenient(serial + "_" + crc + ".ini");
}

void readDuckStation(Profile& profile, const fs::path& base, const emulator_saves::GameQuery& game, const fs::path& own) {
    const auto settings = file_io::readText(base / "settings.ini", limit);
    const auto serial = dashed(profile.serial);
    profile.folder = configured(base, settings, "Patches", "patches");
    const auto archives = shipped(game.program, "org.duckstation.DuckStation", fetchedList(profile.format, own));
    for (const auto& [name, text] : gameLists(profile.folder, archives, serial, ".cht")) sections(profile, text);
    profile.list_missing = profile.options.empty() && noneOf(archives);
    profile.file = configured(base, settings, "GameSettings", "gamesettings") / wideLenient(serial + ".ini");
}

// ---- RPCS3: the part of YAML its two files use -----------------------------------------------------

struct Yaml {
    struct Node {
        std::string key, value, alias;
        std::vector<std::string> items; // [ 01.00, 01.01 ] or "- 01.00" lines.
        std::vector<size_t> children;
        size_t line = 0;
        int indent = -1;
    };
    std::vector<Node> nodes{Node{}}; // The first one is the file.
    std::map<std::string, size_t> anchors;

    static std::string scalar(std::string_view text) {
        text = trim(text);
        std::string result;
        if (text.size() >= 2 && (text.front() == '"' || text.front() == '\'')) {
            const char quote = text.front();
            for (size_t i = 1; i < text.size(); ++i) {
                if (quote == '"' && text[i] == '\\' && i + 1 < text.size()) { result += text[++i]; continue; }
                if (text[i] == quote) {
                    if (quote == '\'' && i + 1 < text.size() && text[i + 1] == '\'') { result += '\''; ++i; continue; }
                    break;
                }
                result += text[i];
            }
            return result;
        }
        if (const auto comment = text.find(" #"); comment != text.npos) text = trim(text.substr(0, comment));
        return std::string(text);
    }
    // Where a key ends: its colon, outside quotes and followed by a space or nothing.
    static size_t colon(std::string_view text) {
        size_t at = 0;
        if (!text.empty() && (text.front() == '"' || text.front() == '\'')) {
            const char quote = text.front();
            for (at = 1; at < text.size(); ++at) {
                if (quote == '"' && text[at] == '\\') { ++at; continue; }
                if (text[at] == quote) { if (quote == '\'' && at + 1 < text.size() && text[at + 1] == '\'') { ++at; continue; } ++at; break; }
            }
        }
        for (; at < text.size(); ++at) if (text[at] == ':' && (at + 1 == text.size() || text[at + 1] == ' ' || text[at + 1] == '\t')) return at;
        return std::string_view::npos;
    }

    explicit Yaml(std::string_view text) {
        std::vector<size_t> open{0};
        int skip = -1; // The indent of a block text ("Notes: >-") or a patch's body: deeper lines are not keys.
        const auto all = lines(text);
        for (size_t number = 0; number < all.size(); ++number) {
            const auto raw = all[number];
            const auto start = raw.find_first_not_of(' ');
            if (start == raw.npos || raw[start] == '#' || trim(raw).empty()) continue;
            const int indent = static_cast<int>(start);
            if (skip >= 0) { if (indent > skip) continue; skip = -1; }
            const auto body = raw.substr(start);
            if (body.starts_with("- ") || body == "-") {
                while (open.size() > 1 && nodes[open.back()].indent > indent) open.pop_back();
                nodes[open.back()].items.push_back(scalar(body.substr(1)));
                continue;
            }
            const auto end = colon(body);
            if (end == body.npos) continue;
            while (open.size() > 1 && nodes[open.back()].indent >= indent) open.pop_back();
            Node node;
            node.key = scalar(body.substr(0, end)); node.line = number; node.indent = indent;
            auto value = trim(body.substr(end + 1));
            const size_t index = nodes.size();
            if (value.starts_with('&')) {
                const auto space = std::min(value.find_first_of(" \t"), value.size());
                anchors[std::string(value.substr(1, space - 1))] = index;
                value = trim(value.substr(space));
            }
            if (value.starts_with('#')) value = {};
            if (value.starts_with('*')) node.alias = scalar(value.substr(1));
            else if (value.starts_with('[')) {
                value = value.substr(1, value.find(']') == value.npos ? value.npos : value.find(']') - 1);
                while (!value.empty()) {
                    const auto comma = value.find(',');
                    if (auto item = scalar(value.substr(0, comma)); !item.empty()) node.items.push_back(std::move(item));
                    value = comma == value.npos ? std::string_view{} : value.substr(comma + 1);
                }
            } else if (value.starts_with('|') || value.starts_with('>')) skip = indent;
            else node.value = scalar(value);
            if (node.key == "Patch" && value.empty()) skip = indent;
            nodes[open.back()].children.push_back(index);
            nodes.push_back(std::move(node));
            open.push_back(index);
        }
    }
    const Node& at(size_t index) const {
        for (int depth = 0; depth < 4 && !nodes[index].alias.empty(); ++depth) {
            const auto found = anchors.find(nodes[index].alias);
            if (found == anchors.end()) break;
            index = found->second;
        }
        return nodes[index];
    }
    std::optional<size_t> child(size_t parent, std::string_view key) const {
        for (const auto index : at(parent).children) if (nodes[index].key == key) return index;
        return {};
    }
};

bool truth(std::string_view value) { return same(value, "true") || same(value, "yes") || same(value, "on"); }

bool patchEnabled(const Yaml& config, const std::vector<std::string>& path) {
    size_t node = 0;
    for (const auto& key : path) {
        const auto next = config.child(node, key);
        if (!next) return false;
        node = *next;
    }
    if (const auto enabled = config.child(node, "Enabled")) return truth(config.nodes[*enabled].value);
    return truth(config.nodes[node].value); // Older files: "01.00: true".
}

void readRpcs3(Profile& profile, const fs::path& base, const std::string& text) {
    const Yaml config(text);
    const auto serial = utf8Lenient(profile.serial);
    for (const char* name : {"patch.yml", "imported_patch.yml"}) {
        const auto list = file_io::readText(profile.folder / name, list_limit);
        if (list.empty() || list.find(serial) == list.npos) continue;
        const Yaml yaml(list);
        for (const auto hash : yaml.nodes[0].children) {
            const auto& program = yaml.nodes[hash].key;
            if (program == "Version" || program == "Anchors") continue;
            for (const auto entry : yaml.at(hash).children) {
                const auto games = yaml.child(entry, "Games");
                if (!games) continue;
                const auto& patch = yaml.nodes[entry].key;
                std::vector<std::vector<std::string>> keys;
                for (const auto title : yaml.at(*games).children)
                    if (const auto found = yaml.child(title, serial)) {
                        const auto& versions = yaml.at(*found);
                        for (const auto& version : versions.items) keys.push_back({program, patch, yaml.nodes[title].key, serial, version});
                        if (versions.items.empty() && !versions.value.empty()) keys.push_back({program, patch, yaml.nodes[title].key, serial, versions.value});
                    }
                if (keys.empty()) continue;
                const auto author = yaml.child(entry, "Author");
                add(profile, patch, author ? std::string_view(yaml.at(*author).value) : std::string_view{});
                // One patch for every edition of the game: each has its own program and so its own entry.
                const auto option = std::find_if(profile.options.begin(), profile.options.end(), [&](const Option& item) { return item.name == wideLenient(trim(patch)); });
                if (option == profile.options.end()) continue;
                for (auto& key : keys) if (std::find(option->keys.begin(), option->keys.end(), key) == option->keys.end()) option->keys.push_back(std::move(key));
            }
        }
    }
    (void)base;
    for (auto& option : profile.options)
        option.enabled = std::any_of(option.keys.begin(), option.keys.end(), [&](const auto& key) { return patchEnabled(config, key); });
}

std::string yamlKey(std::string_view key) {
    std::string result = "\"";
    for (const char ch : key) { if (ch == '"' || ch == '\\') result += '\\'; result += ch; }
    return result + '"';
}

std::string changeRpcs3(const Option& option, const std::string& text) {
    const auto nl = newline(text);
    std::vector<std::string> all;
    if (trim(withoutBom(text)) != "{}") for (const auto line : lines(text)) all.emplace_back(line);
    const auto joined = [&] { std::string result; for (const auto& line : all) result.append(line).append(nl); return result; };
    for (const auto& path : option.keys) {
        const auto current = joined();
        const Yaml yaml(current);
        if (patchEnabled(yaml, path) == !option.enabled) continue;
        size_t node = 0, depth = 0;
        while (depth < path.size()) {
            const auto next = yaml.child(node, path[depth]);
            if (!next) break;
            node = *next; ++depth;
        }
        const auto& found = yaml.nodes[node];
        const auto spaces = [](int count) { return std::string(static_cast<size_t>(std::max(0, count)), ' '); };
        if (depth == path.size()) {
            if (const auto enabled = yaml.child(node, "Enabled")) {
                const auto& line = yaml.nodes[*enabled];
                all[line.line] = spaces(line.indent) + "Enabled: " + (option.enabled ? "false" : "true");
                continue;
            }
            if (!found.value.empty()) { all[found.line] = spaces(found.indent) + yamlKey(path.back()) + (option.enabled ? ": false" : ": true"); continue; }
        }
        if (option.enabled) continue;
        int indent = node == 0 ? 0 : found.children.empty() ? found.indent + 2 : yaml.nodes[found.children.front()].indent;
        std::vector<std::string> added;
        for (; depth < path.size(); ++depth, indent += 2) added.push_back(spaces(indent) + (depth == 0 ? path[depth] : yamlKey(path[depth])) + ":");
        added.push_back(spaces(indent) + "Enabled: true");
        const auto where = node == 0 ? all.end() : all.begin() + static_cast<std::ptrdiff_t>(found.line) + 1;
        all.insert(where, added.begin(), added.end());
    }
    return joined();
}

// ---- Xenia Canary ----------------------------------------------------------------------------------

// A patch file's patches: name, author, the line that says whether it is on.
struct XeniaPatch { std::string name, author; size_t line = std::string::npos; bool enabled = false; };
std::vector<XeniaPatch> xeniaPatches(std::string_view text) {
    std::vector<XeniaPatch> result;
    bool head = false;
    const auto all = lines(text);
    const auto value = [](std::string_view rest) {
        rest = trim(rest);
        if (rest.starts_with('"')) return std::string(rest.substr(1, rest.find('"', 1) == rest.npos ? rest.npos : rest.find('"', 1) - 1));
        return std::string(trim(rest.substr(0, rest.find('#'))));
    };
    for (size_t i = 0; i < all.size(); ++i) {
        const auto line = trim(all[i]);
        if (line.starts_with("[[")) { head = line.starts_with("[[patch]]"); if (head) result.emplace_back(); continue; }
        const auto equal = line.find('=');
        if (!head || line.starts_with('#') || equal == line.npos) continue;
        const auto key = trim(line.substr(0, equal));
        if (key == "name") result.back().name = value(line.substr(equal + 1));
        else if (key == "author") result.back().author = value(line.substr(equal + 1));
        else if (key == "is_enabled") { result.back().line = i; result.back().enabled = value(line.substr(equal + 1)) == "true"; }
    }
    std::erase_if(result, [](const XeniaPatch& patch) { return patch.name.empty() || patch.line == std::string::npos; });
    return result;
}

void readXenia(Profile& profile) {
    const auto id = utf8Lenient(profile.serial);
    for (const auto& file : filesOf(profile.folder)) {
        const auto name = utf8Lenient(file.filename().wstring());
        if (name.size() < 19 || !same(name.substr(0, 8), id) || !name.ends_with(".patch.toml")) continue;
        std::error_code ec;
        if (fs::is_symlink(file, ec)) continue;
        // "4D5307E6 - Halo 3 (TU1).patch.toml": the edition or title update it is for.
        const auto stem = name.substr(0, name.size() - 11);
        const auto open = stem.rfind('(');
        const auto edition = stem.ends_with(')') && open != stem.npos ? stem.substr(open + 1, stem.size() - open - 2) : std::string{};
        for (auto& patch : xeniaPatches(file_io::readText(file, limit)))
            profile.options.push_back({wideLenient(patch.name), edition.empty() ? patch.author : edition, patch.enabled, file});
    }
}

std::string changeXenia(const Option& option, const std::string& text) {
    const auto nl = newline(text), name = utf8Lenient(option.name);
    std::vector<std::string> all;
    for (const auto line : lines(text)) all.emplace_back(line);
    for (const auto& patch : xeniaPatches(text)) {
        if (patch.name != name || patch.enabled != option.enabled) continue;
        auto& line = all[patch.line];
        const auto at = line.find(option.enabled ? "true" : "false", line.find('='));
        if (at == line.npos) return {};
        line.replace(at, option.enabled ? 4 : 5, option.enabled ? "false" : "true");
        break;
    }
    std::string result(text.starts_with(bom) ? bom : "");
    for (const auto& line : all) result.append(line).append(nl);
    return result;
}

// ---- PPSSPP ----------------------------------------------------------------------------------------

struct Cheat { std::string name, body; bool enabled = false; size_t line = 0; };
// The cheats of one game in a CWCheat file; a heading ("_C0 -- Speed --") has no codes and is not one.
std::vector<Cheat> cheatsOf(std::string_view text, const std::string& serial, bool only_game) {
    std::vector<Cheat> result;
    bool ours = !only_game, codes = false;
    const auto close = [&] { if (!result.empty() && !codes) result.pop_back(); };
    const auto all = lines(text);
    bool open = false;
    for (size_t i = 0; i < all.size(); ++i) {
        const auto line = trim(all[i]);
        if (line.starts_with("_S")) {
            if (open) close();
            open = false;
            auto id = std::string(trim(line.substr(2)));
            std::erase(id, '-');
            ours = same(id.substr(0, 9), serial);
        } else if (ours && line.size() >= 5 && line.starts_with("_C")) {
            if (open) close();
            open = true; codes = false;
            result.push_back({std::string(trim(line.substr(3))), {}, line[2] != '0', i});
        } else if (open && (line.starts_with("_L") || line.starts_with("_M"))) {
            if (line.find_first_not_of("0xX \t", 2) != line.npos) codes = true;
            result.back().body.append(line).append("\n");
        }
    }
    if (open) close();
    return result;
}

void readPpsspp(Profile& profile, const std::string& text) {
    const auto serial = utf8Lenient(profile.serial);
    std::set<std::string> on;
    for (const auto& cheat : cheatsOf(text, serial, false)) { add(profile, cheat.name, {}); if (cheat.enabled) on.insert(cheat.name); }
    for (const auto& cheat : cheatsOf(file_io::readText(profile.folder / "cheat.db", list_limit), serial, true)) add(profile, cheat.name, {});
    for (auto& option : profile.options) option.enabled = on.contains(utf8Lenient(option.name));
}

std::string changePpsspp(const Profile& profile, const Option& option, const std::string& text) {
    const auto serial = utf8Lenient(profile.serial), name = utf8Lenient(option.name);
    const auto nl = newline(text);
    std::vector<std::string> all;
    for (const auto line : lines(text)) all.emplace_back(line);
    bool found = false;
    for (const auto& cheat : cheatsOf(text, serial, false)) {
        if (cheat.name != name) continue;
        found = true;
        auto& line = all[cheat.line];
        line[line.find("_C") + 2] = option.enabled ? '0' : '1';
    }
    if (!found) {
        if (option.enabled) return {};
        const auto known = cheatsOf(file_io::readText(profile.folder / "cheat.db", list_limit), serial, true);
        const auto cheat = std::find_if(known.begin(), known.end(), [&](const Cheat& item) { return item.name == name; });
        if (cheat == known.end()) return {};
        if (all.empty()) all.push_back("_S " + dashed(profile.serial));
        all.push_back("_C1 " + name);
        for (const auto line : lines(cheat->body)) all.emplace_back(line);
    }
    std::string result(text.starts_with(bom) ? bom : "");
    for (const auto& line : all) result.append(line).append(nl);
    return result;
}
} // namespace

bool patchFormat(Format format) {
    return format == Format::pcsx2 || format == Format::duckstation || format == Format::rpcs3 || format == Format::xenia || format == Format::ppsspp;
}

void placePatches(Profile& profile, const fs::path& base, const emulator_saves::GameQuery& game, const fs::path& lists) {
    switch (profile.format) {
    case Format::pcsx2: readPcsx2(profile, base, game, lists); break;
    case Format::duckstation: readDuckStation(profile, base, game, lists); break;
    case Format::rpcs3:
        profile.folder = base / "patches";
        profile.file = (file_io::isFolder(base / "config") ? base / "config" : base) / "patch_config.yml";
        profile.list_missing = !file_io::isFile(profile.folder / "patch.yml");
        break;
    case Format::xenia:
        profile.folder = base / "patches";
        profile.list_missing = filesOf(profile.folder).empty();
        break;
    case Format::ppsspp:
        profile.folder = base / "PSP" / "Cheats";
        profile.file = profile.folder / (profile.serial + L".ini");
        break;
    default: break;
    }
}

void readPatches(Profile& profile, const fs::path& base, const std::string& text) {
    if (profile.format == Format::rpcs3) readRpcs3(profile, base, text);
    else if (profile.format == Format::xenia) readXenia(profile);
    else if (profile.format == Format::ppsspp) readPpsspp(profile, text);
    else {
        const auto on = enabledList(text);
        for (auto& option : profile.options) option.enabled = on.contains(utf8Lenient(option.name));
    }
}

void allowCheats(const Profile& profile) {
    if (profile.format != Format::ppsspp) return;
    const auto file = profile.folder.parent_path() / "SYSTEM" / "ppsspp.ini";
    const auto text = file_io::readText(file, limit);
    const auto nl = newline(text);
    std::string result(text.starts_with(bom) ? bom : "");
    bool changed = false;
    for (const auto raw : lines(text)) {
        const auto equal = raw.find('=');
        const bool off = equal != raw.npos && same(trim(raw.substr(0, equal)), "EnableCheats") && same(trim(raw.substr(equal + 1)), "false");
        if (off) { result += "EnableCheats = True" + nl; changed = true; } else result.append(raw).append(nl);
    }
    if (changed) atomic_file::write(file, result);
}

std::optional<std::string> changePatches(const Profile& profile, const Option& option, const std::string& text) {
    switch (profile.format) {
    case Format::pcsx2:
    case Format::duckstation: return changeList(option, text);
    case Format::rpcs3: return changeRpcs3(option, text);
    case Format::xenia: return changeXenia(option, text);
    case Format::ppsspp: return changePpsspp(profile, option, text);
    default: return {};
    }
}
} // namespace emulator_mods::detail

namespace emulator_mods {
bool fetchPatches(const Profile& profile, const PatchSources& sources, const std::filesystem::path& lists) {
    using namespace detail;
    if (!profile.list_missing || !sources.download || lists.empty()) return false;
    std::error_code ec;
    fs::create_directories(lists, ec);
    if (profile.format == Format::pcsx2 || profile.format == Format::duckstation) {
        const auto file = fetchedList(profile.format, lists);
        auto part = file;
        part += ".part";
        const bool got = sources.download(profile.format == Format::pcsx2 ? L"https://github.com/PCSX2/pcsx2_patches/releases/download/latest/patches.zip" :
                                                                            L"https://github.com/duckstation/chtdb/releases/download/latest/patches.zip", part);
        if (!got || !zip_archive::Reader().open(part)) { fs::remove(part, ec); return false; }
        fs::rename(part, file, ec);
        return !ec;
    }
    if (profile.format == Format::rpcs3) {
        // The answer RPCS3's own Patch Manager asks for: the list and its checksum.
        const auto part = lists / "rpcs3-patches.part";
        const bool got = sources.download(L"https://rpcs3.net/compatibility?patch&api=v1&v=1.2", part);
        const auto answer = got ? json::parse(file_io::readText(part, list_limit), list_limit) : std::nullopt;
        fs::remove(part, ec);
        if (!answer) return false;
        const auto field = [&](std::string_view name) { const auto* value = answer->get(name); return value ? value->stringOr() : std::string{}; };
        const auto list = field("patch"), sum = field("sha256");
        if (list.empty() || !same(sum, hashing::bytesHex(hashing::Algorithm::sha256, {reinterpret_cast<const uint8_t*>(list.data()), list.size()}))) return false;
        return atomic_file::write(profile.folder / "patch.yml", std::span(reinterpret_cast<const uint8_t*>(list.data()), list.size()), false);
    }
    if (profile.format == Format::xenia && sources.extract) {
        const auto archive = lists / "xenia-patches.7z", folder = lists / "xenia-patches";
        fs::remove_all(folder, ec); fs::create_directories(folder, ec);
        // A few names bsdtar cannot write in every locale make it fail after the rest: what arrived is what counts.
        if (sources.download(L"https://github.com/xenia-canary/game-patches/releases/download/latest/game-patches.7z", archive)) sources.extract(archive, folder);
        size_t copied = 0;
        fs::create_directories(profile.folder, ec);
        for (const auto& file : filesOf(folder / "patches")) {
            std::error_code item;
            if (file.extension() == ".toml" && !fs::is_symlink(file, item) && fs::copy_file(file, profile.folder / file.filename(), fs::copy_options::skip_existing, item)) ++copied;
        }
        fs::remove_all(folder, ec); fs::remove(archive, ec);
        return copied > 0;
    }
    return false;
}
} // namespace emulator_mods
