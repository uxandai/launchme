#include "emulator_mods_internal.hpp"
#include "game_serials.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/hashing.hpp"

namespace emulator_mods {
namespace {
using namespace detail;

// Dolphin merges shipped definitions with the user's selections. A reference on its
// own is not a definition. Never edit Sys or copy code bodies into the user's INI.
using Code = std::pair<std::string, std::string>;
struct DolphinCodes {
    std::set<Code> seen, enabled;
    void append(Profile& profile, std::string_view text) {
        std::string group;
        enum { other, definition, on, off } mode = other;
        for (auto line : lines(text)) {
            line = trim(line);
            if (line.starts_with('[')) {
                mode = other;
                if (!line.ends_with(']')) continue;
                auto part = line.substr(1, line.size() - 2);
                if (part.ends_with("_Enabled")) { mode = on; part.remove_suffix(8); }
                else if (part.ends_with("_Disabled")) { mode = off; part.remove_suffix(9); }
                else mode = definition;
                if (part != "Gecko" && part != "OnFrame" && part != "ActionReplay") mode = other;
                group = part;
                continue;
            }
            if (mode == other || !line.starts_with('$')) continue;
            line.remove_prefix(1);
            const auto name = trim(line.substr(0, line.find(" [")));
            if (name.empty()) continue;
            const Code key{group, std::string(name)};
            if (mode == on) enabled.insert(key);
            else if (mode == off) enabled.erase(key);
            else if (seen.insert(key).second) profile.options.push_back({wideLenient(name), group});
        }
    }
};

void dolphin(Profile& profile, const fs::path& program, const std::string& text) {
    DolphinCodes codes;
    auto sys = program.parent_path() / "Sys" / "GameSettings";
#if defined(__APPLE__) // Dolphin.app, or the program inside it.
    auto bundle = program;
    while (bundle.has_relative_path() && bundle.extension() != ".app") bundle = bundle.parent_path();
    if (bundle.extension() == ".app") sys = bundle / "Contents" / "Resources" / "Sys" / "GameSettings";
#elif !defined(_WIN32) // Beside it (an unpacked build), its package's shared files, Flatpak's.
    for (const auto& folder : {sys, program.parent_path().parent_path() / "share" / "dolphin-emu" / "sys" / "GameSettings", fs::path("/usr/share/dolphin-emu/sys/GameSettings"),
             fs::path("/var/lib/flatpak/app/org.DolphinEmu.dolphin-emu/current/active/files/share/dolphin-emu/sys/GameSettings")})
        if (std::error_code ec; fs::is_directory(folder, ec)) { sys = folder; break; }
#endif
    for (const auto& id : {profile.serial.substr(0, 3), profile.serial}) {
        if (program.is_absolute()) codes.append(profile, file_io::readText(sys / (id + L".ini"), limit));
    }
    codes.append(profile, file_io::readText(profile.folder / (profile.serial.substr(0, 3) + L".ini"), limit));
    codes.append(profile, text);
    for (auto& option : profile.options)
        option.enabled = codes.enabled.contains({option.group, utf8Lenient(option.name)});
}

std::string changeDolphin(const Option& option, const std::string& text) {
    const auto nl = newline(text);
    const auto on = "[" + option.group + "_Enabled]", off = "[" + option.group + "_Disabled]";
    const auto& destination = option.enabled ? off : on;
    const auto code = "$" + utf8Lenient(option.name);
    std::string result(text.starts_with(bom) ? bom : "");
    std::string_view section;
    bool placed = false;
    for (auto line : lines(text)) {
        const auto token = trim(line);
        if (token.starts_with('[')) section = token;
        if ((section == on || section == off) && trim(token.substr(0, token.find(" ["))) == code) continue;
        result.append(line).append(nl);
        if (token == destination && !placed) { result += code + nl; placed = true; }
    }
    if (!placed) result += destination + nl + code + nl;
    return result;
}

std::optional<std::string> contents(const fs::path& path) {
    std::error_code ec;
    if (!fs::exists(path, ec) && !ec) return std::string{};
    if (ec || fs::is_symlink(path, ec) || ec) return {};
    auto bytes = file_io::readText(path, limit);
    if (bytes.empty() || bytes.find('\0') != bytes.npos) return {};
    return bytes;
}
std::string digest(const std::string& bytes) {
    return hashing::bytesHex(hashing::Algorithm::sha256, {reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()});
}
std::string xeniaDigest(const Profile& profile) {
    std::set<fs::path> files;
    for (const auto& option : profile.options) files.insert(option.source);
    std::string all;
    for (const auto& file : files) all += contents(file).value_or("") + '\n';
    return files.empty() ? std::string{} : digest(all);
}
} // namespace

bool patches(const Profile& profile) { return patchFormat(profile.format); }

Profile read(const emulator_saves::GameQuery& game, const emulator_saves::Environment& environment,
             bool load_options, const fs::path& lists) {
    Profile result;
    auto id = unicode_text::lower(game.emulator);
    // An unrecognized Switch program must never edit an unrelated emulator in AppData.
    if (id == L"switch") {
        result.serial = game_serials::switchTitleId(game.rom);
        if (!load_options || result.serial.empty() || !game.program.is_absolute()) return result;
        const auto dir = game.program.parent_path();
        auto portable = environment;
        auto known = game;
        if (file_io::isFile(dir / "user" / "config" / "qt-config.ini")) {
            known.emulator = L"yuzu";
            portable.folders[known.emulator] = dir / "user";
        } else if (file_io::isFolder(dir / "portable" / "mods" / "contents")) {
            known.emulator = L"ryujinx";
            portable.folders[known.emulator] = dir / "portable";
        } else return result;
        return read(known, portable);
    }
    if (id == L"pcsx2" || id == L"duckstation" || id == L"rpcs3" || id == L"ppsspp") {
        result.format = id == L"pcsx2" ? Format::pcsx2 : id == L"duckstation" ? Format::duckstation : id == L"rpcs3" ? Format::rpcs3 : Format::ppsspp;
        result.serial = game_serials::sonySerial(game.rom);
    } else if (id == L"xenia") {
        result.format = Format::xenia;
        result.serial = game_serials::xbox360TitleId(game.rom);
    } else if (id == L"dolphin" || id == L"primehack") {
        result.format = Format::dolphin;
        result.serial = wideLenient(game_serials::dolphinId(game.rom));
    } else if (id == L"cemu") {
        result.format = Format::cemu;
        result.serial = game_serials::wiiuTitleId(game.rom);
    } else {
        if (id == L"lichii") id = L"eden";
        if (id == L"suyu" || id == L"sudachi" || id == L"torzu") id = L"yuzu";
        if (id == L"ryubing") id = L"ryujinx";
        if (id != L"ryujinx" && id != L"eden" && id != L"citron" && id != L"yuzu") return result;
        result.format = id == L"ryujinx" ? Format::ryujinx : Format::yuzu;
        result.serial = game_serials::switchTitleId(game.rom);
    }
    if (result.serial.empty() && result.format != Format::cemu && result.format != Format::pcsx2) return result;
    if (!load_options) return result;
    const auto base = emulator_saves::dataFolder(id, game.program, environment);
    if (!base.is_absolute()) return result;
    switch (result.format) {
    case Format::dolphin:
        result.folder = base / "GameSettings";
        result.file = result.folder / (result.serial + L".ini");
        break;
    case Format::ryujinx:
        result.file = base / "games" / unicode_text::lower(result.serial) / "mods.json";
        break;
    case Format::yuzu: result.file = base / "config" / "qt-config.ini"; break;
    case Format::cemu:
        result.folder = base / "graphicPacks";
        result.file = base / "settings.xml";
        break;
    default:
        placePatches(result, base, game, lists);
        if (result.format == Format::xenia) { // The choice is in the patches' own files, one for each edition.
            readPatches(result, base, {});
            result.snapshot = xeniaDigest(result);
            return result;
        }
        if (result.file.empty()) return result; // Which edition of the game this is could not be told.
        break;
    }
    const auto text = contents(result.file);
    if (!text) { result.writable = false; return result; }
    result.snapshot = digest(*text);
    if (patchFormat(result.format)) readPatches(result, base, *text);
    else if (result.format == Format::dolphin) dolphin(result, game.program, *text);
    else if (result.format == Format::cemu) readCemu(result, base, game.rom, *text);
    else readSwitch(result, base, *text);
    return result;
}

bool toggle(const Profile& profile, size_t index) {
    if (!profile.writable || index >= profile.options.size() || profile.snapshot.empty()) return false;
    const auto& option = profile.options[index];
    const bool xenia = profile.format == Format::xenia;
    const auto& file = xenia ? option.source : profile.file;
    const auto text = contents(file);
    if (!text || (xenia ? xeniaDigest(profile) : digest(*text)) != profile.snapshot) return false;
    std::optional<std::string> updated;
    switch (profile.format) {
    case Format::dolphin: updated = changeDolphin(option, *text); break;
    case Format::cemu: updated = changeCemu(profile, option, *text); break;
    case Format::ryujinx:
    case Format::yuzu: updated = changeSwitch(profile, option, *text); break;
    default: updated = changePatches(profile, option, *text); break;
    }
    if (!updated || updated->empty() || *updated == *text || updated->size() > limit) return false;
    std::error_code ec;
    if (!text->empty()) {
        auto backup = file;
        backup += L".launchme-backup";
        if (!file_io::isFile(backup) && !fs::copy_file(file, backup, ec)) return false;
    }
    if (contents(file) != text) return false;
    if (!atomic_file::write(file, std::span(reinterpret_cast<const uint8_t*>(updated->data()), updated->size()), !text->empty())) return false;
    if (!option.enabled) allowCheats(profile);
    return true;
}
} // namespace emulator_mods
