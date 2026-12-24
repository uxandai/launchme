#include "../src/library/recommended_mods.hpp"
#include "../src/library/emulator_mods.hpp"
// Opcje uruchamiania → Mody (src/library/game_mods*.hpp): the sources' formats, the record, the INI edits,
// and whole installs and removals in a temporary game folder with every outside effect faked (pages and
// releases served from memory, downloads copied from local fixtures, ANR FG's PowerShell installer played
// by a stand-in): ReShade with its shaders, RenoDX on top, OptiScaler taking dxgi.dll (ReShade moving to
// ReShade64.dll and back), an original DLL backed up and restored, DLSS replaced, anti-cheat asked about,
// ANR FG's checksum and its scripts.
#include "../src/library/game_mods.hpp"
#include "../src/library/game_mods_install.hpp"
#include "../src/library/game_mods_sources.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/hashing.hpp"
#include "../src/platform/text_encoding.hpp"
#include "../src/platform/zip_archive.hpp"

#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace game_mods;

namespace {
void write(const fs::path& file, std::string_view bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}
std::string read(const fs::path& file) { return file_io::readText(file, 64 * 1024 * 1024); }
bool zip(const fs::path& file, const std::vector<std::pair<std::string, std::string>>& entries) {
    fs::create_directories(file.parent_path());
    zip_archive::Writer writer;
    if (!writer.open(file)) return false;
    for (const auto& [name, bytes] : entries) if (!writer.add(name, bytes)) return false;
    return writer.finish();
}
HttpResponse ok(std::string_view text) { HttpResponse response; response.status = 200; response.body.assign(text.begin(), text.end()); return response; }
}

// The patches PCSX2, DuckStation, RPCS3, Xenia Canary and PPSSPP keep, each in its own files.
int emulatorPatches(const fs::path& root) {
    using emulator_mods::read;
    using emulator_mods::toggle;
    const auto text = [](const fs::path& file) { return file_io::readText(file, 1024 * 1024); };
    emulator_saves::Environment env;
    {   // PCSX2: which edition a plain image is, from its program; the list from the archive beside the program.
        const auto base = root / "pcsx2";
        const std::string elf = std::string("\x01\x02\x03\x04\x10\x20\x30\x40", 8); // XOR: 44332211.
        std::string image(24 * 2048, '\0');
        const auto put32 = [&](size_t at, uint32_t value) { for (int i = 0; i < 4; ++i) image[at + static_cast<size_t>(i)] = static_cast<char>(value >> (8 * i)); };
        image[16 * 2048] = 1; image.replace(16 * 2048 + 1, 5, "CD001");
        put32(16 * 2048 + 156 + 2, 20); put32(16 * 2048 + 156 + 10, 2048);
        const auto record = [&](size_t at, std::string_view name, uint32_t sector, size_t size) {
            image[at] = static_cast<char>(33 + name.size() + 1); put32(at + 2, sector); put32(at + 10, static_cast<uint32_t>(size));
            image[at + 32] = static_cast<char>(name.size()); image.replace(at + 33, name.size(), name);
            return at + 33 + name.size() + 1;
        };
        const std::string cnf = "BOOT2 = cdrom0:\\SLUS_203.12;1\r\nVER = 1.00\r\n";
        record(record(20 * 2048, "SYSTEM.CNF;1", 21, cnf.size()), "SLUS_203.12;1", 22, elf.size());
        image.replace(21 * 2048, cnf.size(), cnf); image.replace(22 * 2048, elf.size(), elf);
        write(root / "game.iso", image);
        const std::string list = "gametitle=Game\n\n[Widescreen 16:9]\ngsaspectratio=16:9\nauthor=A\npatch=1,EE,0,word,0\n\n[60 FPS]\nauthor=B\npatch=1,EE,0,word,0\n";
        if (!zip(base / "resources" / "patches.zip", {{"SLUS-20312_44332211.pnach", list}, {"SLUS-20312_00000001.pnach", "[Other edition]\npatch=1,EE,0,word,0\n"}})) return 200;
        env.folders[L"pcsx2"] = base;
        const emulator_saves::GameQuery query{L"pcsx2", base / "pcsx2-qt.exe", root / "game.iso"};
        const auto first = read(query, env);
        if (first.serial != L"SLUS20312" || first.options.size() != 2 || first.options[0].name != L"Widescreen 16:9" || first.options[1].group != "B" ||
            first.options[0].enabled || !toggle(first, 1)) return 201;
        const auto ini = base / "gamesettings" / "SLUS-20312_44332211.ini";
        if (text(ini).find("[Patches]\nEnable = 60 FPS\n") == std::string::npos || !read(query, env).options.at(1).enabled) return 202;
        write(ini, "[EmuCore]\nEnableCheats = false\n\n[Patches]\nEnable = 60 FPS\nEnable = Mine\n");
        if (!toggle(read(query, env), 0) || !toggle(read(query, env), 1) ||
            text(ini) != "[EmuCore]\nEnableCheats = false\n\n[Patches]\nEnable = Widescreen 16:9\nEnable = Mine\n") return 203;
        // Not a plain image: two editions known and nothing says which, then the one with settings.
        write(root / "Game [SLUS-20312].chd", "x");
        const emulator_saves::GameQuery packed{L"pcsx2", query.program, root / "Game [SLUS-20312].chd"};
        if (read(packed, env).options.size() != 2) return 204;
        fs::remove(ini);
        if (!read(packed, env).options.empty()) return 205;
    }
    {   // DuckStation: one list for the serial, kept under it.
        const auto base = root / "duck";
        write(base / "patches" / "SCES-12380.cht", "# Game\n[Widescreen 16:9]\nType = Gameshark\nAuthor = Silent\n80057090 0000\n");
        write(base / "patches" / "SCES-1238.cht", "[Not this game]\n80057090 0000\n");
        write(root / "Racing [SCES-12380].bin", "x");
        env.folders[L"duckstation"] = base;
        const emulator_saves::GameQuery query{L"duckstation", base / "duckstation.exe", root / "Racing [SCES-12380].bin"};
        const auto list = read(query, env);
        if (list.options.size() != 1 || list.options[0].group != "Silent" || !toggle(list, 0) || !read(query, env).options[0].enabled ||
            text(base / "gamesettings" / "SCES-12380.ini") != "[Patches]\nEnable = Widescreen 16:9\n") return 206;
    }
    {   // RPCS3: anchors, two programs of one game, another game's patch; the choice merged into what is there.
        const auto base = root / "rpcs3";
        write(base / "patches" / "patch.yml", "Version: 1.2\n\nAnchors:\n  x: &x\n    - [ be32, 0x0, 0x0 ]\n\nPPU-aa:\n  \"Unlock FPS\":\n    Games: &title\n      \"Demon's: Souls\":\n"
              "        BLUS30443: [ \"01.00\", 01.01 ]\n    Author: \"Who\" # him\n    Notes: >-\n      Games: none\n    Patch:\n      - [ be32, 0x0, 0x0 ]\n  \"32:9\":\n    Games: *title\n    Patch:\n      - [ load, *x ]\n"
              "PPU-bb:\n  \"Unlock FPS\":\n    Games: *title\n    Patch: \n    - [ be32, 0x0, 0x0 ]\n  \"Other\":\n    Games:\n      Another:\n        BLES00001: [ All ]\n    Patch:\n      - [ be32, 0, 0 ]\n");
        write(base / "patch_config.yml", "PPU-cc:\n  Keep:\n    Game:\n      BLES00001:\n        All:\n          Enabled: true\n");
        write(root / "Demon [BLUS30443].iso", "x");
        env.folders[L"rpcs3"] = base;
        const emulator_saves::GameQuery query{L"rpcs3", base / "rpcs3.exe", root / "Demon [BLUS30443].iso"};
        const auto list = read(query, env);
        if (list.options.size() != 2 || list.options[0].name != L"Unlock FPS" || list.options[0].group != "Who" || list.options[0].keys.size() != 4 ||
            list.options[1].name != L"32:9" || list.options[0].enabled || !toggle(list, 0)) return 207;
        const auto on = read(query, env);
        const auto saved = text(base / "patch_config.yml");
        if (!on.options[0].enabled || on.options[1].enabled || saved.find("PPU-cc:\n  Keep:\n    Game:\n      BLES00001:\n        All:\n          Enabled: true\n") != 0 ||
            saved.find("PPU-aa:\n  \"Unlock FPS\":\n    \"Demon's: Souls\":\n      \"BLUS30443\":\n        \"01.01\":\n          Enabled: true\n        \"01.00\":\n          Enabled: true\n") == std::string::npos) {
            std::cerr << saved; return 208;
        }
        if (!toggle(on, 0) || read(query, env).options[0].enabled || !toggle(read(query, env), 0) || !read(query, env).options[0].enabled ||
            text(base / "patch_config.yml") != saved) return 209;
    }
    {   // No list yet: brought from the emulator's project, only with its checksum, and never over the player's own.
        const auto base = root / "bare";
        fs::create_directories(base);
        env.folders[L"rpcs3"] = base;
        const emulator_saves::GameQuery query{L"rpcs3", base / "rpcs3.exe", root / "Demon [BLUS30443].iso"};
        const auto none = read(query, env);
        const std::string list = "PPU-aa:\n  P:\n    Games:\n      T:\n        BLUS30443: [ All ]\n";
        std::string sum = "00";
        emulator_mods::PatchSources sources;
        sources.download = [&](const std::wstring&, const fs::path& file) {
            write(file, "{\"return_code\":0,\"sha256\":\"" + sum + "\",\"patch\":\"PPU-aa:\\n  P:\\n    Games:\\n      T:\\n        BLUS30443: [ All ]\\n\"}");
            return true;
        };
        if (!none.list_missing || emulator_mods::fetchPatches(none, sources, root / "lists") || fs::exists(base / "patches" / "patch.yml")) return 214;
        sum = hashing::bytesHex(hashing::Algorithm::sha256, {reinterpret_cast<const uint8_t*>(list.data()), list.size()});
        if (!emulator_mods::fetchPatches(none, sources, root / "lists") || text(base / "patches" / "patch.yml") != list) return 215;
        const auto there = read(query, env);
        if (there.list_missing || there.options.size() != 1 || emulator_mods::fetchPatches(there, sources, root / "lists")) return 216;
    }
    {   // Xenia: the title from a program; the switch is in the patch file, found by name.
        const auto base = root / "xenia";
        std::string xex(128, '\0');
        xex.replace(0, 4, "XEX2"); xex[23] = 1; xex.replace(24, 8, std::string("\x00\x04\x00\x06\x00\x00\x00\x40", 8)); xex.replace(64 + 12, 4, "\x4D\x53\x07\xE6");
        write(root / "default.xex", xex);
        const auto file = base / "patches" / "4D5307E6 - Halo 3.patch.toml";
        const std::string toml = "title_id = \"4D5307E6\" # MS\n\n[[patch]]\n    name = \"Aspect Ratio\"\n    author = \"M\"\n    is_enabled = false\n\n    [[patch.be32]]\n        address = 0x1\n"
                                 "\n[[patch]]\n    name = \"60 FPS\"\n    is_enabled = true # on\n";
        write(file, toml);
        env.folders[L"xenia"] = base;
        const emulator_saves::GameQuery query{L"xenia", base / "xenia_canary.exe", root / "default.xex"};
        const auto list = read(query, env);
        if (list.serial != L"4D5307E6" || list.options.size() != 2 || list.options[0].enabled || !list.options[1].enabled || !toggle(list, 1) || toggle(list, 0)) return 210;
        auto off = toml; off.replace(off.find("true # on"), 4, "false");
        if (text(file) != off || !toggle(read(query, env), 1) || text(file) != toml) return 211;
    }
    {   // PPSSPP: the database's cheats of this game, headings left out; its own switch turned on with the first one.
        const auto base = root / "ppsspp";
        write(base / "PSP" / "Cheats" / "cheat.db", "_S ULUS-10041\n_G Game\n_C0 -- Speed --\n_L 0x00000000 0x00000000\n_C0 60 FPS\n_L 0x20000000 0x00000001\n_S ULES-00001\n_C0 Other\n_L 0x20000000 0x00000001\n");
        write(base / "PSP" / "SYSTEM" / "ppsspp.ini", "[General]\nEnableCheats = False\nFirstRun = False\n");
        write(root / "City [ULUS-10041].cso", "x");
        env.folders[L"ppsspp"] = base;
        const emulator_saves::GameQuery query{L"ppsspp", base / "PPSSPP.exe", root / "City [ULUS-10041].cso"};
        const auto list = read(query, env);
        if (list.options.size() != 1 || list.options[0].name != L"60 FPS" || !toggle(list, 0) || !read(query, env).options[0].enabled ||
            text(base / "PSP" / "Cheats" / "ULUS10041.ini") != "_S ULUS-10041\n_C1 60 FPS\n_L 0x20000000 0x00000001\n" ||
            text(base / "PSP" / "SYSTEM" / "ppsspp.ini") != "[General]\nEnableCheats = True\nFirstRun = False\n") return 212;
        if (!toggle(read(query, env), 0) || read(query, env).options[0].enabled) return 213;
    }
    return 0;
}

int main() {
    // The catalogue and its methods.
    if (std::string(slug(Mod::optiscaler)) != "optiscaler" || fromSlug("dlss5") != Mod::dlss5 || fromSlug("x")) return 1;
    if (methodOr(Mod::optiscaler, "winmm.dll") != "winmm.dll" || methodOr(Mod::optiscaler, "opengl32.dll") != "dxgi.dll" ||
        methodOr(Mod::reshade, "") != "dxgi.dll" || methodOr(Mod::anr, "addon") != "addon") return 2;
    if (!forEmulators(Mod::reshade) || forEmulators(Mod::optiscaler)) return 3;
    for (const auto mod : all_mods) if (!offered(mod, System::windows) || offered(mod, System::mac)) return 140;
    if (!offered(Mod::reshade, System::wine) || !offered(Mod::optiscaler, System::wine) || offered(Mod::dlss5, System::wine) || offered(Mod::anr, System::wine)) return 141;
    // Versions.
    if (compareVersions("310.10", "310.9.16") != 1 || compareVersions("v0.9.5", "0.9.5") != 0 || compareVersions("6.7.3", "6.8.0") != -1 ||
        compareVersions("", "1") != -1 || compareVersions("FG-V.B20", "FG-V.B19") != 1) return 4;
    if (shortVersion(L"310.9.16.0") != L"310.9.16" || shortVersion(L"6.8.0.2104") != L"6.8.0" || shortVersion(L"0.9.5") != L"0.9.5" ||
        shortVersion(L"beta 2") != L"beta 2") return 5;
    // INI: a value replaced in its section, added at a section's end, a new section; line endings kept.
    {
        const std::string ini = "[Menu]\r\nScale=1\r\n\r\n[Plugins]\r\n; Loads ReShade64.dll\r\nLoadReshade=auto\r\nPath=auto\r\n\r\n[Log]\r\nLevel=2\r\n";
        const auto set = setIniValue(ini, "Plugins", "LoadReshade", "true");
        if (set.find("LoadReshade=true\r\nPath=auto") == std::string::npos || set.find("LoadReshade=auto") != std::string::npos) return 6;
        if (iniValue(set, "plugins", "loadreshade") != "true" || iniValue(set, "Menu", "LoadReshade")) return 7;
        const auto added = setIniValue(ini, "Log", "File", "x.log");
        if (added.find("Level=2\r\nFile=x.log") == std::string::npos) return 8;
        const auto inserted = setIniValue(ini, "Menu", "Key", "45");
        if (inserted.find("Scale=1\r\nKey=45\r\n\r\n[Plugins]") == std::string::npos) return 9;
        const auto fresh = setIniValue("[A]\nx=1\n", "Plugins", "LoadReshade", "true");
        if (fresh != "[A]\nx=1\n\n[Plugins]\nLoadReshade=true\n") return 10;
    }
    // reshade.me: the newest add-on build.
    {
        const auto setup = sources::reshadeSetup(R"(<a href="/downloads/ReShade_Setup_6.7.3_Addon.exe">x</a> <a href="downloads/ReShade_Setup_6.8.0.exe">)"
                                                 R"(<a href="downloads/ReShade_Setup_6.8.0_Addon.exe">)");
        if (setup.version != "6.8.0" || setup.url != L"https://reshade.me/downloads/ReShade_Setup_6.8.0_Addon.exe" || setup.file != "ReShade_Setup_6.8.0_Addon.exe") return 11;
        if (sources::reshadeSetup("<html>nothing</html>")) return 12;
    }
    // GitHub releases: an asset by its end, GitHub's own URLs only; the newest tag of a prefix, no release candidates.
    {
        const auto release = sources::release(R"({"tag_name":"v0.9.5","assets":[{"name":"Optiscaler_0.9.5.7z","size":70,"browser_download_url":"https://github.com/o/O/releases/download/v0.9.5/Optiscaler_0.9.5.7z"},)"
                                              R"({"name":"evil.7z","browser_download_url":"https://evil.example/x.7z"}]})");
        if (!release || release->tag != "v0.9.5" || release->assets.size() != 1 || !release->find(".7Z") || release->find(".zip")) return 13;
        const auto newest = sources::newestTagged(R"([{"tag_name":"renodx-dlss5-11.0.0-rc2","assets":[{"name":"a.zip","browser_download_url":"https://github.com/a"}]},)"
                                                  R"({"tag_name":"dlssnr-310.9.16","assets":[{"name":"b.zip","browser_download_url":"https://github.com/b"}]},)"
                                                  R"({"tag_name":"renodx-dlss5-10.8.0","assets":[{"name":"renodx-dlss5_10.8.0.zip","browser_download_url":"https://github.com/c"}]},)"
                                                  R"({"tag_name":"renodx-dlss5-8.5.0","assets":[{"name":"d.zip","browser_download_url":"https://github.com/d"}]}])", "renodx-dlss5-");
        if (!newest || newest->tag != "renodx-dlss5-10.8.0") return 14;
    }
    // RHI's DLSS manifest: the newest, NVIDIA's own build among equals.
    {
        const std::string manifest = R"({"dlss":[{"version":"310.9.1","url":"https://github.com/r/x/releases/download/a/nvngx_dlss_310.9.1.zip"},)"
                                     R"({"version":"310.9.16","url":"https://github.com/r/x/releases/download/b/nvngx_dlss_310.9.16.zip"}],)"
                                     R"("dlssnr":[{"version":"310.9.16","url":"https://github.com/r/x/releases/download/c/nr.zip"},)"
                                     R"({"version":"310.9.16-nvidia","url":"https://github.com/r/x/releases/download/d/nr-nvidia.zip"},)"
                                     R"({"version":"310.8.SF","url":"https://github.com/r/x/releases/download/e/old.zip"}]})";
        const auto sr = sources::dlss(manifest, "dlss");
        if (sr.version != "310.9.16" || sr.file != "nvngx_dlss_310.9.16.zip") return 15;
        if (sources::dlss(manifest, "dlssnr", "nvidia").file != "nr-nvidia.zip" || sources::dlss(manifest, "dlssnr").file != "nr.zip") return 16;
        if (sources::dlss(manifest, "dlssg")) return 17;
    }
    // RenoDX's index: by Steam app ID, by title or alias, the program's bitness, the engines' generic add-ons.
    const std::string renodx_index = R"({"games":[)"
        R"({"id":"1000xresist","title":"1000xResist","aliases":[],"steam_appid":1675830,"mods":[{"id":"1000xresist","category":"game","status":"stable","deploy":{"steam_appid":1675830},)"
        R"("artifacts":[{"name":"renodx-1000xresist.addon64","arch":"x64","url":"./renodx-1000xresist.addon64"}]}]},)"
        R"({"id":"ac","title":"Assassin’s Creed® Unity","aliases":["ACU"],"mods":[{"id":"acunity","category":"game","deploy":{},)"
        R"("artifacts":[{"name":"renodx-acunity.addon64","arch":"x64"}]}]},)"
        R"({"id":"alien","title":"Alien: Isolation","aliases":[],"steam_appid":214490,"mods":[{"id":"alienisolation","category":"game","deploy":{"steam_appid":214490},)"
        R"("artifacts":[{"name":"renodx-alienisolation.addon32","arch":"x86"}]}]},)"
        R"({"id":"ue","title":"Unreal Engine","aliases":[],"mods":[{"id":"unrealengine","category":"engine","deploy":{"steam_appid":502500},)"
        R"("artifacts":[{"name":"renodx-unrealengine.addon64","arch":"x64"},{"name":"../evil.addon64","arch":"x64"}]}]},)"
        R"({"id":"ds2","title":"DS2","aliases":[],"mods":[{"id":"ds2le","category":"related","artifacts":[]}]}]})";
    {
        const auto index = sources::renodxIndex(renodx_index);
        if (index.size() != 4) return 18;
        if (sources::renodxMatch(index, 1675830, L"", false)->file != "renodx-1000xresist.addon64") return 19;
        if (sources::renodxMatch(index, 0, L"Assassin's Creed Unity", false)->id != "acunity" || sources::renodxMatch(index, 0, L"acu", false)->id != "acunity") return 20;
        const auto alien = sources::renodxMatch(index, 214490, L"Alien", false);
        if (!alien || !alien->x86) return 21; // The only build: the installer says it does not fit.
        if (sources::renodxMatch(index, 502500, L"Some Game", false)) return 22; // An engine's sample game is not a match.
        if (sources::renodxGeneric(index, "unrealengine", false)->file != "renodx-unrealengine.addon64" || sources::renodxGeneric(index, "unityengine", false)) return 23;
        if (sources::titleKey(L"Hollow Knight: Silksong™") != L"hollowknightsilksong") return 24;
    }
    if (sources::checksum("750885d982b0e58e815004da698999f3b85f20c84a28c33cc15ae54e555f70ae  anr-fg-V.B20-addon.zip\n"
                          "999E8B08AC177749880D75018BBE02F6D184730BBD3BB13B68633860BF491598 *anr-fg-V.B20-full.zip\n", "anr-fg-V.B20-full.zip") !=
        "999e8b08ac177749880d75018bbe02f6d184730bbd3bb13b68633860bf491598" || !sources::checksum("x  y\n", "y").empty()) return 25;
    if (quotePowerShell(L"D:\\Gry\\O'Brien") != L"'D:\\Gry\\O''Brien'") return 26;
    // The record: one file per folder however it is spelled; written and read back the same.
    {
        Record record;
        record.folder = L"C:\\Gry\\Żółw";
        record.mods["reshade"] = {"6.8.0", "dxgi.dll", {}, {{L"C:\\Gry\\Żółw\\dxgi.dll", L"C:\\Gry\\Żółw\\dxgi.dll.launchme-backup"}}, {L"C:\\Gry\\Żółw\\reshade-shaders"}, {}};
        record.mods["anr"] = {"V.B20", "full", L"C:\\cache\\anr", {}, {}, "dxgi.dll"};
        const auto back = parseRecord(serialize(record));
        if (!back || back->folder != record.folder || back->mods != record.mods) return 27;
        if (recordFile(L"C:\\d", L"C:\\Gry\\ŻÓŁW\\") != recordFile(L"C:\\d", L"c:\\gry\\żółw\\")) return 28;
    }

    // Installs in a temporary game folder.
    const auto root = fs::temp_directory_path() / (L"launchme mods " + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
    fs::remove_all(root);
    const auto server = root / L"server", data = root / L"data", game = root / L"Gra Testowa";
    write(game / L"Game.exe", "MZ fake game");
    write(game / L"Engine" / L"Plugins" / L"nvngx_dlss.dll", "old dlss");
    write(game / L"nvngx_dlssg.dll", "old frame generation");
    write(game / L"winmm.dll", "the game's own winmm");
    // The servers: pages in memory, files on disk.
    std::map<std::wstring, std::string> pages;
    std::map<std::wstring, fs::path> files;
    // ReShade's setup as reshade.me serves it: a program with the archive appended, its offsets counted from
    // the archive's own start (miniz alone calls that damaged).
    if (!zip(server / L"setup.zip", {{"ReShade64.dll", "reshade 64"}, {"ReShade32.dll", "reshade 32"}, {"ReShade64.json", "{}"}})) return 29;
    write(server / L"ReShade_Setup_6.8.0_Addon.exe", "MZ" + std::string(150000, '\x90') + "PK\x03\x04 a stray signature" + read(server / L"setup.zip"));
    if (!zip(server / L"slim.zip", {{"reshade-shaders-slim/Shaders/ReShade.fxh", "fxh"}, {"reshade-shaders-slim/Textures/a.png", "png"},
                                    {"reshade-shaders-slim/README.md", "x"}})) return 30;
    if (!zip(server / L"sweetfx.zip", {{"SweetFX-master/Shaders/SweetFX/Vibrance.fx", "vib"}, {"SweetFX-master/Shaders/SweetFX/Template.fx", "skip"},
                                       {"SweetFX-master/Textures/lut.png", "lut"}})) return 301;
    if (!zip(server / L"prod80.zip", {{"prod80-master/Shaders/PD80_04_Color_Temperature.fx", "pd80"},
                                      {"prod80-master/Shaders/PD80_04_Magical_Rectangle.fx", "skip"},
                                      {"prod80-master/Textures/pd80_bluenoise.png", "pd80tex"},
                                      {"prod80-master/Textures/pd80_lut.png", "skip"}})) return 302;
    write(server / L"renodx-1000xresist.addon64", "renodx addon");
    write(server / L"opti" / L"OptiScaler.dll", "optiscaler");
    write(server / L"opti" / L"OptiScaler.ini", "[Plugins]\r\nLoadReshade=auto\r\n");
    write(server / L"opti" / L"libxess.dll", "xess");
    write(server / L"opti" / L"D3D12_Optiscaler" / L"D3D12Core.dll", "core");
    write(server / L"opti" / L"setup_windows.bat", "@echo off");
    write(server / L"opti" / L"Licenses" / L"XeSS_LICENSE.txt", "license");
    write(server / L"Optiscaler_0.9.5.7z", "7z bytes");
    if (!zip(server / L"nvngx_dlss_310.9.16.zip", {{"nvngx_dlss.dll", "new dlss"}})) return 31;
    if (!zip(server / L"nvngx_dlssg_310.9.16.zip", {{"nvngx_dlssg.dll", "new frame generation"}})) return 32;
    if (!zip(server / L"anr-fg-V.B20-full.zip", {{"install.ps1", "# install"}, {"uninstall.ps1", "# uninstall"}, {"game/dxgi.dll", "anr opti"}})) return 33;
    const auto anr_sum = hashing::fileHex(hashing::Algorithm::sha256, server / L"anr-fg-V.B20-full.zip");
    pages[std::wstring(sources::reshade_page)] = R"(<a href="downloads/ReShade_Setup_6.8.0_Addon.exe">)";
    files[L"https://reshade.me/downloads/ReShade_Setup_6.8.0_Addon.exe"] = server / L"ReShade_Setup_6.8.0_Addon.exe";
    files[std::wstring(sources::reshade_shaders)] = server / L"slim.zip";
    files[std::wstring(sources::reshade_sweetfx)] = server / L"sweetfx.zip";
    files[std::wstring(sources::reshade_prod80)] = server / L"prod80.zip";
    pages[std::wstring(sources::renodx_index)] = renodx_index;
    files[std::wstring(sources::renodx_files) + L"renodx-1000xresist.addon64"] = server / L"renodx-1000xresist.addon64";
    pages[std::wstring(sources::optiscaler_latest)] =
        R"({"tag_name":"v0.9.5","assets":[{"name":"Optiscaler_0.9.5.7z","browser_download_url":"https://github.com/o/O/releases/download/v0.9.5/Optiscaler_0.9.5.7z"}]})";
    files[L"https://github.com/o/O/releases/download/v0.9.5/Optiscaler_0.9.5.7z"] = server / L"Optiscaler_0.9.5.7z";
    pages[std::wstring(sources::dlss_manifest)] = R"({"dlss":[{"version":"310.9.16","url":"https://github.com/r/x/releases/download/a/nvngx_dlss_310.9.16.zip"}],)"
                                                  R"("dlssg":[{"version":"310.9.16","url":"https://github.com/r/x/releases/download/b/nvngx_dlssg_310.9.16.zip"}]})";
    files[L"https://github.com/r/x/releases/download/a/nvngx_dlss_310.9.16.zip"] = server / L"nvngx_dlss_310.9.16.zip";
    files[L"https://github.com/r/x/releases/download/b/nvngx_dlssg_310.9.16.zip"] = server / L"nvngx_dlssg_310.9.16.zip";
    pages[std::wstring(sources::anr_latest)] =
        R"({"tag_name":"FG-V.B20","assets":[{"name":"anr-fg-V.B20-full.zip","browser_download_url":"https://github.com/a/ANR/full.zip"},)"
        R"({"name":"nr-record-1.2-SHA256SUMS.txt","browser_download_url":"https://github.com/a/ANR/nr-record-1.2-SHA256SUMS.txt"},)"
        R"({"name":"SHA256SUMS.txt","browser_download_url":"https://github.com/a/ANR/SHA256SUMS.txt"}]})";
    pages[L"https://github.com/a/ANR/nr-record-1.2-SHA256SUMS.txt"] = std::string(64, 'b') + "  nr-record-1.2-windows.zip\n";
    pages[L"https://github.com/a/ANR/SHA256SUMS.txt"] = anr_sum + "  anr-fg-V.B20-full.zip\n";
    files[L"https://github.com/a/ANR/full.zip"] = server / L"anr-fg-V.B20-full.zip";
    int downloads = 0;
    std::vector<std::wstring> commands;
    Services services;
    services.wine = false; // Windows; Wine has its own part below.
    services.fetch = [&](const std::wstring& url) { const auto found = pages.find(url); return found == pages.end() ? HttpResponse{404} : ok(found->second); };
    services.download = [&](const std::wstring& url, const fs::path& file) {
        const auto found = files.find(url);
        if (found == files.end()) return false;
        ++downloads;
        fs::create_directories(file.parent_path());
        std::error_code ec;
        fs::copy_file(found->second, file, fs::copy_options::overwrite_existing, ec);
        return !ec;
    };
    services.extract7z = [&](const fs::path& archive, const fs::path& folder) {
        if (read(archive) != "7z bytes") return false;
        std::error_code ec;
        fs::copy(server / L"opti", folder, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        return !ec;
    };
    services.shell = [&](std::wstring_view command) { // ANR FG's scripts, played.
        commands.emplace_back(command);
        launch_scripts::Result result{true, true, 0, "done"};
        if (command.find(L"install.ps1' -Game") != std::wstring_view::npos && command.find(L"uninstall.ps1") == std::wstring_view::npos) {
            write(game / L"OptiScaler" / L"nr_fg_install.json", "{}");
            write(game / L"dxgi.dll", "anr opti");
            write(game / L"OptiScaler.ini", "[Plugins]\r\nLoadReshade=auto\r\n");
        } else if (command.find(L"uninstall.ps1") != std::wstring_view::npos) {
            fs::remove_all(game / L"OptiScaler");
            fs::remove(game / L"dxgi.dll");
            fs::remove(game / L"OptiScaler.ini");
        }
        return result;
    };
    Target target;
    target.folder = game;
    target.root = game;
    target.exe = game / L"Game.exe";
    target.steam_appid = 1675830;
    target.title = L"1000xResist";
    const auto run = [&](Mod mod, std::string method, bool remove = false) {
        Request request;
        request.mod = mod; request.method = std::move(method); request.remove = remove; request.target = target;
        request.reshade_method = "dxgi.dll";
        auto result = apply(request, data, services);
        if (result.problem == Problem::conflict) {
            request.confirmed_warning = result.message;
            result = apply(request, data, services);
        }
        return result;
    };

    // ReShade as dxgi.dll with its ini, custom menu key, trimmed shader packs and ready-made presets.
    auto outcome = [&] {
        Request request;
        request.mod = Mod::reshade; request.method = "dxgi.dll"; request.target = target;
        request.reshade_method = "dxgi.dll"; request.reshade_key = "insert";
        return apply(request, data, services);
    }();
    if (!outcome.ok() || read(game / L"dxgi.dll") != "reshade 64" || !file_io::isFile(game / L"ReShade.ini") ||
        iniValue(read(game / L"ReShade.ini"), "INPUT", "KeyOverlay") != "45,0,0,0" ||
        outcome.message.find(L"Insert") == std::wstring::npos ||
        read(game / L"reshade-shaders" / L"Shaders" / L"ReShade.fxh") != "fxh" || file_io::isFile(game / L"reshade-shaders" / L"README.md") ||
        read(game / L"reshade-shaders" / L"Shaders" / L"SweetFX" / L"Vibrance.fx") != "vib" ||
        file_io::isFile(game / L"reshade-shaders" / L"Shaders" / L"SweetFX" / L"Template.fx") ||
        read(game / L"reshade-shaders" / L"Shaders" / L"prod80" / L"PD80_04_Color_Temperature.fx") != "pd80" ||
        file_io::isFile(game / L"reshade-shaders" / L"Shaders" / L"prod80" / L"PD80_04_Magical_Rectangle.fx") ||
        read(game / L"reshade-shaders" / L"Textures" / L"prod80" / L"pd80_bluenoise.png") != "pd80tex" ||
        file_io::isFile(game / L"reshade-shaders" / L"Textures" / L"prod80" / L"pd80_lut.png") ||
        !file_io::isFile(game / L"reshade-presets" / L"Default.ini") ||
        !file_io::isFile(game / L"reshade-presets" / L"Color Correction.ini")) return 40;
    auto record = loadRecord(data, game);
    if (!record || !record->find(Mod::reshade) || record->find(Mod::reshade)->version != "6.8.0") return 41;
    auto state = scan(target, &*record);
    if (!state[Mod::reshade].present || !state[Mod::reshade].ours || state[Mod::reshade].method != "dxgi.dll" || !state.has_dlss || state.dlss_files.size() != 2) return 42;
    // RenoDX on top: the game's add-on by its Steam app ID.
    outcome = run(Mod::renodx, "game");
    if (!outcome.ok() || read(game / L"renodx-1000xresist.addon64") != "renodx addon") return 43;
    // OptiScaler as dxgi.dll: ReShade moves to ReShade64.dll, which OptiScaler loads.
    {
        Request conflict;
        conflict.target = target;
        conflict.mod = Mod::optiscaler;
        conflict.method = "dxgi.dll";
        conflict.confirmed_warning = L"stale";
        const auto warning = apply(conflict, data, services);
        if (warning.problem != Problem::conflict || warning.message.find(L"ReShade") == std::wstring::npos ||
            read(game / "dxgi.dll") != "reshade 64" || fs::exists(game / "OptiScaler.ini")) return 101;
    }
    outcome = run(Mod::optiscaler, "dxgi.dll");
    if (!outcome.ok() || read(game / L"dxgi.dll") != "optiscaler" || read(game / L"ReShade64.dll") != "reshade 64" ||
        read(game / L"D3D12_Optiscaler" / L"D3D12Core.dll") != "core" || file_io::isFile(game / L"setup_windows.bat") ||
        fs::exists(game / L"Licenses") || iniValue(read(game / L"OptiScaler.ini"), "Plugins", "LoadReshade") != "true") return 44;
    record = loadRecord(data, game);
    state = scan(target, &*record);
    if (!state[Mod::optiscaler].ours || state[Mod::optiscaler].version != L"0.9.5" || !state[Mod::reshade].ours) return 45;
    const auto shown = badges(state);
    if (shown.size() != 4 || shown[0] != L"ReShade" || shown[1] != L"RenoDX" || shown[2] != L"OptiScaler" || !shown[3].starts_with(L"DLSS")) return 46;
    // An update keeps the user's OptiScaler.ini.
    write(game / L"OptiScaler.ini", "[Plugins]\r\nLoadReshade=true\r\n[Menu]\r\nScale=2\r\n");
    const int before_update = downloads;
    outcome = run(Mod::optiscaler, "dxgi.dll");
    if (!outcome.ok() || downloads != before_update || iniValue(read(game / L"OptiScaler.ini"), "Menu", "Scale") != "2") return 47;
    // OptiScaler out: ReShade back as dxgi.dll, OptiScaler's folder gone.
    outcome = run(Mod::optiscaler, "", true);
    if (!outcome.ok() || read(game / L"dxgi.dll") != "reshade 64" || fs::exists(game / L"ReShade64.dll") || fs::exists(game / L"libxess.dll") ||
        fs::exists(game / L"D3D12_Optiscaler") || fs::exists(game / L"OptiScaler.ini")) return 48;
    // OptiScaler as winmm.dll: the game's own winmm.dll is kept aside and comes back.
    outcome = run(Mod::optiscaler, "winmm.dll");
    if (!outcome.ok() || read(game / L"winmm.dll") != "optiscaler" || read(game / L"winmm.dll.launchme-backup") != "the game's own winmm" ||
        read(game / L"dxgi.dll") != "reshade 64") return 49;
    outcome = run(Mod::optiscaler, "", true);
    if (!outcome.ok() || read(game / L"winmm.dll") != "the game's own winmm" || fs::exists(game / L"winmm.dll.launchme-backup")) return 50;
    // DLSS: every DLL of the game replaced (anywhere under it), the originals back on removal.
    outcome = run(Mod::dlss, "all");
    if (!outcome.ok() || read(game / L"Engine" / L"Plugins" / L"nvngx_dlss.dll") != "new dlss" || read(game / L"nvngx_dlssg.dll") != "new frame generation" ||
        read(game / L"Engine" / L"Plugins" / L"nvngx_dlss.dll.launchme-backup") != "old dlss") return 51;
    outcome = run(Mod::dlss, "", true);
    if (!outcome.ok() || read(game / L"Engine" / L"Plugins" / L"nvngx_dlss.dll") != "old dlss" || read(game / L"nvngx_dlssg.dll") != "old frame generation") return 52;
    // ReShade out takes its add-ons, shaders and presets with it; the folder is as it was.
    outcome = run(Mod::reshade, "", true);
    if (!outcome.ok() || fs::exists(game / L"dxgi.dll") || fs::exists(game / L"renodx-1000xresist.addon64") || fs::exists(game / L"reshade-shaders") ||
        fs::exists(game / L"reshade-presets") || fs::exists(game / L"ReShade.ini") || loadRecord(data, game)) return 53;
    // Another tool's mod is shown but never removed here.
    write(game / L"OptiScaler.ini", "[Plugins]\r\n");
    outcome = run(Mod::optiscaler, "", true);
    if (outcome.ok() || !scan(target, nullptr)[Mod::optiscaler].present) return 54;
    fs::remove(game / L"OptiScaler.ini");
    // ANR FG's full package: its checksum, its own installer with the proxy, ReShade moved aside for it.
    if (!run(Mod::reshade, "dxgi.dll").ok()) return 55;
    outcome = run(Mod::anr, "auto");
    if (!outcome.ok() || commands.size() != 1 || commands[0].find(L"install.ps1' -Game '" + game.wstring() + L"' -Proxy 'dxgi.dll'") == std::wstring::npos ||
        read(game / L"ReShade64.dll") != "reshade 64" || iniValue(read(game / L"OptiScaler.ini"), "Plugins", "LoadReshade") != "true") return 56;
    record = loadRecord(data, game);
    state = scan(target, record ? &*record : nullptr);
    if (!state[Mod::anr].present || !state[Mod::anr].ours || state[Mod::anr].method != "full" || state[Mod::anr].version != L"V.B20" ||
        !state[Mod::optiscaler].present || state[Mod::optiscaler].ours) return 57;
    if (run(Mod::optiscaler, "dxgi.dll").ok()) return 58; // Its OptiScaler is the package's.
    outcome = run(Mod::anr, "", true);
    if (!outcome.ok() || commands.size() != 2 || commands[1].find(L"uninstall.ps1' -Game") == std::wstring::npos ||
        read(game / L"dxgi.dll") != "reshade 64" || fs::exists(game / L"ReShade64.dll")) return 59;
    // The presets the player made or changed in the game stay, Launchme's untouched ones do not.
    write(game / L"reshade-presets" / L"Default.ini", "Techniques=Vibrance\r\n");
    write(game / L"reshade-presets" / L"Mine.ini", "Techniques=Curves\r\n");
    if (!run(Mod::reshade, "", true).ok()) return 60;
    if (read(game / L"reshade-presets" / L"Default.ini") != "Techniques=Vibrance\r\n" || !file_io::isFile(game / L"reshade-presets" / L"Mine.ini") ||
        file_io::isFile(game / L"reshade-presets" / L"Color Correction.ini")) return 148;
    fs::remove_all(game / L"reshade-presets");
    // A package whose checksum does not match is refused and dropped.
    pages[L"https://github.com/a/ANR/SHA256SUMS.txt"] = std::string(64, 'a') + "  anr-fg-V.B20-full.zip\n";
    fs::remove_all(data / L"cache" / L"anr");
    outcome = run(Mod::anr, "full");
    if (outcome.ok() || commands.size() != 2 || fs::exists(data / L"cache" / L"anr" / L"V.B20" / L"anr-fg-V.B20-full.zip")) return 61;
    // Without SHA256SUMS.txt (or when it lacks the package), GitHub's asset digest verifies the archive;
    // with neither checksum source, installation is still refused.
    {
        const auto saved_release = pages[std::wstring(sources::anr_latest)];
        pages[std::wstring(sources::anr_latest)] =
            R"({"tag_name":"FG-V.B20","assets":[{"name":"anr-fg-V.B20-full.zip","digest":"sha256:)" + anr_sum +
            R"(","browser_download_url":"https://github.com/a/ANR/full.zip"}]})";
        const auto parsed = sources::release(pages[std::wstring(sources::anr_latest)]);
        if (!parsed || parsed->assets.empty() || parsed->assets[0].sha256 != anr_sum) return 68;
        fs::remove_all(data / L"cache" / L"anr");
        if (!run(Mod::anr, "full").ok() || commands.size() != 3) return 69;
        if (!run(Mod::anr, "", true).ok() || commands.size() != 4) return 70;
        pages[std::wstring(sources::anr_latest)] =
            R"({"tag_name":"FG-V.B20","assets":[{"name":"anr-fg-V.B20-full.zip","browser_download_url":"https://github.com/a/ANR/full.zip"},)"
            R"({"name":"nr-record-1.2-SHA256SUMS.txt","browser_download_url":"https://github.com/a/ANR/nr-record-1.2-SHA256SUMS.txt"}]})";
        fs::remove_all(data / L"cache" / L"anr");
        outcome = run(Mod::anr, "full");
        if (outcome.ok() || commands.size() != 4) return 71;
        pages[std::wstring(sources::anr_latest)] = saved_release;
    }
    // Anti-cheat: asked once, then installed when allowed.
    write(game / L"EasyAntiCheat" / L"Settings.json", "{}");
    outcome = run(Mod::reshade, "dxgi.dll");
    if (outcome.problem != Problem::anticheat || outcome.message.find(L"Easy Anti-Cheat") == std::wstring::npos || fs::exists(game / L"dxgi.dll")) return 62;
    Request allowed;
    allowed.mod = Mod::reshade; allowed.method = "dxgi.dll"; allowed.target = target; allowed.allow_anticheat = true;
    if (!apply(allowed, data, services).ok() || read(game / L"dxgi.dll") != "reshade 64") return 63;
    // No DLSS in a game: nothing to update.
    const auto bare = root / L"Bare";
    write(bare / L"Bare.exe", "MZ");
    Request no_dlss;
    no_dlss.mod = Mod::dlss; no_dlss.target.folder = bare; no_dlss.target.root = bare;
    if (apply(no_dlss, data, services).ok()) return 64;
    // The game's program: an Unreal game's shipping build over larger tools.
    write(root / L"Unreal" / L"Game" / L"Binaries" / L"Win64" / L"Game-Win64-Shipping.exe", "MZ");
    write(root / L"Unreal" / L"Game.exe", std::string(4096, 'x'));
    write(root / L"Unreal" / L"unins000.exe", std::string(8192, 'x'));
    if (mainExecutable(root / L"Unreal").filename() != L"Game-Win64-Shipping.exe") return 65;
    fs::remove(root / L"Unreal" / L"Game" / L"Binaries" / L"Win64" / L"Game-Win64-Shipping.exe");
    if (mainExecutable(root / L"Unreal").filename() != L"Game.exe") return 66;
    // A 32-bit program by its PE header.
    std::string pe(0x100, '\0');
    pe[0] = 'M'; pe[1] = 'Z'; pe[0x3c] = static_cast<char>(0x80);
    pe.replace(0x80, 6, std::string("PE\0\0\x4c\x01", 6));
    write(root / L"x86.exe", pe);
    pe[0x84] = static_cast<char>(0x64); pe[0x85] = static_cast<char>(0x86);
    write(root / L"x64.exe", pe);
    if (!x86Image(root / L"x86.exe") || x86Image(root / L"x64.exe") || x86Image(root / L"Bare" / L"Bare.exe")) return 67;
    Target pc;
    pc.steam_appid = 49520;
    pc.title = L"Metro 2033 Redux";
    if (!localPhysX(pc) || recommend(pc, {}).size() != 1) return 102;
    pc.steam_appid = 0;
    if (!recommend(pc, {}).empty()) return 103;
    pc.steam_appid = 200260;
    pc.folder = root / "arkham";
    write(pc.folder / "BatmanAC.exe", "game");
    write(pc.folder / "PhysXLoader.dll", "original");
    write(pc.folder / "PhysXCore.dll", "unsupported");
    Request unsupported;
    unsupported.mod = Mod::unhobblex;
    unsupported.target = pc;
    if (apply(unsupported, data, {}).ok() || read(pc.folder / "PhysXLoader.dll") != "original") return 104;
    pc.kind = TargetKind::emulator;
    if (recommend(pc, L"GZLE01").empty() || !recommend(pc, L"GZLP01").empty() ||
        recommend(pc, L"SCUS97399").empty() || recommend(pc, L"01006F8002326000").empty()) return 105;
    const auto fire_emblem = recommend(pc, L"010055D009F78000");
    if (fire_emblem.empty() || fire_emblem.front()->url.find(L"010055D009F78800") == std::wstring_view::npos) return 111;
    emulator_saves::Environment env;
    const auto profile = root / "profiles";
    env.folders[L"ryujinx"] = profile;
    const auto mods = profile / "games" / "01006f8002326000" / "mods.json";
    write(mods, R"({"mods":[{"name":"60 FPS","enabled":false},{"name":"21:9","enabled":true}],"untouched":42})");
    emulator_saves::GameQuery query{L"ryujinx", root / "Ryujinx.exe", root / "Animal Crossing [01006F8002326000].nsp"};
    const auto first = emulator_mods::read(query, env);
    if (first.options.size() != 2 || first.options[0].enabled || !first.options[1].enabled || !emulator_mods::toggle(first, 0)) return 106;
    if (emulator_mods::toggle(first, 1) || read(mods).find("42") == std::string::npos ||
        !file_io::isFile(mods.parent_path() / "mods.json.launchme-backup")) return 107;
    const auto second = emulator_mods::read(query, env);
    if (second.options.size() != 2 || !second.options[0].enabled || !second.options[1].enabled) return 108;
    query = {L"dolphin", root / "Dolphin.exe", root / "game.iso"};
    env.folders[L"dolphin"] = profile;
    std::string disc(128, '\0');
    disc.replace(0, 6, "GZLE01");
    disc.replace(0x1c, 4, "\xc2\x33\x9f\x3d");
    write(query.rom, disc);
    const auto ini = profile / "GameSettings" / "GZLE01.ini";
    write(ini, "[Gecko]\r\n$Wide [Author]\r\n01234567 12345678\r\n[Gecko_Enabled]\r\n$Wide\r\n[Core]\r\nCPUThread = True\r\n");
    const auto gc = emulator_mods::read(query, env);
    if (gc.options.size() != 1 || !gc.options.front().enabled || !emulator_mods::toggle(gc, 0)) return 109;
    const auto off = emulator_mods::read(query, env);
    if (off.options.size() != 1 || off.options.front().enabled || read(ini).find("CPUThread = True\r\n") == std::string::npos ||
        !emulator_mods::toggle(off, 0) || emulator_mods::toggle(off, 0)) return 110;
    const auto sys = root / "Sys" / "GameSettings" / "GZL.ini";
    const std::string shipped = "[OnFrame]\n$Fast boot\n0x80000000:byte:1\n[OnFrame_Enabled]\n$Fast boot\n";
    write(sys, shipped);
    const auto merged = emulator_mods::read(query, env);
    if (merged.options.size() != 2 || !merged.options[0].enabled || !emulator_mods::toggle(merged, 0) ||
        read(sys) != shipped || read(ini).find("[OnFrame_Disabled]\r\n$Fast boot") == std::string::npos ||
        emulator_mods::read(query, env).options.at(0).enabled) return 112;

    // A portable Qt fork, an unrelated title, DLC and stale keys left over from a larger list.
    const auto portable = root / "Lichii" / "user";
    const auto qt = portable / "config" / "qt-config.ini";
    const auto load = portable / "load" / "01006000040C2000";
    const auto decimal = std::to_string(0x01006000040C2000ULL);
    const auto settings = "[DisabledAddOns]\nsize=2\n1\\title_id=42\n1\\disabled\\size=0\n2\\title_id=" + decimal +
        "\n2\\disabled\\size=2\n2\\disabled\\1\\d=DLC\n2\\disabled\\2\\d=Wide\n2\\disabled\\3\\d=60 FPS\n[Other]\na=b\n";
    write(qt, settings);
    write(load / "60 FPS" / "exefs" / "patch.ips", "test");
    write(load / "Wide" / "romfs" / "patch", "test");
    write(load / "notes" / "README.txt", "test");
    query = {L"lichii", root / "Lichii" / "lichii.exe", root / "Game [01006000040C2000].nsp"};
    const auto light = emulator_mods::read(query, env, false);
    if (light.serial != L"01006000040C2000" || !light.options.empty() || !light.file.empty()) return 113;
    const auto eden = emulator_mods::read(query, env);
    if (eden.folder != load || eden.options.size() != 2 || !eden.options[0].enabled || eden.options[1].enabled ||
        !emulator_mods::toggle(eden, 0) || emulator_mods::toggle(eden, 1)) return 114;
    const auto changed = emulator_mods::read(query, env);
    if (changed.options.size() != 2 || changed.options[0].enabled || changed.options[1].enabled ||
        !emulator_mods::toggle(changed, 1) || read(qt.parent_path() / "qt-config.ini.launchme-backup") != settings ||
        read(qt).find("1\\title_id=42") == std::string::npos || read(qt).find("1\\d=DLC") == std::string::npos ||
        read(qt).find("[Other]\na=b") == std::string::npos || read(qt).find("=Wide") != std::string::npos) return 115;
    write(qt, "[DisabledAddOns]\nsize=1\n1\\title_id=42\n");
    if (!emulator_mods::toggle(emulator_mods::read(query, env), 0) || read(qt).find("2\\title_id=" + decimal) == std::string::npos ||
        emulator_mods::read(query, env).options.at(0).enabled) return 116;
    write(qt, "[DisabledAddOns]\nsize=1\n");
    if (emulator_mods::read(query, env).writable) return 117;
    query.emulator = L"switch";
    write(qt, "[Data%20Storage]\nload_directory=ignored\nload_directory\\default=true\n");
    if (emulator_mods::read(query, env).options.size() != 2) return 124;
    query.program = root / "unknown" / "fork.exe";
    env.folders[L"eden"] = portable;
    if (!emulator_mods::read(query, env).file.empty()) return 125;

    // Ryujinx enables folders by default, even before its manager first saves mods.json.
    const auto ryu = root / "ryu";
    env.folders[L"ryujinx"] = ryu;
    query.emulator = L"ryujinx";
    const auto content = ryu / "mods" / "contents" / "01006000040c2000";
    write(content / "60FPS" / "exefs" / "patch", "test");
    write(content / "Translation" / "romfs" / "text", "test");
    const auto fresh = emulator_mods::read(query, env);
    if (fresh.options.size() != 2 || fs::exists(fresh.file) || !fresh.options[0].enabled ||
        !emulator_mods::toggle(fresh, 0) || emulator_mods::toggle(fresh, 1)) return 118;
    const auto disabled = emulator_mods::read(query, env);
    if (disabled.options.size() != 2 || disabled.options[0].enabled || !disabled.options[1].enabled ||
        !emulator_mods::toggle(disabled, 0) || !emulator_mods::read(query, env).options.at(0).enabled) return 119;
    write(fresh.file, R"({"mods":"invalid"})");
    if (emulator_mods::read(query, env).writable) return 120;

    const auto cemu = root / "cemu";
    env.folders[L"cemu"] = cemu;
    query = {L"cemu", cemu / "Cemu.exe", root / "Game.wux"};
    const auto xml = cemu / "settings.xml";
    const auto packs = cemu / "graphicPacks";
    const auto cache = "<content><GameCache><Entry><title_id>" + std::to_string(0x00050000101C9500ULL) +
        "</title_id><path>" + text_encoding::utf8Lenient(query.rom.generic_wstring()) + "</path></Entry></GameCache>";
    write(packs / "One" / "rules.txt", "[Definition]\nversion = 6\ntitleIds = 00050000101c9500, 00050000101C9400\nname = FPS++\n");
    write(packs / "Two" / "rules.txt", "[Definition]\nversion=4\ntitleIds=00050000101C9500\nname=Wide\ndefault=1\n");
    write(packs / "Other" / "rules.txt", "[Definition]\nversion=6\ntitleIds=00050000101C9400\n");
    write(xml, cache + R"(<GraphicPack><Entry filename="graphicPacks/One/rules.txt" disabled="true"><Preset>A</Preset></Entry></GraphicPack></content>)");
    const auto wiiu = emulator_mods::read(query, env);
    if (wiiu.serial != L"00050000101C9500" || wiiu.options.size() != 2 || !wiiu.options[0].shared ||
        wiiu.options[0].enabled || !wiiu.options[1].enabled || !emulator_mods::toggle(wiiu, 0) ||
        read(xml).find("<Preset>A</Preset>") == std::string::npos || !emulator_mods::read(query, env).options.at(0).enabled) return 121;
    write(xml, cache + "<GraphicPack /></content>");
    if (!emulator_mods::toggle(emulator_mods::read(query, env), 1) || emulator_mods::read(query, env).options.at(1).enabled) return 122;
    write(xml, cache + "<GraphicPack><Entry /></GraphicPack></content>");
    if (emulator_mods::read(query, env).writable) return 123;

    // Under Wine: ReShade comes with Microsoft's shader compiler (its sum checked), and the DLLs placed are named to Wine.
    {
        const auto deck = root / L"Gra pod Wine";
        write(deck / "Game.exe", "MZ fake game");
        Request request;
        request.mod = Mod::reshade; request.method = "dxgi.dll"; request.target.folder = request.target.root = deck; request.target.exe = deck / "Game.exe";
        auto wine = services;
        wine.wine = true;
        files[std::wstring(sources::compiler64.url)] = server / L"slim.zip"; // Not the file expected.
        if (apply(request, data, wine).ok() || file_io::isFile(deck / "dxgi.dll") || file_io::isFile(deck / "d3dcompiler_47.dll")) return 142;
        const auto sum = hashing::fileHex(hashing::Algorithm::sha256, server / L"slim.zip");
        wine.compiler_sha256 = sum;
        if (!apply(request, data, wine).ok() || !file_io::isFile(deck / "dxgi.dll") || !file_io::isFile(deck / "d3dcompiler_47.dll")) return 143;
        request.mod = Mod::optiscaler; request.method = "winmm.dll";
        auto result = apply(request, data, wine);
        request.confirmed_warning = result.message;
        if (!result.ok() && !apply(request, data, wine).ok()) return 144;
        // Another slot than ReShade's: both stay, each named to Wine; Proton takes dxgi from the game's folder by itself.
        if (overridesUnder(data, deck) != "d3dcompiler_47=n,b;dxgi=n,b;winmm=n,b" || overridesUnder(data, deck, true) != "winmm=n,b" || !overridesUnder(data, root / L"Gra").empty()) {
            std::cerr << overridesUnder(data, deck) << '\n'; return 145;
        }
        for (const auto mod : {Mod::optiscaler, Mod::reshade}) {
            request.mod = mod; request.remove = true; request.confirmed_warning.clear();
            result = apply(request, data, wine);
            request.confirmed_warning = result.message;
            if (!result.ok() && !apply(request, data, wine).ok()) return 146;
        }
        if (!overridesUnder(data, deck).empty() || file_io::isFile(deck / "winmm.dll") || file_io::isFile(deck / "d3dcompiler_47.dll")) return 147;
    }
    return emulatorPatches(root / L"patches");
}
