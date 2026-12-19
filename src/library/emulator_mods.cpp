#include "emulator_mods.hpp"
#include "game_serials.hpp"
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>
#include <set>

namespace emulator_mods {
namespace {
constexpr size_t limit = 1024 * 1024;
std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> result;
    for (size_t pos = text.starts_with("\xef\xbb\xbf") ? 3 : 0; pos < text.size();) {
        auto end = text.find('\n', pos);
        auto line = text.substr(pos, end - pos);
        if (line.ends_with('\r')) line.pop_back();
        result.push_back(std::move(line));
        if (end == text.npos) break;
        pos = end + 1;
    }
    return result;
}

void dolphin(Profile& profile) {
    // User-created codes only. An enabled reference alone can point at a built-in patch.
    std::string section;
    std::set<std::pair<std::string, std::string>> enabled, disabled, seen;
    for (const auto& line : lines(profile.snapshot)) {
        if (line.starts_with('[')) section = line;
        if (!line.starts_with('$')) continue;
        const auto key = line.substr(1, line.find(" [") - 1);
        if (key.empty()) continue;
        if (section == "[Gecko]" || section == "[ActionReplay]" || section == "[OnFrame]") {
            if (seen.emplace(section, key).second)
                profile.options.push_back({text_encoding::wideLenient(key), section.substr(1, section.size() - 2)});
        } else if (section.ends_with("_Enabled]")) enabled.emplace(section, key);
        else if (section.ends_with("_Disabled]")) disabled.emplace(section, key);
    }
    for (auto& option : profile.options) {
        const auto name = text_encoding::utf8Lenient(option.name);
        option.enabled = enabled.contains({"[" + option.group + "_Enabled]", name}) &&
                         !disabled.contains({"[" + option.group + "_Disabled]", name});
    }
}

std::string changeDolphin(const Profile& profile, const Option& option) {
    const auto& text = profile.snapshot;
    const std::string newline = text.find("\r\n") == text.npos ? "\n" : "\r\n";
    const auto on = "[" + option.group + "_Enabled]", off = "[" + option.group + "_Disabled]";
    const auto& destination = option.enabled ? off : on;
    const auto code = "$" + text_encoding::utf8Lenient(option.name);
    std::string result = text.starts_with("\xef\xbb\xbf") ? "\xef\xbb\xbf" : "", section;
    bool placed = false;
    for (const auto& line : lines(text)) {
        if (line.starts_with('[')) section = line;
        if ((section == on || section == off) && line.substr(0, line.find(" [")) == code) continue;
        result += line + newline;
        if (line == destination && !placed) { result += code + newline; placed = true; }
    }
    if (!placed) result += destination + newline + code + newline;
    return result;
}
} // namespace

Profile read(const emulator_saves::GameQuery& game, const emulator_saves::Environment& environment) {
    Profile result;
    const auto& id = game.emulator;
    if (id == L"pcsx2") {
        result.serial = game_serials::sonySerial(game.rom);
        return result;
    }
    const bool gc = id == L"dolphin" || id == L"primehack";
    if (gc) result.serial = text_encoding::wideLenient(game_serials::dolphinId(game.rom));
    else if (id == L"ryujinx" || id == L"eden" || id == L"citron" || id == L"yuzu")
        result.serial = game_serials::switchTitleId(game.rom);
    if (result.serial.empty() || (!gc && id != L"ryujinx")) return result;
    const auto base = emulator_saves::dataFolder(id, game.program, environment);
    if (base.empty()) return result;
    result.file = gc ? base / "GameSettings" / (result.serial + L".ini") :
                       base / "games" / unicode_text::lower(result.serial) / "mods.json";
    result.snapshot = file_io::readText(result.file, limit);
    if (result.snapshot.empty()) return result;
    if (gc) dolphin(result);
    else if (const auto doc = json::parse(result.snapshot)) {
        const auto* mods = doc->get("mods");
        if (mods && mods->type == json::Value::Type::array)
            for (const auto& mod : mods->elements) {
                const auto* name = mod.get("name");
                const auto* flag = mod.get("enabled");
                if (!name || name->stringOr().empty() || !flag || flag->type != json::Value::Type::boolean) {
                    result.options.clear();
                    break;
                }
                result.options.push_back({text_encoding::wideLenient(name->text), "Ryujinx", flag->flag});
            }
    }
    return result;
}

bool toggle(const Profile& profile, size_t index) {
    if (index >= profile.options.size() || profile.snapshot.empty()) return false;
    const auto& option = profile.options[index];
    std::string updated;
    if (option.group == "Ryujinx") {
        auto doc = json::parse(profile.snapshot);
        if (!doc || doc->properties["mods"].elements.size() <= index) return false;
        doc->properties["mods"].elements[index].properties["enabled"] = json::boolean(!option.enabled);
        updated = json::serialize(*doc);
    } else updated = changeDolphin(profile, option);
    if (updated.size() > limit || file_io::readText(profile.file, limit) != profile.snapshot) return false;
    std::error_code ec;
    auto backup = profile.file;
    backup += L".launchme-backup";
    if (!file_io::isFile(backup) && !std::filesystem::copy_file(profile.file, backup, ec)) return false;
    return atomic_file::write(profile.file, updated);
}
} // namespace emulator_mods
