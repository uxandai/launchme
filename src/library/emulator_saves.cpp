#include "emulator_saves.hpp"
#include "game_serials.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/user_config.hpp"

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <functional>
#include <set>

namespace emulator_saves {
namespace {
namespace fs = std::filesystem;
using file_io::isFile;
using file_io::isFolder;

std::wstring lower(std::wstring_view text) {
    std::wstring result(text);
    for (auto& ch : result) ch = static_cast<wchar_t>(std::towlower(ch));
    return result;
}
bool startsWithNoCase(std::wstring_view text, std::wstring_view prefix) {
    return text.size() >= prefix.size() && lower(text.substr(0, prefix.size())) == lower(prefix);
}
// "Castlevania - Symphony of the Night (USA)" -> "castlevaniasymphonyofthenight".
std::wstring fold(std::wstring_view text) {
    std::wstring result;
    int depth = 0;
    for (const auto ch : text) {
        if (ch == L'(' || ch == L'[') { ++depth; continue; }
        if (ch == L')' || ch == L']') { depth = std::max(0, depth - 1); continue; }
        if (depth == 0 && std::iswalnum(ch)) result += static_cast<wchar_t>(std::towlower(ch));
    }
    return result;
}

fs::path firstFolder(std::initializer_list<fs::path> candidates) {
    for (const auto& candidate : candidates) if (!candidate.empty() && isFolder(candidate)) return candidate;
    return {};
}

// A value of an INI, TOML, YAML or cfg line: key = value / key: value, its quotes taken off; `section`
// ("Folders") limits it to that [section]. Empty: not there.
std::string configValue(const std::string& text, std::string_view key, std::string_view section = {}) {
    std::string current;
    size_t at = 0;
    while (at < text.size()) {
        auto end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string_view line(text.data() + at, end - at);
        at = end + 1;
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
        if (line.starts_with('[') && line.ends_with(']')) { current = std::string(line.substr(1, line.size() - 2)); continue; }
        if (!section.empty() && !std::equal(current.begin(), current.end(), section.begin(), section.end(),
                                            [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); })) continue;
        if (line.size() <= key.size() ||
            !std::equal(key.begin(), key.end(), line.begin(), [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); })) continue;
        auto rest = line.substr(key.size());
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.remove_prefix(1);
        if (rest.empty() || (rest.front() != '=' && rest.front() != ':')) continue;
        rest.remove_prefix(1);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.remove_prefix(1);
        if (rest.size() >= 2 && (rest.front() == '"' || rest.front() == '\'') && rest.back() == rest.front()) rest = rest.substr(1, rest.size() - 2);
        return std::string(rest);
    }
    return {};
}

std::string readConfig(const fs::path& file) { return file.empty() ? std::string{} : file_io::readTextWithoutBom(file, 4 * 1024 * 1024); }

// A configured path: RetroArch's ":\saves" and RPCS3's $(EmulatorDir) are the program's folder,
// a relative one is under `base`; "default" and empty are nothing.
fs::path pathValue(const std::string& value, const fs::path& base) {
    auto text = text_encoding::wideLenient(value);
    if (text.empty() || lower(text) == L"default") return {};
    for (std::wstring::size_type at; (at = text.find(L"\\\\")) != std::wstring::npos;) text.replace(at, 2, L"\\"); // Qt's escaped backslashes.
    if (const auto at = text.find(L"$(EmulatorDir)"); at != std::wstring::npos) text.replace(at, 14, (base / L"").wstring());
    if (text.starts_with(L":\\") || text.starts_with(L":/")) return (base / text.substr(2)).lexically_normal();
    fs::path path(text);
    return (path.is_absolute() ? path : base / path).lexically_normal();
}

fs::path firstFile(std::initializer_list<fs::path> candidates) {
    for (const auto& candidate : candidates) if (!candidate.empty() && isFile(candidate)) return candidate;
    return {};
}

std::vector<fs::path> children(const fs::path& folder, bool folders) {
    std::vector<fs::path> found;
    std::error_code ec;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code item_ec;
        if (folders ? it->is_directory(item_ec) : it->is_regular_file(item_ec)) found.push_back(it->path());
    }
    std::sort(found.begin(), found.end());
    return found;
}

// Where one emulator keeps things: its user folder, its save and state folders, more save folders.
struct Places {
    fs::path base, saves, states;
    std::vector<fs::path> extra;
    bool saves_by_rom = false, states_by_rom = false; // Beside the ROM (RetroArch's content folder, melonDS's default).
};

// "switch2", the profile a Switch 2 emulator is set up in by hand, and "switch", a Switch program Launchme does not know
// by name: such programs keep their data as the yuzu family does, or as Ryujinx.
bool anySwitch(std::wstring_view id) { return id == L"switch" || id == L"switch2"; }
std::wstring_view switchLayout(std::wstring_view id, const fs::path& program, const Environment& env) {
    if (!anySwitch(id)) return id;
    const auto chosen = env.folders.find(std::wstring(id));
    const auto stem = lower(program.stem().wstring());
    const bool ryujinx = stem.starts_with(L"ryujinx") || stem.starts_with(L"ryubing") || (!program.empty() && isFolder(program.parent_path() / L"portable" / L"bis")) ||
                         (chosen != env.folders.end() && isFolder(chosen->second / L"bis"));
    return ryujinx ? L"ryujinx" : L"yuzu";
}

// A yuzu-family emulator's user folder: portable (user\ or nand\ beside the program), else the per-user folder named after
// the program or its folder (forks: lichii.exe → %APPDATA%\lichii), the emulator, then the forks Launchme knows.
fs::path yuzuFamilyFolder(std::wstring_view id, const fs::path& program, const Environment& env) {
    const auto exe = program.empty() ? fs::path{} : program.parent_path();
    if (!exe.empty() && isFolder(exe / L"nand") && !isFolder(exe / L"user" / L"nand")) return exe; // Right beside the program.
    if (!exe.empty() && isFolder(exe / L"user")) return exe / L"user";
    if (!exe.empty() && anySwitch(id)) // A folder of another name beside it: data\nand\user\save.
        for (const auto& child : children(exe, true)) if (isFolder(child / L"nand" / L"user" / L"save")) return child;
    std::vector<std::wstring> names;
    const auto add = [&](std::wstring name) {
        name = lower(name);
        if (!name.empty() && std::find(names.begin(), names.end(), name) == names.end()) names.push_back(std::move(name));
    };
    if (!program.empty()) {
        auto stem = lower(program.stem().wstring());
        for (const auto* suffix : {L"-cmd", L"_cmd", L"-qt", L"_qt", L"-cli", L".appimage"})
            if (stem.size() > std::wcslen(suffix) && stem.ends_with(suffix)) stem.resize(stem.size() - std::wcslen(suffix));
        // A fork that kept the emulator's program name (Lichii\eden.exe) is told by its folder first.
        const bool generic = stem == lower(id);
        if (!generic) add(stem);
        if (!exe.empty()) {
            const auto folder = exe.filename().wstring();
            add(folder);
            add(folder.substr(0, folder.find_first_of(L" -_."))); // "Lichii-Windows-0.3", "lichii_win64": its first word.
        }
        add(stem);
    }
    // A program that is none of them: its own folder or none, never another emulator's saves.
    if (!anySwitch(id) || program.empty()) add(std::wstring(id));
    if (!anySwitch(id) || program.empty()) for (const auto* fork : {L"eden", L"lichii", L"citron", L"suyu", L"sudachi", L"torzu", L"yuzu"}) add(fork);
    // A folder of this family: its config or NAND, so an unrelated folder named like the program is not taken.
    const auto family = [](const fs::path& folder) {
        return isFile(folder / L"config" / L"qt-config.ini") || isFolder(folder / L"nand") || isFolder(folder / L"keys");
    };
    for (const auto& name : names)
        for (const auto& root : {env.app_data, env.local_app_data})
            if (!root.empty() && family(root / name)) return root / name;
    return {};
}

Places places(std::wstring_view id, const fs::path& program, const Environment& env) {
    Places p;
    const auto exe = program.empty() ? fs::path{} : program.parent_path();
    // The data folder the player chose replaces the one found (its configuration is read from there, as usual).
    fs::path own;
    if (const auto chosen = env.folders.find(std::wstring(id)); chosen != env.folders.end() && isFolder(chosen->second)) own = chosen->second;
    const auto pick = [&](fs::path found) { return own.empty() ? std::move(found) : own; };
    const auto flatpak = [&](std::wstring_view app, std::wstring_view kind, std::wstring_view name) {
        return env.windows || env.home.empty() ? fs::path{} : env.home / L".var" / L"app" / app / kind / name;
    };
    if (id == L"retroarch") {
        p.base = pick(isFile(exe / L"retroarch.cfg") ? exe : firstFolder({env.app_data / L"RetroArch", env.app_data / L"retroarch",
                                                                      flatpak(L"org.libretro.RetroArch", L"config", L"retroarch")}));
        const auto cfg = readConfig(p.base / L"retroarch.cfg");
        const auto root = exe.empty() || !own.empty() ? p.base : exe;
        p.saves = pathValue(configValue(cfg, "savefile_directory"), root);
        p.states = pathValue(configValue(cfg, "savestate_directory"), root);
        if (p.saves.empty()) p.saves = p.base / L"saves";
        if (p.states.empty()) p.states = p.base / L"states";
        p.saves_by_rom = configValue(cfg, "savefiles_in_content_dir") == "true";
        p.states_by_rom = configValue(cfg, "savestates_in_content_dir") == "true";
    } else if (id == L"dolphin" || id == L"primehack") {
        const bool prime = id == L"primehack";
        p.base = pick((isFile(exe / L"portable.txt") || isFolder(exe / L"User")) ? exe / L"User" :
                 prime ? firstFolder({env.documents / L"PrimeHack", env.app_data / L"PrimeHack", env.local_app_data / L"primehack",
                                      flatpak(L"io.github.shiiion.primehack", L"data", L"primehack")}) :
                         firstFolder({env.documents / L"Dolphin Emulator", env.app_data / L"Dolphin Emulator", env.local_app_data / L"dolphin-emu", env.local_app_data / L"Dolphin",
                                      flatpak(L"org.DolphinEmu.dolphin-emu", L"data", L"dolphin-emu")}));
        if (!p.base.empty()) { p.saves = p.base / L"GC"; p.states = p.base / L"StateSaves"; p.extra = {p.base / L"Wii" / L"title"}; }
    } else if (id == L"pcsx2") {
        p.base = pick((isFile(exe / L"portable.ini") || isFile(exe / L"portable.txt") || isFolder(exe / L"inis")) ? exe :
                 firstFolder({env.documents / L"PCSX2", env.app_data / L"PCSX2", flatpak(L"net.pcsx2.PCSX2", L"config", L"PCSX2")}));
        const auto ini = readConfig(p.base / L"inis" / L"PCSX2.ini");
        p.saves = pathValue(configValue(ini, "MemoryCards", "Folders"), p.base);
        p.states = pathValue(configValue(ini, "Savestates", "Folders"), p.base);
        if (p.saves.empty() && !p.base.empty()) p.saves = p.base / L"memcards";
        if (p.states.empty() && !p.base.empty()) p.states = p.base / L"sstates";
    } else if (id == L"duckstation") {
        p.base = pick((isFile(exe / L"portable.txt") || isFile(exe / L"settings.ini")) ? exe :
                 firstFolder({env.documents / L"DuckStation", env.local_app_data / L"duckstation", flatpak(L"org.duckstation.DuckStation", L"data", L"duckstation")}));
        const auto ini = readConfig(p.base / L"settings.ini");
        p.saves = pathValue(configValue(ini, "Directory", "MemoryCards"), p.base);
        if (p.saves.empty() && !p.base.empty()) p.saves = p.base / L"memcards";
        if (!p.base.empty()) p.states = p.base / L"savestates";
    } else if (id == L"rpcs3") {
        p.base = pick((isFolder(exe / L"config") || isFile(exe / L"vfs.yml")) ? exe :
                 firstFolder({env.app_data / L"rpcs3", env.app_data / L"RPCS3", flatpak(L"net.rpcs3.RPCS3", L"config", L"rpcs3")}));
        const auto vfs = readConfig(firstFile({p.base / L"config" / L"vfs.yml", p.base / L"vfs.yml"}));
        auto hdd = pathValue(configValue(vfs, "/dev_hdd0/"), p.base);
        if (hdd.empty() && !p.base.empty()) hdd = p.base / L"dev_hdd0";
        for (const auto& user : children(hdd / L"home", true)) if (isFolder(user / L"savedata")) p.extra.push_back(user / L"savedata");
    } else if (id == L"shadps4") {
        p.base = pick(isFolder(exe / L"user") ? exe / L"user" : firstFolder({env.app_data / L"shadPS4", env.local_app_data / L"shadPS4"}));
        for (const auto& root : {own, exe.empty() ? fs::path{} : exe / L"user", env.app_data / L"shadPS4", env.local_app_data / L"shadPS4"}) {
            if (root.empty()) continue;
            if (isFolder(root / L"savedata")) p.extra.push_back(root / L"savedata");
            for (const auto& user : children(root / L"home", true)) if (isFolder(user / L"savedata")) p.extra.push_back(user / L"savedata");
        }
    } else if (id == L"vita3k") {
        const auto config = readConfig(firstFile({exe / L"config.yml", env.app_data / L"Vita3K" / L"Vita3K" / L"config.yml",
                                                  env.local_app_data / L"Vita3K" / L"Vita3K" / L"config.yml"}));
        p.base = pick(pathValue(configValue(config, "pref-path"), exe));
        if (p.base.empty()) p.base = pick(isFolder(exe / L"ux0") ? exe : firstFolder({env.app_data / L"Vita3K" / L"Vita3K", env.local_app_data / L"Vita3K" / L"Vita3K"}));
        if (!p.base.empty()) p.saves = p.base / L"ux0" / L"user" / L"00" / L"savedata";
    } else if (id == L"ppsspp") {
        p.base = pick(isFolder(exe / L"memstick") ? exe / L"memstick" :
                 firstFolder({env.documents / L"PPSSPP", env.app_data / L"ppsspp", flatpak(L"org.ppsspp.PPSSPP", L"config", L"ppsspp")}));
        if (!p.base.empty()) { p.saves = p.base / L"PSP" / L"SAVEDATA"; p.states = p.base / L"PSP" / L"PPSSPP_STATE"; }
    } else if (id == L"cemu") {
        p.base = pick(isFolder(exe / L"portable") ? exe / L"portable" : (isFile(exe / L"settings.xml") || isFolder(exe / L"mlc01")) ? exe :
                 firstFolder({env.app_data / L"Cemu", env.local_app_data / L"Cemu", flatpak(L"info.cemu.Cemu", L"data", L"Cemu")}));
        const auto xml = readConfig(firstFile({p.base / L"settings.xml", env.app_data / L"Cemu" / L"settings.xml"}));
        fs::path mlc;
        if (const auto tag = xml.find("<mlc_path>"); tag != std::string::npos)
            if (const auto close = xml.find("</mlc_path>", tag); close != std::string::npos) mlc = pathValue(xml.substr(tag + 10, close - tag - 10), p.base);
        if (mlc.empty() && !p.base.empty()) mlc = p.base / L"mlc01";
        if (!mlc.empty()) p.saves = mlc / L"usr" / L"save";
    } else if (id == L"eden" || id == L"citron" || id == L"yuzu" || (anySwitch(id) && switchLayout(id, program, env) == L"yuzu")) {
        p.base = pick(yuzuFamilyFolder(id, program, env));
        const auto ini = readConfig(p.base / L"config" / L"qt-config.ini");
        auto nand = pathValue(configValue(ini, "nand_directory"), p.base);
        if (nand.empty() && !p.base.empty()) nand = p.base / L"nand";
        if (!nand.empty()) p.saves = nand / L"user" / L"save";
    } else if (id == L"ryujinx" || anySwitch(id)) {
        p.base = pick(isFolder(exe / L"portable" / L"bis") ? exe / L"portable" :
                 firstFolder({env.app_data / L"Ryujinx", flatpak(L"org.ryujinx.Ryujinx", L"config", L"Ryujinx")}));
        if (!p.base.empty()) {
            p.saves = p.base / L"bis" / L"user" / L"save";
            p.extra = {p.base / L"bis" / L"user" / L"saveMeta", p.base / L"bis" / L"system" / L"save" / L"8000000000000000"};
        }
    } else if (id == L"azahar") {
        p.base = pick(isFolder(exe / L"user") ? exe / L"user" :
                 firstFolder({env.app_data / L"Azahar", env.app_data / L"Lime3DS", env.app_data / L"Citra",
                              env.local_app_data / L"azahar-emu", env.local_app_data / L"lime3ds-emu", env.local_app_data / L"citra-emu"}));
        const auto ini = readConfig(p.base / L"config" / L"qt-config.ini");
        auto sdmc = pathValue(configValue(ini, "sdmc_directory"), p.base);
        if (sdmc.empty() && !p.base.empty()) sdmc = p.base / L"sdmc";
        if (!sdmc.empty()) p.saves = sdmc / L"Nintendo 3DS";
        if (!p.base.empty()) p.states = p.base / L"states";
    } else if (id == L"melonds") {
        p.base = pick(exe);
        const auto config = readConfig(firstFile({exe / L"melonDS.toml", exe / L"melonDS.ini", env.app_data / L"melonDS" / L"melonDS.toml",
                                                  env.app_data / L"melonDS" / L"melonDS.ini"}));
        p.saves = pathValue(configValue(config, "SaveFilePath"), exe);
        p.states = pathValue(configValue(config, "SavestatePath"), exe);
        p.saves_by_rom = p.saves.empty();
        p.states_by_rom = p.states.empty();
    } else if (id == L"scummvm") {
        const auto ini_file = firstFile({exe / L"scummvm.ini", env.app_data / L"ScummVM" / L"scummvm.ini", env.app_data / L"scummvm" / L"scummvm.ini"});
        p.base = pick(ini_file.empty() ? firstFolder({env.app_data / L"ScummVM", env.local_app_data / L"scummvm"}) : ini_file.parent_path());
        p.saves = pathValue(configValue(readConfig(ini_file), "savepath", "scummvm"), p.base);
        if (p.saves.empty()) p.saves = env.windows ? env.app_data / L"ScummVM" / L"Saved games" : env.local_app_data / L"scummvm" / L"saves";
    } else if (id == L"xemu") {
        const auto toml_file = firstFile({exe / L"xemu.toml", env.app_data / L"xemu" / L"xemu" / L"xemu.toml", env.local_app_data / L"xemu" / L"xemu" / L"xemu.toml"});
        p.base = pick(toml_file.empty() ? exe : toml_file.parent_path());
        const auto toml = readConfig(toml_file);
        for (const char* key : {"eeprom_path", "hdd_path"}) {
            const auto file = pathValue(configValue(toml, key), p.base);
            std::error_code ec;
            if (!file.empty() && isFile(file) && fs::file_size(file, ec) < 2ULL * 1024 * 1024 * 1024) p.extra.push_back(file);
        }
    } else if (id == L"xenia") {
        p.base = pick(isFile(exe / L"portable.txt") ? exe : firstFolder({env.documents / L"Xenia"}));
        if (!p.base.empty()) p.saves = p.base / L"content";
    }
    return p;
}

bool knownEmulator(std::wstring_view id) {
    static constexpr std::wstring_view known[] = {L"retroarch", L"dolphin", L"primehack", L"pcsx2", L"duckstation", L"rpcs3", L"shadps4", L"vita3k",
                                                  L"ppsspp", L"cemu", L"eden", L"citron", L"yuzu", L"ryujinx", L"switch", L"switch2", L"azahar", L"melonds", L"scummvm", L"xemu", L"xenia"};
    return std::find(std::begin(known), std::end(known), id) != std::end(known);
}

// Files in a folder (and `depth` levels under it) whose name passes `wanted`.
void collect(const fs::path& folder, int depth, const std::function<bool(const std::wstring&)>& wanted, std::vector<fs::path>& out) {
    std::error_code ec;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code item_ec;
        if (it->is_regular_file(item_ec)) { if (wanted(it->path().filename().wstring())) out.push_back(it->path()); }
        else if (depth > 0 && it->is_directory(item_ec)) collect(it->path(), depth - 1, wanted, out);
    }
}

// The save folders of a serial ("BLUS30443", "BLUS30443-SAVE00") in a folder.
void serialFolders(const fs::path& folder, const std::wstring& serial, std::vector<fs::path>& out) {
    if (serial.empty()) return;
    for (const auto& child : children(folder, true)) if (game_serials::serialHead(child.filename().wstring()) == serial) out.push_back(child);
}

bool saveExtension(const std::wstring& name) {
    const auto lowered = lower(name);
    for (const auto* extension : {L".srm", L".sav", L".rtc", L".eep", L".mpk", L".sra", L".fla", L".dsv"}) if (lowered.ends_with(extension)) return true;
    return lowered.find(L".state") != std::wstring::npos || (lowered.size() > 4 && lowered.compare(lowered.size() - 4, 3, L".ml") == 0 && std::iswdigit(lowered.back()));
}

// Ryujinx's save index (bis\system\save\8000000000000000\0\imkvdb.arc): "IMKV", its entries "IMEN" with a
// 0x40-byte key (SaveDataAttribute: program ID first) and value (SaveDataIndexerValue: save data ID first).
std::vector<uint64_t> ryujinxSaves(const fs::path& base, uint64_t program) {
    std::vector<uint64_t> ids;
    for (const auto* commit : {L"0", L"1"}) {
        const auto bytes = file_io::readBytes(base / L"bis" / L"system" / L"save" / L"8000000000000000" / commit / L"imkvdb.arc", 16 * 1024 * 1024);
        if (bytes.size() < 12 || std::memcmp(bytes.data(), "IMKV", 4) != 0) continue;
        const auto le32 = [&](size_t at) { return static_cast<uint32_t>(bytes[at] | (bytes[at + 1] << 8) | (bytes[at + 2] << 16) | (static_cast<uint32_t>(bytes[at + 3]) << 24)); };
        const auto le64 = [&](size_t at) { return le32(at) | (static_cast<uint64_t>(le32(at + 4)) << 32); };
        const uint32_t count = le32(8);
        size_t at = 12;
        for (uint32_t i = 0; i < count && at + 12 <= bytes.size(); ++i) {
            if (std::memcmp(bytes.data() + at, "IMEN", 4) != 0) break;
            const uint32_t key_size = le32(at + 4), value_size = le32(at + 8);
            const size_t key = at + 12, value = key + key_size;
            if (key_size < 8 || value_size < 8 || value + value_size > bytes.size()) break;
            if (le64(key) == program) ids.push_back(le64(value));
            at = value + value_size;
        }
        if (!ids.empty()) break;
    }
    return ids;
}

// A yuzu-family emulator's own list of games, cache\game_list\<title ID>.appname.txt with the game's name inside: the ID of
// a file named without one ("Mario Kart World.xci"). Of several games with the name only one that has saves counts.
std::wstring yuzuFamilyTitle(const fs::path& base, const Environment& env, std::initializer_list<std::wstring> titles,
                             const std::function<bool(const std::wstring&)>& saved) {
    if (base.empty()) return {};
    std::vector<std::wstring> ids;
    for (const auto& cache : {base / L"cache", env.windows || env.home.empty() ? fs::path{} : env.home / L".cache" / base.filename()}) {
        if (cache.empty()) continue;
        for (const auto& file : children(cache / L"game_list", false)) {
            const auto name = file.filename().wstring();
            if (name.size() != 28 || !lower(name).ends_with(L".appname.txt")) continue;
            auto id = name.substr(0, 16);
            for (auto& ch : id) ch = static_cast<wchar_t>(std::towupper(ch));
            if (id.find_first_not_of(L"0123456789ABCDEF") != std::wstring::npos || std::find(ids.begin(), ids.end(), id) != ids.end()) continue;
            const auto known = fold(text_encoding::wideLenient(file_io::readTextWithoutBom(file, 4096)));
            if (!known.empty() && std::any_of(titles.begin(), titles.end(), [&](const auto& title) { return fold(title) == known; })) ids.push_back(id);
        }
    }
    if (ids.size() > 1) std::erase_if(ids, [&](const auto& id) { return !saved(id); });
    return ids.size() == 1 ? ids.front() : std::wstring{};
}

// An unpacked game's folder: "Mario Kart World\base\exefs\main".
std::wstring unpackedName(const fs::path& rom) {
    if (lower(rom.filename().wstring()) != L"main" || lower(rom.parent_path().filename().wstring()) != L"exefs") return {};
    return rom.parent_path().parent_path().parent_path().filename().wstring();
}

std::wstring hexLower(uint64_t value) {
    wchar_t text[17]{};
    for (int i = 15; i >= 0; --i, value >>= 4) text[i] = L"0123456789abcdef"[value & 15];
    return text;
}

void addUnique(std::vector<fs::path>& list, const fs::path& path) {
    if (path.empty()) return;
    std::error_code ec;
    auto key = fs::weakly_canonical(path, ec);
    if (ec) key = path.lexically_normal();
    for (const auto& known : list) {
        std::error_code known_ec;
        auto other = fs::weakly_canonical(known, known_ec);
        if (known_ec) other = known.lexically_normal();
        if (lower(other.wstring()) == lower(key.wstring())) return;
    }
    list.push_back(path);
}
} // namespace

namespace { std::map<std::wstring, std::filesystem::path> readFolders(); }

Environment systemEnvironment() {
    Environment env;
    const auto variable = [](const wchar_t* name) { return std::filesystem::path(system_info::environment(name, 4095).value_or(std::wstring{})); };
#ifdef _WIN32
    env.windows = true;
    env.app_data = variable(L"APPDATA");
    env.local_app_data = variable(L"LOCALAPPDATA");
    env.home = variable(L"USERPROFILE");
    env.documents = env.home.empty() ? fs::path{} : env.home / L"Documents";
#else
    env.windows = false;
    env.home = variable(L"HOME");
#ifdef __APPLE__ // A Mac's programs keep their settings and their data in one place.
    if (!env.home.empty()) env.app_data = env.local_app_data = env.home / L"Library" / L"Application Support";
#else
    env.app_data = variable(L"XDG_CONFIG_HOME");
    if (env.app_data.empty() && !env.home.empty()) env.app_data = env.home / L".config";
    env.local_app_data = variable(L"XDG_DATA_HOME");
    if (env.local_app_data.empty() && !env.home.empty()) env.local_app_data = env.home / L".local" / L"share";
#endif
    env.documents = env.home;
#endif
    env.folders = readFolders();
    return env;
}

namespace {
fs::path foldersFile() { return userConfigDirectory() / L"emulator-save-folders.tsv"; }
std::map<std::wstring, fs::path> readFolders() {
    std::map<std::wstring, fs::path> folders;
    const auto text = file_io::readText(foldersFile(), 64 * 1024);
    size_t at = 0;
    while (at < text.size()) {
        auto end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const auto line = std::string_view(text).substr(at, end - at);
        at = end + 1;
        const auto tab = line.find('\t');
        if (tab == std::string_view::npos || tab == 0) continue;
        auto folder = text_encoding::wideLenient(line.substr(tab + 1));
        while (!folder.empty() && (folder.back() == L'\r' || folder.back() == L' ')) folder.pop_back();
        if (!folder.empty()) folders[text_encoding::wideLenient(line.substr(0, tab))] = fs::path(folder);
    }
    return folders;
}
} // namespace

bool knows(std::wstring_view emulator) { return knownEmulator(emulator); }

fs::path chosenFolder(std::wstring_view emulator) {
    const auto folders = readFolders();
    const auto found = folders.find(std::wstring(emulator));
    return found == folders.end() ? fs::path{} : found->second;
}

bool chooseFolder(std::wstring_view emulator, const fs::path& folder) {
    if (emulator.empty() || emulator.find_first_of(L"\t\r\n") != std::wstring_view::npos) return false;
    auto folders = readFolders();
    if (folder.empty()) folders.erase(std::wstring(emulator));
    else folders[std::wstring(emulator)] = folder;
    std::string text;
    for (const auto& [id, path] : folders) text += text_encoding::utf8Lenient(id) + '\t' + text_encoding::utf8Lenient(path.wstring()) + '\n';
    return atomic_file::write(foldersFile(), text);
}

std::filesystem::path dataFolder(std::wstring_view emulator, const fs::path& program, const Environment& environment) {
    return knownEmulator(emulator) ? places(emulator, program, environment).base : fs::path{};
}

std::vector<fs::path> emulatorFolders(std::wstring_view emulator, const fs::path& program, const Environment& environment) {
    std::vector<fs::path> folders;
    if (!knownEmulator(emulator)) return folders;
    const auto p = places(emulator, program, environment);
    std::error_code ec;
    for (const auto& path : {p.saves, p.states})
        if (!path.empty() && fs::exists(path, ec)) addUnique(folders, path);
    for (const auto& path : p.extra) if (fs::exists(path, ec)) addUnique(folders, path);
    return folders;
}

GameSaves locate(const GameQuery& query, const Environment& environment) {
    GameSaves found;
    const std::wstring id(switchLayout(query.emulator, query.program, environment));
    if (id == L"nxnative") { // A Switch game built for this Mac: its own folder, named by the caller.
        if (std::error_code ec; isFolder(query.rom) && !fs::is_empty(query.rom, ec)) found.items.push_back(query.rom);
        found.id = query.rom.parent_path().filename().wstring();
        return found;
    }
    if (!knownEmulator(id)) { found.known = false; return found; }
    const auto p = places(query.emulator, query.program, environment);
    const auto stem = query.rom.stem().wstring();
    auto& items = found.items;
    if (id == L"retroarch" || id == L"melonds") {
        const auto prefix = lower(stem) + L".";
        const auto matches = [&](const std::wstring& name) { return lower(name).starts_with(prefix) && saveExtension(name); };
        const auto savesDir = p.saves_by_rom ? query.rom.parent_path() : p.saves;
        const auto statesDir = p.states_by_rom ? query.rom.parent_path() : p.states;
        collect(savesDir, p.saves_by_rom ? 0 : 2, matches, items);
        if (statesDir != savesDir) collect(statesDir, p.states_by_rom ? 0 : 2, matches, items);
        found.id = stem;
    } else if (id == L"dolphin" || id == L"primehack") {
        const auto disc = game_serials::dolphinId(query.rom);
        if (disc.empty() || p.base.empty()) return found;
        found.id = text_encoding::wideLenient(disc);
        const auto game = found.id.substr(0, 4);
        wchar_t hex[9]{};
        for (int i = 0; i < 4; ++i) { hex[i * 2] = L"0123456789abcdef"[(game[i] >> 4) & 15]; hex[i * 2 + 1] = L"0123456789abcdef"[game[i] & 15]; }
        if (const auto wii = p.base / L"Wii" / L"title" / L"00010000" / hex; isFolder(wii)) items.push_back(wii);
        bool raw_cards = false;
        for (const auto& region : children(p.saves, true))
            for (const auto* card : {L"Card A", L"Card B"})
                collect(region / card, 0, [&](const std::wstring& name) { return name.size() > 8 && name[2] == L'-' && name.substr(3, 4) == game; }, items);
        for (const auto& region : children(p.saves, true)) for (const auto& file : children(region, false)) if (lower(file.extension().wstring()) == L".raw") raw_cards = true;
        collect(p.states, 0, [&](const std::wstring& name) { return name.starts_with(found.id); }, items);
        found.shared = raw_cards && items.empty();
    } else if (id == L"pcsx2" || id == L"duckstation") {
        const auto serial = game_serials::sonySerial(query.rom);
        found.id = serial;
        if (!serial.empty()) collect(p.states, 0, [&](const std::wstring& name) { return game_serials::serialHead(name) == serial; }, items);
        if (id == L"pcsx2") found.shared = true; // Its memory cards hold every game's saves.
        else {
            const auto title = fold(query.title), rom_title = fold(stem);
            bool shared_card = false;
            collect(p.saves, 0, [&](const std::wstring& name) {
                if (lower(fs::path(name).extension().wstring()) != L".mcd") return false;
                auto card = fs::path(name).stem().wstring();
                if (card.size() > 2 && card[card.size() - 2] == L'_' && std::iswdigit(card.back())) card.resize(card.size() - 2);
                if (startsWithNoCase(card, L"shared_card")) { shared_card = true; return false; }
                const auto folded = fold(card);
                return (!serial.empty() && game_serials::serialHead(card) == serial) || (!folded.empty() && (folded == title || folded == rom_title));
            }, items);
            found.shared = shared_card && items.empty();
        }
    } else if (id == L"rpcs3" || id == L"ppsspp" || id == L"vita3k" || id == L"shadps4") {
        const auto serial = game_serials::sonySerial(query.rom);
        found.id = serial;
        if (serial.empty()) return found;
        if (id == L"rpcs3") for (const auto& root : p.extra) serialFolders(root, serial, items);
        else if (id == L"ppsspp") {
            serialFolders(p.saves, serial, items);
            collect(p.states, 0, [&](const std::wstring& name) { return game_serials::serialHead(name) == serial; }, items);
        } else if (id == L"vita3k") {
            if (const auto folder = p.saves / serial; isFolder(folder)) items.push_back(folder);
        } else {
            for (const auto& root : p.extra) {
                if (const auto folder = root / serial; isFolder(folder)) items.push_back(folder);
                for (const auto& user : children(root, true)) if (const auto folder = user / serial; isFolder(folder)) items.push_back(folder);
            }
        }
    } else if (id == L"cemu") {
        const auto title = lower(game_serials::wiiuTitleId(query.rom));
        found.id = title;
        if (title.size() == 16) if (const auto folder = p.saves / title.substr(0, 8) / title.substr(8); isFolder(folder)) items.push_back(folder);
    } else if (id == L"eden" || id == L"citron" || id == L"yuzu" || id == L"ryujinx") {
        const auto saved = [&](const std::wstring& title) { // The yuzu family's save folders of a title.
            std::vector<fs::path> folders;
            for (const auto& user : children(p.saves / L"0000000000000000", true))
                for (const auto& game : children(user, true))
                    if (lower(game.filename().wstring()) == lower(title)) folders.push_back(game);
            // The family's newer layout, which a fork uses once it exists (savedata_factory.cpp): account\<user>\<title>\0
            // and, for a console-wide save, device\<title>\0.
            for (const auto& user : children(p.saves / L"account", true))
                if (const auto game = user / title; isFolder(game)) folders.push_back(game);
            if (const auto game = p.saves / L"device" / title; isFolder(game)) folders.push_back(game);
            return folders;
        };
        auto title = game_serials::switchTitleId(query.rom);
        if (title.empty() && id != L"ryujinx") title = yuzuFamilyTitle(p.base, environment, {query.title, stem, unpackedName(query.rom)}, [&](const auto& one) { return !saved(one).empty(); });
        found.id = title;
        if (title.empty()) return found;
        if (id == L"ryujinx") {
            uint64_t program = 0;
            try { program = std::stoull(title, nullptr, 16); } catch (...) { return found; }
            for (const auto save : ryujinxSaves(p.base, program)) {
                const auto name = hexLower(save);
                for (const auto& folder : {p.base / L"bis" / L"user" / L"save" / name, p.base / L"bis" / L"user" / L"saveMeta" / name})
                    if (isFolder(folder)) items.push_back(folder);
            }
        } else items = saved(title);
    } else if (id == L"azahar") {
        const auto title = lower(game_serials::n3dsTitleId(query.rom));
        found.id = title;
        if (title.size() != 16) return found;
        for (const auto& id0 : children(p.saves, true))
            for (const auto& id1 : children(id0, true))
                if (const auto data = id1 / L"title" / title.substr(0, 8) / title.substr(8) / L"data"; isFolder(data)) items.push_back(data);
        collect(p.states, 0, [&](const std::wstring& name) { return lower(name).starts_with(title); }, items);
    } else if (id == L"scummvm") {
        auto target = file_io::readTextWithoutBom(query.rom, 4096);
        if (const auto end = target.find_first_of("\r\n"); end != std::string::npos) target.resize(end);
        while (!target.empty() && (target.back() == ' ' || target.back() == '\t')) target.pop_back();
        found.id = target.empty() ? stem : text_encoding::wideLenient(target);
        const auto prefix = lower(found.id) + L".";
        collect(p.saves, 0, [&](const std::wstring& name) { return lower(name).starts_with(prefix); }, items);
    } else {
        found.shared = true; // xemu's disk, Xenia's profiles: only the emulator's whole backup.
    }
    std::sort(items.begin(), items.end());
    items.erase(std::unique(items.begin(), items.end()), items.end());
    return found;
}
} // namespace emulator_saves
