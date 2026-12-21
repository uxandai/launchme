#include "emulator_mods_internal.hpp"
#include "../net/json.hpp"
#include <map>

namespace emulator_mods::detail {
namespace {
std::string value(std::string_view text) {
    text = trim(text);
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') return std::string(text.substr(1, text.size() - 2));
    return std::string(text);
}

// Qt stores one-based arrays. Old entries survive beyond either size counter.
// Retain other games, DLC selections and all unrelated settings verbatim.
struct Disabled {
    std::map<std::string, std::string> fields;
    std::vector<std::string> names;
    std::string prefix;
    fs::path load;
    size_t count = 0;
    bool exists = false, found = false;
    bool parse(const std::string& text, const std::wstring& serial) {
        const auto id = number(utf8Lenient(serial), 16);
        if (!id) return false;
        std::string_view section;
        bool default_load = false;
        for (auto line : lines(text)) {
            line = trim(line);
            if (line.starts_with('[')) {
                section = line;
                if (line == "[DisabledAddOns]") {
                    if (exists) return false;
                    exists = true;
                }
            } else if (section == "[Data%20Storage]" || section == "[Data Storage]") {
                if (line == "load_directory\\default=true") default_load = true;
                if (line.starts_with("load_directory=") && !default_load) load = wideLenient(value(line.substr(15)));
                if (default_load) load.clear();
            } else if (section == "[DisabledAddOns]" && !line.starts_with(';') && !line.starts_with('#')) {
                const auto eq = line.find('=');
                if (eq != line.npos && !fields.emplace(trim(line.substr(0, eq)), value(line.substr(eq + 1))).second) return false;
            }
        }
        if (!fields.empty() && !fields.contains("size")) return false;
        const auto size = number(fields.contains("size") ? fields.at("size") : "0");
        if (!size || *size > 65536) return false;
        count = static_cast<size_t>(*size);
        for (size_t i = 1; i <= count; ++i) {
            const auto key = std::to_string(i) + "\\title_id";
            const auto it = fields.find(key);
            if (it == fields.end()) return false;
            const auto title = number(it->second);
            if (!title) return false;
            if (title == id) {
                if (found) return false;
                found = true;
                prefix = std::to_string(i) + "\\";
            }
        }
        if (!found) { prefix = std::to_string(count + 1) + "\\"; return true; }
        const auto key = prefix + "disabled\\";
        const auto n = number(fields.contains(key + "size") ? fields.at(key + "size") : "0");
        if (!n || *n > 4096) return false;
        for (size_t i = 1; i <= *n; ++i) {
            const auto it = fields.find(key + std::to_string(i) + "\\d");
            if (it == fields.end() || it->second.empty()) return false;
            names.push_back(it->second);
        }
        return true;
    }

    std::optional<std::string> change(const std::string& text, const std::wstring& serial, const Option& mod) {
        const auto name = utf8Lenient(mod.name);
        if (name.empty() || name.find_first_of("\r\n\"\\") != name.npos) return {};
        // A Qt escape sequence cannot be safely re-emitted as a plain string.
        for (const auto& data : names) if (data.find_first_of("\r\n\"\\") != data.npos) return {};
        if (mod.enabled) names.push_back(name);
        else if (!std::erase(names, name)) return {};
        const auto nl = newline(text);
        auto output = std::string(text.starts_with(bom) ? bom : "");
        bool section = false;
        const auto emit = [&] {
            if (!found || !fields.contains("size")) output += "size=" + std::to_string(count + 1) + nl;
            if (!found) output += prefix + "title_id\\default=false" + nl + prefix + "title_id=" +
                                 std::to_string(*number(utf8Lenient(serial), 16)) + nl;
            const auto key = prefix + "disabled\\";
            output += key + "size=" + std::to_string(names.size()) + nl;
            for (size_t i = 0; i < names.size(); ++i) {
                const auto k = key + std::to_string(i + 1) + "\\d";
                auto data = names[i];
                if (data.find_first_of(",;=") != data.npos) data = "\"" + data + "\"";
                output += k + "\\default=false" + nl + k + "=" + data + nl;
            }
        };
        for (auto line : lines(text)) {
            const auto item = trim(line);
            if (item.starts_with('[')) {
                if (section) emit();
                section = item == "[DisabledAddOns]";
            } else if (section) {
                const auto k = trim(item.substr(0, item.find('=')));
                if ((!found && (k == "size" || k.starts_with(prefix))) || k.starts_with(prefix + "disabled\\")) continue;
            }
            output.append(line).append(nl);
        }
        if (!exists) output += "[DisabledAddOns]" + nl;
        if (!exists || section) emit();
        return output;
    }
};

fs::path gameFolder(const fs::path& parent, const std::wstring& serial) {
    const auto direct = parent / serial;
    if (file_io::isFolder(direct)) return direct;
    const auto lower = parent / unicode_text::lower(serial);
    return file_io::isFolder(lower) ? lower : direct;
}

std::string kind(const fs::path& folder) {
    const bool rom = file_io::isFolder(folder / "romfs") || file_io::isFolder(folder / "RomFS") || file_io::isFile(folder / "romfs.bin");
    const bool exe = file_io::isFolder(folder / "exefs") || file_io::isFolder(folder / "ExeFS") || file_io::isFile(folder / "exefs.nsp");
    if (rom || exe) return rom && exe ? "RomFS + ExeFS" : rom ? "RomFS" : "ExeFS";
    return {};
}

std::optional<json::Value> ryujinx(const std::string& text) {
    if (text.empty()) {
        auto doc = json::object();
        doc.properties["mods"] = json::array();
        return doc;
    }
    auto doc = json::parse(withoutBom(text), limit);
    if (!doc || !doc->get("mods") || doc->get("mods")->type != json::Value::Type::array) return {};
    for (const auto& entry : doc->get("mods")->elements) {
        const auto* name = entry.get("name");
        const auto* flag = entry.get("enabled");
        if (!name || name->stringOr().empty() || !flag || flag->type != json::Value::Type::boolean) return {};
    }
    return doc;
}

bool matches(const json::Value& entry, const Option& option) {
    if (!option.source.empty()) {
        const auto* path = entry.get("path");
        if (path && !path->stringOr().empty()) {
            const auto file = fs::path(wideLenient(path->text)).lexically_normal();
            return unicode_text::equalIgnoreCase(file.wstring(), option.source.wstring());
        }
    }
    return entry.get("name")->text == utf8Lenient(option.name);
}
} // namespace

void readSwitch(Profile& profile, const fs::path& base, const std::string& text) {
    const bool qt = profile.format == Format::yuzu;
    Disabled disabled;
    std::optional<json::Value> doc;
    if (qt) {
        profile.writable = disabled.parse(text, profile.serial);
        const auto load = disabled.load.is_absolute() ? disabled.load : base / "load";
        profile.folder = gameFolder(load, profile.serial);
    } else {
        doc = ryujinx(text);
        profile.writable = doc.has_value();
        profile.folder = gameFolder(base / "mods" / "contents", unicode_text::lower(profile.serial));
    }
    if (!profile.writable) return;
    std::error_code ec;
    for (fs::directory_iterator it(profile.folder, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        const auto& folder = it->path();
        const auto name = folder.filename().wstring();
        if (name.empty() || name.starts_with(L".") || !file_io::isFolder(folder)) continue;
        const auto group = kind(folder);
        if (group.empty()) continue;
        Option mod{name, group, true, folder};
        if (qt) mod.enabled = std::find(disabled.names.begin(), disabled.names.end(), utf8Lenient(name)) == disabled.names.end();
        else for (const auto& item : doc->get("mods")->elements) {
            if (matches(item, mod)) { mod.enabled = item.get("enabled")->flag; break; }
        }
        profile.options.push_back(std::move(mod));
    }
    // Some releases persist only a named profile without a conventional contents tree.
    if (!qt && !file_io::isFolder(profile.folder)) {
        for (const auto& item : doc->get("mods")->elements)
            profile.options.push_back({wideLenient(item.get("name")->text), "Ryujinx", item.get("enabled")->flag});
    } else std::sort(profile.options.begin(), profile.options.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
}

std::optional<std::string> changeSwitch(const Profile& profile, const Option& option, const std::string& text) {
    if (!option.source.empty() && kind(option.source).empty()) return {};
    if (profile.format == Format::yuzu) {
        Disabled state;
        if (!state.parse(text, profile.serial)) return {};
        return state.change(text, profile.serial, option);
    }
    auto doc = ryujinx(text);
    if (!doc) return {};
    auto& mods = doc->properties["mods"].elements;
    json::Value* entry = nullptr;
    for (auto& item : mods) if (matches(item, option)) {
        if (entry) return {}; // Ambiguous metadata from another manager.
        entry = &item;
    }
    if (!entry) {
        if (option.source.empty()) return {};
        mods.push_back(json::object());
        entry = &mods.back();
        entry->properties["name"] = json::string(utf8Lenient(option.name));
    }
    if (!option.source.empty()) entry->properties["path"] = json::string(utf8Lenient(option.source.wstring()));
    entry->properties["enabled"] = json::boolean(!option.enabled);
    return json::serialize(*doc);
}
} // namespace emulator_mods::detail
