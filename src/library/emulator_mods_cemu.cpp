#include "emulator_mods_internal.hpp"
#include <map>

namespace emulator_mods::detail {
namespace {
// Read only Cemu's own element names. Keep the rest of settings.xml byte-for-byte,
// especially presets, comments and settings written by newer emulator versions.
std::string entities(std::string text, bool encode) {
    constexpr std::pair<std::string_view, std::string_view> pairs[] = {
        {"&", "&amp;"}, {"\"", "&quot;"}, {"<", "&lt;"}, {">", "&gt;"}, {"'", "&apos;"}};
    for (size_t i = 0; i < std::size(pairs); ++i) {
        const auto [raw, escaped] = pairs[encode ? i : std::size(pairs) - i - 1];
        const auto from = encode ? raw : escaped, to = encode ? escaped : raw;
        for (size_t p = 0; (p = text.find(from, p)) != text.npos; p += to.size())
            text.replace(p, from.size(), to);
    }
    return text;
}

std::string field(std::string_view entry, const std::string& tag) {
    const auto at = entry.find("<" + tag + ">");
    if (at == entry.npos) return {};
    const auto start = at + tag.size() + 2, end = entry.find("</" + tag + ">", start);
    if (end == entry.npos) return {};
    return entities(std::string(trim(entry.substr(start, end - start))), false);
}

std::wstring pathKey(std::string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    return unicode_text::lower(fs::path(wideLenient(value)).lexically_normal().generic_wstring());
}
std::wstring cachedTitle(std::string_view xml, const fs::path& rom) {
    const auto start = xml.find("<GameCache>");
    if (start == xml.npos) return {};
    const auto stop = xml.find("</GameCache>", start);
    if (stop == xml.npos) return {};
    const auto key = pathKey(utf8Lenient(rom.wstring()));
    for (auto pos = start; (pos = xml.find("<Entry>", pos)) < stop;) {
        const auto close = xml.find("</Entry>", pos);
        if (close >= stop) return {};
        const auto row = xml.substr(pos, close - pos);
        pos = close + 8;
        if (pathKey(field(row, "path")) != key) continue;
        const auto raw = field(row, "title_id");
        auto id = number(raw, raw.starts_with("0005") ? 16 : 10);
        if (!id || (*id >> 48) != 5) continue;
        std::wstring serial(16, L'0');
        for (int i = 15; i >= 0; --i) { serial[i] = L"0123456789ABCDEF"[*id & 15]; *id >>= 4; }
        return serial;
    }
    return {};
}

struct Entry {
    size_t end = 0, flag = std::string::npos, length = 0;
    bool enabled = true, legacy = false;
};
struct Packs {
    std::map<std::wstring, Entry> entries;
    size_t insert = 0, replace = 0;
    bool wrap = false;
    bool parse(const std::string& text) {
        const auto root = text.find("<content>");
        const auto close = text.rfind("</content>");
        if (root == text.npos || close == text.npos || close < root || text.find("<!DOCTYPE") != text.npos) return false;
        const auto first = text.find("<GraphicPack", root);
        if (first == text.npos) { insert = close; wrap = true; return true; }
        if (text.find("<GraphicPack", first + 1) != text.npos) return false;
        const auto open = text.find('>', first);
        if (open >= close) return false;
        const auto tag = trim(std::string_view(text).substr(first + 12, open - first - 12));
        if (tag == "/") { insert = first; replace = open + 1 - first; wrap = true; return true; }
        if (!tag.empty()) return false;
        insert = text.find("</GraphicPack>", open);
        if (insert >= close) return false;
        for (size_t pos = open + 1; pos < insert;) {
            pos = text.find_first_not_of(" \n\t\r", pos);
            if (pos == insert) break;
            if (pos >= insert) return false;
            if (text.compare(pos, 4, "<!--") == 0) {
                const auto end = text.find("-->", pos);
                if (end >= insert) return false;
                pos = end + 3;
                continue;
            }
            if (text.compare(pos, 6, "<Entry") != 0) return false;
            Entry entry;
            const auto gt = text.find('>', pos);
            if (gt >= insert) return false;
            const bool empty = text[gt - 1] == '/';
            entry.end = gt - (empty ? 1 : 0);
            std::string filename;
            for (size_t i = pos + 6; i < entry.end;) {
                i = text.find_first_not_of(" \r\n\t", i);
                if (i == entry.end) break;
                const auto eq = text.find('=', i);
                if (eq >= entry.end) return false;
                const auto attr = trim(std::string_view(text).substr(i, eq - i));
                const auto quote = text.find_first_not_of(" \n\t\r", eq + 1);
                if (quote >= entry.end || (text[quote] != '"' && text[quote] != '\'')) return false;
                const auto end = text.find(text[quote], quote + 1);
                if (end >= entry.end) return false;
                const auto data = text.substr(quote + 1, end - quote - 1);
                if (attr == "filename") filename = entities(data, false);
                if (attr == "disabled") {
                    if (entry.flag != text.npos || (data != "1" && data != "0" && data != "true" && data != "false")) return false;
                    entry.flag = quote + 1;
                    entry.length = data.size();
                    entry.enabled = data == "false" || data == "0";
                }
                i = end + 1;
            }
            pos = gt + 1;
            if (!empty) {
                const auto end = text.find("</Entry>", pos);
                if (end >= insert) return false;
                if (filename.empty()) {
                    filename = field(std::string_view(text).substr(pos, end - pos), "filename");
                    entry.legacy = true;
                }
                pos = end + 8;
            }
            if (filename.empty() || !entries.emplace(pathKey(filename), entry).second) return false;
        }
        return true;
    }
    const Entry* find(const fs::path& base, const fs::path& file) const {
        for (const auto& candidate : {file, file.lexically_relative(base)}) {
            const auto it = entries.find(pathKey(utf8Lenient(candidate.wstring())));
            if (it != entries.end()) return &it->second;
        }
        return nullptr;
    }
};

std::optional<Option> pack(const fs::path& file, std::wstring_view serial) {
    const auto rules = file_io::readText(file, 1024 * 1024);
    bool definition = false, modern = false, matches = false;
    size_t count = 0;
    Option option;
    option.group = "Cemu";
    option.source = file;
    for (auto line : lines(rules)) {
        line = trim(line);
        if (line.empty() || line.front() == '#' || line.front() == ';') continue;
        if (line.front() == '[') {
            if (definition) break;
            if (!ascii_text::equalIgnoreCase(line, "[Definition]")) return {};
            definition = true;
        }
        const auto eq = line.find('=');
        if (eq == line.npos || !definition) continue;
        const auto key = ascii_text::lower(trim(line.substr(0, eq)));
        auto value = trim(line.substr(eq + 1));
        if (key == "version") modern = number(value).value_or(0) > 2;
        if (key == "name") option.name = wideLenient(value);
        if (key == "default") option.enabled = ascii_text::equalIgnoreCase(value, "true") || value == "1";
        if (key == "titleids") {
            while (!value.empty()) {
                const auto comma = value.find(',');
                auto id = trim(value.substr(0, comma));
                if (id.starts_with("0x") || id.starts_with("0X")) id.remove_prefix(2);
                if (ascii_text::equalIgnoreCase(id, utf8Lenient(serial))) matches = true;
                ++count;
                if (comma == value.npos) break;
                value.remove_prefix(comma + 1);
            }
        }
    }
    if (!matches || !modern) return {};
    if (option.name.empty()) option.name = file.parent_path().filename().wstring();
    option.shared = count > 1;
    return option;
}
} // namespace

void readCemu(Profile& profile, const fs::path& base, const fs::path& rom, const std::string& text) {
    if (profile.serial.empty()) profile.serial = cachedTitle(text, rom);
    if (profile.serial.empty()) return;
    Packs config;
    profile.writable = config.parse(text);
    if (!profile.writable) return;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(profile.folder, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it.depth() > 12) { it.disable_recursion_pending(); continue; }
        if (!file_io::isFolder(it->path())) continue;
        auto file = it->path() / "rules.txt";
        if (!file_io::isFile(file)) continue;
        it.disable_recursion_pending();
        auto option = pack(file, profile.serial);
        if (!option) continue;
        if (const auto* entry = config.find(base, file)) {
            if (entry->legacy) continue;
            option->enabled = entry->enabled;
        }
        profile.options.push_back(std::move(*option));
    }
    std::sort(profile.options.begin(), profile.options.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
}

std::optional<std::string> changeCemu(const Profile& profile, const Option& option, const std::string& text) {
    Packs config;
    const auto now = pack(option.source, profile.serial);
    if (!now || now->name != option.name || now->shared != option.shared || !config.parse(text)) return {};
    const auto base = profile.folder.parent_path();
    std::string updated = text;
    if (const auto* entry = config.find(base, option.source)) {
        if (entry->legacy) return {};
        if (entry->flag != text.npos) updated.replace(entry->flag, entry->length, option.enabled ? "true" : "false");
        else updated.insert(entry->end, " disabled=\"true\"");
    } else {
        if (now->enabled != option.enabled) return {};
        const auto name = entities(utf8Lenient(option.source.lexically_relative(base).generic_wstring()), true);
        const auto nl = newline(text);
        auto row = "<Entry filename=\"" + name + "\"" + (option.enabled ? " disabled=\"true\"" : "") + "/>" + nl;
        if (config.wrap) row = "<GraphicPack>" + nl + row + "</GraphicPack>" + nl;
        updated.replace(config.insert, config.replace, row);
    }
    return updated;
}
} // namespace emulator_mods::detail
