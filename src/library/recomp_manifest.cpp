#include "recomp_manifest.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/command_line.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"
#include "mac_build.hpp"
#include "nxnative.hpp"
#include "recomp_media.hpp"

#include <algorithm>
#include <cstdlib>
#include <set>
#ifndef _WIN32
#include <fstream>
#endif

namespace recomp {
namespace fs = std::filesystem;
namespace {
using json::Value;
using text_encoding::wideLenient;

std::string str(const Value& value, std::string_view name) {
    const auto* found = value.get(name);
    return found && found->type == Value::Type::string && found->text.size() <= 4096 ? found->text : std::string{};
}
std::vector<std::string> strings(const Value* value) {
    std::vector<std::string> out;
    if (!value) return out;
    if (value->type == Value::Type::string) out.push_back(value->text);
    for (const auto& item : value->elements) if (item.type == Value::Type::string && item.text.size() <= 4096 && out.size() < 256) out.push_back(item.text);
    return out;
}
std::string scalar(const Value& value) {
    switch (value.type) {
    case Value::Type::string: return value.text;
    case Value::Type::boolean: return value.flag ? "true" : "false";
    case Value::Type::number: return json::serialize(value);
    default: return {};
    }
}
std::vector<std::pair<std::string, std::string>> values(const Value* value) {
    std::vector<std::pair<std::string, std::string>> out;
    if (value) for (const auto& [name, item] : value->properties)
        if (!name.empty() && name.find_first_of("\r\n") == name.npos) if (auto text = scalar(item); text.find_first_of("\r\n") == text.npos) out.emplace_back(name, std::move(text));
    std::sort(out.begin(), out.end()); // The parser keeps no order.
    return out;
}
Command command(const Value* value) {
    Command result;
    if (!value || value->type != Value::Type::object) return result;
    result.programs = strings(value->get("program"));
    result.arguments = strings(value->get("args"));
    result.done = strings(value->get("done"));
    result.label = wideLenient(str(*value, "label"));
    for (auto& [name, text] : values(value->get("env"))) {
        const auto upper = plainId(name);
        const bool word = std::all_of(name.begin(), name.end(), [](unsigned char c) { return c == '_' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); });
        // Never the system's own: what decides which programs and libraries run.
        static const std::set<std::string> reserved{"PATH", "PATHEXT", "COMSPEC", "SYSTEMROOT", "WINDIR", "TEMP", "TMP", "HOME", "USERPROFILE", "APPDATA", "LOCALAPPDATA", "LDPRELOAD", "LDLIBRARYPATH", "LDAUDIT"};
        if (word && !reserved.contains(upper) && !upper.starts_with("RECOMPLAUNCHER")) result.environment.emplace_back(std::move(name), std::move(text));
    }
    return result;
}
bool runsOn(std::string_view program, System system) {
    const auto name = ascii_text::lower(program);
    const bool windows = name.ends_with(".exe") || name.ends_with(".cmd") || name.ends_with(".bat");
    const bool bundle = name.ends_with(".app") || name.find(".app/") != name.npos;
    return system == System::windows ? windows : system == System::mac ? !windows && !name.ends_with(".appimage") : !windows && !bundle;
}
Check checkOf(const Value* value) {
    Check check;
    if (!value) return check;
    check.ids = strings(value->get("ids"));
    check.file = str(*value, "file"); check.iso9660 = str(*value, "iso9660"); check.xdvdfs = str(*value, "xdvdfs"); check.n64_id = str(*value, "n64_id");
    check.nx = str(*value, "nx");
    return check;
}
bool namesSheet(std::wstring_view label) {
    for (const wchar_t* sheet : {L".cue", L".gdi", L".m3u"}) if (label.find(sheet) != label.npos) return true;
    return false;
}
std::string extensionOf(const fs::path& path) {
    auto extension = ascii_text::lower(text_encoding::utf8Lenient(path.extension().wstring()));
    return extension.empty() ? extension : extension.substr(1);
}
uint32_t positiveId(const Value* value) {
    if (!value) return 0;
    if (value->type == Value::Type::number && value->numeric >= 1.0 && value->numeric <= 2147483647.0) {
        const auto whole = static_cast<uint32_t>(value->numeric);
        return static_cast<double>(whole) == value->numeric ? whole : 0;
    }
    return 0;
}
std::vector<Achievement> parseAchievementsSection(const Value* value) {
    std::vector<Achievement> out;
    if (!value || value->type != Value::Type::array) return out;
    std::set<uint32_t> seen;
    for (const auto& item : value->elements) {
        if (item.type != Value::Type::object || out.size() >= 300) continue;
        Achievement one;
        one.id = positiveId(item.get("id"));
        if (!one.id || !seen.insert(one.id).second) continue;
        one.title = wideLenient(str(item, "title"));
        one.description = wideLenient(str(item, "description"));
        one.event = str(item, "event");
        one.trigger = str(item, "trigger");
        one.type = str(item, "type");
        one.icon = str(item, "icon");
        one.native_id = positiveId(item.get("native"));
        if (const auto pts = positiveId(item.get("points")); pts == 5 || pts == 10 || pts == 25 || pts == 50) one.points = pts;
        if (const auto* bonus = item.get("bonus"); bonus && bonus->type == Value::Type::boolean) one.bonus = bonus->flag;
        if (one.title.empty() && !one.native_id && one.event.empty() && one.trigger.empty()) continue;
        out.push_back(std::move(one));
    }
    return out;
}
}

const Input* Manifest::input(std::string_view id) const {
    for (const auto& item : inputs) if (item.id == id) return &item;
    return nullptr;
}

std::optional<Manifest> parseManifest(std::string_view text, System system) {
    const auto root = json::parse(text, 1024 * 1024);
    if (!root || root->type != Value::Type::object) return {};
    const auto* format = root->get("format");
    if (!format || format->intOr() != 1) return {};
    Manifest manifest;
    manifest.start = command(root->get("start"));
    manifest.prepare = command(root->get("prepare"));
    if (const auto* prepare = root->get("prepare")) if (const auto* options = prepare->get("options")) for (const auto& item : options->elements) {
        const auto systems = strings(item.get("os"));
        if (!systems.empty() && std::find(systems.begin(), systems.end(), system == System::windows ? "windows" : system == System::mac ? "macos" : "linux") == systems.end()) continue;
        Option option{str(item, "id"), wideLenient(str(item, "label")), wideLenient(str(item, "note")), strings(item.get("args"))};
        const auto* on = item.get("default");
        option.on = on && on->type == Value::Type::boolean && on->flag;
        if (!option.id.empty() && !option.label.empty()) manifest.options.push_back(std::move(option));
    }
    if (const auto* games = root->get("games")) for (const auto& item : games->elements) {
        PackGame game{str(item, "id"), wideLenient(str(item, "name")), strings(item.get("args")), strings(item.get("inputs")), parseAchievementsSection(item.get("achievements"))};
        if (!game.id.empty() && !game.name.empty()) manifest.games.push_back(std::move(game));
    }
    if (manifest.games.size() < 2) manifest.games.clear();
    if (const auto* inputs = root->get("inputs")) for (const auto& item : inputs->elements) {
        Input input;
        input.id = str(item, "id");
        input.label = wideLenient(str(item, "label"));
        input.help = wideLenient(str(item, "help"));
        if (input.id.empty() || manifest.input(input.id) || manifest.inputs.size() >= 64) continue;
        const auto role = str(item, "role");
        if (role == "runtime" || str(item, "shared") == "nvidia.dlss") continue; // An optional extra RecompLauncher itself supplies.
        input.role = role == "disc" ? Input::Role::disc : role == "dlc" ? Input::Role::dlc : role == "update" ? Input::Role::update :
                     role == "key" ? Input::Role::key : role == "other" ? Input::Role::other : Input::Role::game;
        const auto* optional = item.get("optional");
        input.optional = optional && optional->type == Value::Type::boolean && optional->flag;
        if (const auto* formats = item.get("formats"); formats && !formats->elements.empty()) {
            input.file = input.folder = false;
            bool any = false;
            for (const auto& one : formats->elements) {
                if (str(one, "type") == "folder") { input.folder = true; continue; }
                input.file = true;
                const auto extensions = strings(one.get("extensions"));
                any |= extensions.empty();
                for (const auto& extension : extensions) {
                    auto clean = ascii_text::lower(extension);
                    if (clean.starts_with('.')) clean.erase(0, 1);
                    if (!clean.empty() && std::find(input.extensions.begin(), input.extensions.end(), clean) == input.extensions.end()) input.extensions.push_back(clean);
                }
            }
            if (any) input.extensions.clear();
            // "Your disc image (USA): .iso, .rvz": the kinds are shown on their own.
            if (const auto tail = input.label.find(L": ."); !input.extensions.empty() && tail != input.label.npos && tail) input.label.resize(tail);
        }
        input.check = checkOf(item.get("check"));
        input.sha256 = ascii_text::lower(str(item, "sha256"));
        input.into = str(item, "into"); input.name = str(item, "name");
        input.unpack = str(item, "extract") == "xdvdfs";
        input.sheet = namesSheet(input.label);
        for (const auto& game : manifest.games) if (std::find(game.inputs.begin(), game.inputs.end(), input.id) != game.inputs.end()) input.games.push_back(game.id);
        manifest.inputs.push_back(std::move(input));
    }
    // The older way to write the player's copy.
    if (const auto* game = root->get("game"); game && game->type == Value::Type::object && !manifest.input("game")) {
        Input input;
        input.id = "game";
        input.label = wideLenient(str(*game, "label"));
        const auto kind = str(*game, "kind");
        input.file = kind != "folder"; input.folder = kind == "folder" || kind == "iso_or_folder";
        input.check = checkOf(game->get("check"));
        input.sheet = namesSheet(input.label);
        manifest.inputs.insert(manifest.inputs.begin(), std::move(input));
        if (const auto* update = game->get("update"); update && update->type == Value::Type::object && !manifest.input("update")) {
            Input extra;
            extra.id = "update"; extra.role = Input::Role::update;
            extra.label = wideLenient(str(*update, "label"));
            const auto accepts = str(*update, "accepts");
            extra.file = accepts != "folder"; extra.folder = accepts.find("folder") != accepts.npos;
            const auto* optional = update->get("optional");
            extra.optional = optional && optional->type == Value::Type::boolean && optional->flag;
            extra.into = str(*update, "into"); extra.name = str(*update, "name"); extra.sha256 = ascii_text::lower(str(*update, "sha256"));
            manifest.inputs.push_back(std::move(extra));
        }
    }
    if (const auto* config = root->get("config")) for (const auto& item : config->elements) {
        Config entry;
        entry.format = str(item, "format");
        if (entry.format != "ini" && entry.format != "toml" && entry.format != "json") continue;
        if (const auto* file = item.get("file")) {
            if (file->type == Value::Type::string) entry.files.push_back({file->text, {}});
            for (const auto& place : file->elements) {
                if (place.type == Value::Type::string) entry.files.push_back({place.text, {}});
                else entry.files.push_back({str(place, "path"), str(place, "if")});
            }
        }
        entry.game_path = str(item, "game_path");
        entry.ensure = values(item.get("ensure")); entry.always = values(item.get("always")); entry.fresh = values(item.get("new"));
        manifest.config.push_back(std::move(entry));
    }
    manifest.saves = strings(root->get("saves"));
    manifest.achievements = parseAchievementsSection(root->get("achievements"));
    return manifest;
}

std::optional<AchievementList> parseAchievementList(std::string_view text) {
    const auto root = json::parse(text, 2 * 1024 * 1024);
    if (!root || root->type != Value::Type::object) return {};
    if (const auto* format = root->get("format"); format && format->intOr() != 1) return {};
    AchievementList list;
    list.game = str(*root, "game");
    list.source = str(*root, "source");
    list.console = str(*root, "console");
    list.versions = str(*root, "versions");
    list.rich_presence = str(*root, "rich_presence");
    list.voids = strings(root->get("voids"));
    list.achievements = parseAchievementsSection(root->get("achievements"));
    if (list.achievements.empty() && list.source != "native") return {};
    return list;
}

void fillUserFolders(Context& context) {
#ifdef _WIN32
    const auto variable = [](const wchar_t* name) -> fs::path {
        wchar_t text[32768]{};
        const auto length = GetEnvironmentVariableW(name, text, static_cast<DWORD>(std::size(text)));
        return length && length < std::size(text) ? fs::path(text) : fs::path{};
    };
    context.home = variable(L"USERPROFILE");
    context.local = variable(L"LOCALAPPDATA");
    context.roaming = variable(L"APPDATA");
    context.documents = context.home / L"Documents";
#else
    const auto variable = [](const char* name) { const char* text = std::getenv(name); return text ? fs::path(text) : fs::path{}; };
    context.home = variable("HOME");
#ifdef __APPLE__
    context.local = context.roaming = context.home / "Library" / "Application Support";
#else
    context.local = variable("XDG_DATA_HOME"); if (context.local.empty()) context.local = context.home / ".local" / "share";
    context.roaming = variable("XDG_CONFIG_HOME"); if (context.roaming.empty()) context.roaming = context.home / ".config";
#endif
    context.documents = context.home / "Documents";
#endif
}

std::optional<std::wstring> expand(std::string_view text, const Context& context) {
    std::wstring out;
    bool path = false;
    for (size_t at = 0; at < text.size();) {
        const auto open = text.find('{', at);
        if (open == text.npos) { out += wideLenient(text.substr(at)); break; }
        out += wideLenient(text.substr(at, open - at));
        const auto close = text.find('}', open);
        if (close == text.npos) { out += wideLenient(text.substr(open)); break; }
        const auto name = text.substr(open + 1, close - open - 1);
        at = close + 1;
        fs::path value;
        if (name == "install") value = context.install;
        else if (name == "data") value = context.data();
        else if (name == "home") value = context.home;
        else if (name == "documents") value = context.documents;
        else if (name == "local" ) value = context.local;
        else if (name == "config") value = context.roaming;
#ifdef _WIN32
        else if (name == "appdata") value = context.roaming;
#else
        else if (name == "appdata") value = context.local;
#endif
        else if (name == "pad") { out += L"xbox"; continue; }
        else if (name.starts_with("input:") || name == "game") {
            const auto given = context.inputs.find(name == "game" ? "game" : std::string(name.substr(6)));
            if (given == context.inputs.end() || given->second.empty()) return {};
            value = given->second;
        } else { out += wideLenient(text.substr(open, close - open + 1)); continue; }
        if (value.empty()) return {};
        out += value.wstring();
        path = true;
    }
#ifdef _WIN32
    if (path) std::replace(out.begin(), out.end(), L'/', L'\\');
#else
    (void)path;
#endif
    return out;
}
std::vector<std::wstring> expandArguments(const std::vector<std::string>& arguments, const Context& context) {
    std::vector<std::wstring> out;
    for (const auto& argument : arguments) {
        auto text = expand(argument, context);
        if (text) { out.push_back(std::move(*text)); continue; }
        // "--dlc" "{input:dlc1}": the switch in front of a file that is not there goes with it.
        if (argument.starts_with("{input:") && !out.empty() && out.back().starts_with(L"-") && out.back().find(L'=') == std::wstring::npos) out.pop_back();
    }
    return out;
}
fs::path insidePath(std::string_view text, const Context& context) {
    std::string plain(text);
    std::replace(plain.begin(), plain.end(), '\\', '/');
    fs::path base = context.install;
    if (plain.starts_with("{install}")) plain.erase(0, 9);
    else if (plain.starts_with("{data}")) { plain.erase(0, 6); base = context.data(); }
    else if (plain.find('{') != plain.npos || plain.find('%') != plain.npos || plain.starts_with('/') || plain.starts_with('~') || plain.find(':') != plain.npos) return {};
    while (plain.starts_with('/')) plain.erase(0, 1);
    const fs::path relative(wideLenient(plain));
    if (relative.has_root_path()) return {};
    for (const auto& part : relative) if (part == L"..") return {};
    return (base / relative).lexically_normal();
}
fs::path configFile(const Config& config, const Context& context) {
    std::error_code ec;
    for (const auto& place : config.files) {
        if (!place.condition.empty()) {
            const auto condition = insidePath(place.condition, context);
            if (condition.empty() || !fs::exists(condition, ec)) continue;
        }
        if (auto path = insidePath(place.path, context); !path.empty()) return path;
    }
    return {};
}
fs::path programOf(const Command& command, const Context& context, System system) {
    for (const auto& program : command.programs) {
        if (!runsOn(program, system)) continue;
        if (const auto path = insidePath(program, context); !path.empty()) {
            if (file_io::isFile(path)) return path;
            if (system == System::mac && extensionOf(path) == "app") if (auto inner = mac_build::programOf(path); !inner.empty()) return inner;
        }
        if (ascii_text::lower(program).ends_with(".appimage")) {
            std::error_code ec;
            for (fs::directory_iterator it(context.install, ec), end; !ec && it != end; it.increment(ec))
                if (extensionOf(it->path()) == "appimage" && it->is_regular_file(ec)) return it->path();
        }
    }
    return {};
}
std::wstring commandLine(const std::vector<std::wstring>& arguments) {
    std::wstring out;
    for (const auto& argument : arguments) {
        if (!out.empty()) out += L' ';
        out += argument.empty() || argument.find_first_of(L" \t\"'\\") != argument.npos ? command_line::quoteArgument(argument) : argument;
    }
    return out;
}

namespace {
bool literal(std::string_view value) { // TOML and JSON: numbers, booleans, quoted text and lists stay as they are.
    if (value == "true" || value == "false") return true;
    if (value.empty()) return false;
    if (value.front() == '"' || value.front() == '[' || value.front() == '{') return json::parse(value).has_value();
    const auto parsed = json::parse(value);
    return parsed && parsed->type == Value::Type::number;
}
std::string quotedToml(std::string_view value) { return json::quote(value); } // Its basic strings escape as JSON's do.
std::string_view keyOf(std::string_view line) {
    const auto equals = line.find('=');
    if (equals == line.npos) return {};
    auto key = ascii_text::trim(line.substr(0, equals));
    if (key.size() > 1 && key.front() == '"' && key.back() == '"') key = key.substr(1, key.size() - 2);
    return key;
}
std::string lineEdit(const std::string& text, const Edit& edit, bool toml) {
    const auto slash = edit.key.rfind('/');
    std::string section = slash == edit.key.npos ? std::string{} : edit.key.substr(0, slash);
    if (toml) std::replace(section.begin(), section.end(), '/', '.');
    const auto key = slash == edit.key.npos ? edit.key : edit.key.substr(slash + 1);
    const auto value = toml ? (!edit.path && literal(edit.value) ? edit.value : quotedToml(edit.value)) : edit.value;
    const std::string end = text.find("\r\n") != text.npos ? "\r\n" : "\n";
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
        const auto stop = std::min(text.find('\n', at), text.size());
        auto line = text.substr(at, stop - at);
        if (line.ends_with('\r')) line.pop_back();
        lines.push_back(std::move(line));
        at = stop + 1;
    }
    const auto written = [&] { return key + (toml ? " = " : "=") + value; };
    std::string current;
    std::optional<size_t> last; // After the section's last line with something on it.
    if (section.empty()) last = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto line = ascii_text::trim(lines[i]);
        if (line.starts_with('[')) {
            const auto close = line.rfind(']');
            current = std::string(ascii_text::trim(line.substr(1, close == line.npos ? line.npos : close - 1)));
            if (ascii_text::equalIgnoreCase(current, section)) last = i + 1;
            continue;
        }
        if (!ascii_text::equalIgnoreCase(current, section)) continue;
        if (!line.empty()) last = i + 1;
        if (line.starts_with('#') || line.starts_with(';') || !ascii_text::equalIgnoreCase(keyOf(line), key)) continue;
        if (edit.only_missing && !ascii_text::trim(line.substr(line.find('=') + 1)).empty()) return text;
        lines[i] = written();
        last.reset();
        section.clear();
        std::string out;
        for (const auto& item : lines) out += item + end;
        return out;
    }
    if (last) lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(*last), written());
    else {
        if (!lines.empty() && !ascii_text::trim(lines.back()).empty()) lines.emplace_back();
        lines.push_back('[' + section + ']');
        lines.push_back(written());
    }
    std::string out;
    for (const auto& item : lines) out += item + end;
    return out;
}
}

std::string editConfig(std::string text, const std::string& format, const std::vector<Edit>& edits) {
    if (format != "json") {
        for (const auto& edit : edits) if (!edit.key.empty()) text = lineEdit(text, edit, format == "toml");
        return text;
    }
    auto root = text.empty() ? std::optional(json::object()) : json::parse(text, 4 * 1024 * 1024);
    if (!root || root->type != Value::Type::object) return text; // Not ours to repair.
    for (const auto& edit : edits) {
        auto* node = &*root;
        std::string_view rest = edit.key;
        bool open = !rest.empty();
        while (open) {
            const auto slash = rest.find('/');
            auto& next = node->properties[std::string(rest.substr(0, slash))];
            if (slash == rest.npos) {
                const bool empty = next.type == Value::Type::null_value || (next.type == Value::Type::string && next.text.empty());
                if (!edit.only_missing || empty) next = !edit.path && literal(edit.value) ? *json::parse(edit.value) : json::string(edit.value);
                break;
            }
            if (next.type != Value::Type::object) next = json::object();
            node = &next;
            rest.remove_prefix(slash + 1);
        }
    }
    return json::serialize(*root);
}

bool writeConfigs(const Manifest& manifest, const Context& context) {
    bool good = true;
    std::set<fs::path> created;
    for (const auto& config : manifest.config) {
        const auto file = configFile(config, context);
        if (file.empty()) continue;
        std::vector<Edit> edits;
        std::error_code ec;
        const bool fresh = !fs::exists(file, ec) || created.contains(file);
        const auto text_of = [&](const std::string& value) { const auto text = expand(value, context); return text ? text_encoding::utf8Lenient(*text) : std::string{}; };
        if (fresh) for (const auto& [key, value] : config.fresh) edits.push_back({key, text_of(value), false, false});
        for (const auto& [key, value] : config.ensure) edits.push_back({key, text_of(value), false, true});
        for (const auto& [key, value] : config.always) edits.push_back({key, text_of(value), false, false});
        if (!config.game_path.empty()) {
            auto copy = context.inputs.find("game");
            if (copy == context.inputs.end()) copy = context.inputs.find("disc1");
            if (copy != context.inputs.end()) edits.push_back({config.game_path, text_encoding::utf8Lenient(copy->second.wstring()), true, false});
        }
        if (edits.empty()) continue;
        created.insert(file);
        const auto before = file_io::readText(file, 4 * 1024 * 1024);
        if (before.empty() && fs::exists(file, ec) && fs::file_size(file, ec) > 0) { good = false; continue; } // Too large or unreadable.
        const auto after = editConfig(before, config.format, edits);
        if (after != before && !atomic_file::write(file, after)) good = false;
    }
    return good;
}

Checked checkInput(const Input& input, const fs::path& path, const std::function<bool()>& cancel) {
    std::error_code ec;
    const bool folder = fs::is_directory(path, ec), file = !folder && fs::is_regular_file(path, ec);
    if (!folder && !file) return {Verdict::missing, {}};
    if ((folder && !input.folder) || (file && !input.file)) return {Verdict::wrong_kind, {}};
    const auto extension = extensionOf(path);
    if (file && !input.extensions.empty() && std::find(input.extensions.begin(), input.extensions.end(), extension) == input.extensions.end()) return {Verdict::wrong_kind, {}};
    if (file && fs::file_size(path, ec) == 0) return {Verdict::damaged, {}};
    bool proven = false;
    const auto& check = input.check;
    if (!check.nx.empty()) return nxnative::check(input, path);
    if (!check.ids.empty() || !check.n64_id.empty()) {
        const auto found = contentIds(path);
        const auto wanted = [&](const std::string& id) {
            if (!check.n64_id.empty() && sameId(check.n64_id, id)) return true;
            return std::any_of(check.ids.begin(), check.ids.end(), [&](const auto& one) { return sameId(one, id); });
        };
        if (std::any_of(found.begin(), found.end(), wanted)) proven = true;
        else if (!found.empty()) return {Verdict::wrong_game, found.front()};
    }
    if (folder && !check.file.empty()) {
        const auto wanted = insidePath(check.file, Context{path, {}, {}, {}, {}, {}});
        if (wanted.empty() || !fs::exists(wanted, ec)) {
            const auto name = fs::path(wideLenient(check.file)).filename().wstring();
            bool there = false; // Another letter case on a system that minds it.
            for (fs::directory_iterator it(wanted.parent_path(), ec), end; !ec && it != end; it.increment(ec))
                there |= ascii_text::equalIgnoreCase(text_encoding::utf8Lenient(it->path().filename().wstring()), text_encoding::utf8Lenient(name));
            if (!there) return {Verdict::wrong_game, {}};
        }
        proven = true;
    }
    const bool image = file && (extension == "iso" || extension == "xiso" || extension == "bin" || extension == "cue" || extension == "img");
    if (image && !check.xdvdfs.empty()) {
        const auto disc = XboxDisc::open(path);
        if (!disc) return {Verdict::wrong_game, {}};
        if (!disc->find(check.xdvdfs)) return {Verdict::wrong_game, {}};
        proven = true;
    }
    if (image && !check.iso9660.empty()) {
        if (!isoHasFile(dataTrack(path), check.iso9660)) {
            const auto found = contentIds(path);
            return {Verdict::wrong_game, found.empty() ? std::string{} : found.front()};
        }
        proven = true;
    }
    if (file && input.sha256.size() == 64) {
        const auto digest = hashing::fileHex(hashing::Algorithm::sha256, path, cancel);
        if (digest.empty()) return {Verdict::missing, {}};
        if (digest != input.sha256) return {Verdict::wrong_game, {}};
        proven = true;
    }
    return {proven ? Verdict::good : Verdict::unchecked, {}};
}
fs::path gamePath(const Input& input, const fs::path& picked) { return input.sheet ? picked : dataTrack(picked); }

int inputFor(const Manifest& manifest, const fs::path& path, const std::map<std::string, fs::path>& given) {
    std::error_code ec;
    const bool folder = fs::is_directory(path, ec);
    const auto extension = extensionOf(path);
    const auto ids = contentIds(path);
    int best = -1, score = 0;
    for (size_t i = 0; i < manifest.inputs.size(); ++i) {
        const auto& input = manifest.inputs[i];
        if (folder ? !input.folder : !input.file) continue;
        const bool listed = std::find(input.extensions.begin(), input.extensions.end(), extension) != input.extensions.end();
        if (!folder && !input.extensions.empty() && !listed) continue;
        const auto free = given.find(input.id) == given.end() || given.find(input.id)->second.empty();
        const bool known = std::any_of(ids.begin(), ids.end(), [&](const auto& id) {
            return std::any_of(input.check.ids.begin(), input.check.ids.end(), [&](const auto& wanted) { return sameId(wanted, id); }); });
        const int value = 1 + (known ? 40 : 0) + (free ? 20 : 0) + (listed ? 6 : 0) + (input.optional ? 0 : 3) + (!input.check.nx.empty() ? nxnative::suits(input, path) : 0) + (!folder && input.name == text_encoding::utf8Lenient(path.filename().wstring()) ? 30 : 0);
        if (value > score) { score = value; best = static_cast<int>(i); }
    }
    return best;
}

namespace {
bool has(const std::map<std::string, fs::path>& given, const std::string& id) { const auto found = given.find(id); return found != given.end() && !found->second.empty(); }
}
std::vector<const PackGame*> playable(const Manifest& manifest, const std::map<std::string, fs::path>& given) {
    std::vector<const PackGame*> out;
    for (const auto& game : manifest.games)
        if (std::all_of(game.inputs.begin(), game.inputs.end(), [&](const auto& id) { const auto* input = manifest.input(id); return !input || input->optional || has(given, id); })) out.push_back(&game);
    return out;
}
bool complete(const Manifest& manifest, const std::map<std::string, fs::path>& given) {
    for (const auto& input : manifest.inputs) if (!input.optional && input.games.empty() && !has(given, input.id)) return false;
    return manifest.games.empty() || !playable(manifest, given).empty();
}
}
