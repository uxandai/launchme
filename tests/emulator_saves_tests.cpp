// Where emulators keep their saves (src/library/emulator_saves.cpp): yuzu-family forks found by their program's
// name or folder, and a data folder the player chose. Temporary folders only.
#include "../src/library/emulator_saves.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace emulator_saves;

namespace {
void touch(const fs::path& file) { fs::create_directories(file.parent_path()); std::ofstream(file) << ""; }
bool same(const fs::path& a, const fs::path& b) { return fs::weakly_canonical(a) == fs::weakly_canonical(b); }
} // namespace

int main() {
    const auto root = fs::temp_directory_path() / "launchme_emulator_saves_tests";
    std::error_code ec;
    fs::remove_all(root, ec);
    Environment env;
    env.app_data = root / "appdata";
    env.local_app_data = root / "local";
    env.home = root / "home";
    env.documents = root / "documents";
    // Eden's own folder, a fork's (Lichii), and a folder only named like a program's folder.
    fs::create_directories(env.app_data / "eden" / "nand" / "user" / "save");
    touch(env.app_data / "lichii" / "config" / "qt-config.ini");
    fs::create_directories(env.app_data / "lichii" / "nand" / "user" / "save");
    fs::create_directories(env.app_data / "games");

    if (!same(dataFolder(L"eden", root / "emu" / "eden" / "eden.exe", env), env.app_data / "eden")) return 1;
    if (!same(dataFolder(L"eden", root / "emu" / "Lichii" / "lichii.exe", env), env.app_data / "lichii")) return 2;          // Its program's name.
    if (!same(dataFolder(L"eden", root / "emu" / "Lichii-Windows-0.3" / "eden.exe", env), env.app_data / "lichii")) return 3; // Eden's name, its folder's.
    if (!same(dataFolder(L"eden", root / "emu" / "games" / "eden.exe", env), env.app_data / "eden")) return 4;               // Not a yuzu-family folder.
    if (!same(dataFolder(L"eden", {}, env), env.app_data / "eden")) return 5;
    fs::create_directories(root / "emu" / "portable" / "user");
    if (!same(dataFolder(L"eden", root / "emu" / "portable" / "eden.exe", env), root / "emu" / "portable" / "user")) return 6;
    {
        const auto folders = emulatorFolders(L"eden", root / "emu" / "Lichii" / "lichii.exe", env);
        if (folders.size() != 1 || !same(folders[0], env.app_data / "lichii" / "nand" / "user" / "save")) return 7;
    }

    // A chosen folder replaces the one found; its configuration is read from there.
    fs::create_directories(root / "custom" / "nand" / "user" / "save");
    env.folders[L"eden"] = root / "custom";
    if (!same(dataFolder(L"eden", root / "emu" / "eden" / "eden.exe", env), root / "custom")) return 10;
    {
        const auto folders = emulatorFolders(L"eden", root / "emu" / "eden" / "eden.exe", env);
        if (folders.size() != 1 || !same(folders[0], root / "custom" / "nand" / "user" / "save")) return 11;
    }
    env.folders[L"eden"] = root / "missing"; // Gone: found by itself again.
    if (!same(dataFolder(L"eden", root / "emu" / "eden" / "eden.exe", env), env.app_data / "eden")) return 12;

    // Kept in the settings folder.
    const auto config = root / "config";
    fs::create_directories(config);
#ifdef _WIN32
    _wputenv_s(L"LAUNCHME_CONFIG_DIR", config.wstring().c_str());
#else
    setenv("LAUNCHME_CONFIG_DIR", config.string().c_str(), 1);
#endif
    if (!chosenFolder(L"eden").empty() || !systemEnvironment().folders.empty()) return 20;
    if (!chooseFolder(L"eden", root / "custom") || !chooseFolder(L"pcsx2", root / "pcsx2 folder")) return 21;
    if (!same(chosenFolder(L"eden"), root / "custom") || systemEnvironment().folders.size() != 2) return 22;
    if (!chooseFolder(L"eden", {}) || !chosenFolder(L"eden").empty() || chosenFolder(L"pcsx2") != root / "pcsx2 folder") return 23;
    if (chooseFolder(L"bad\tid", root) || !knows(L"eden") || knows(L"xbased")) return 24;

    // Switch 2 titles (04…) in both save layouts of the family; the ID from the file, its folder or an unpacked game's.
    {
        env.folders.clear();
        const auto saves = env.app_data / "lichii" / "nand" / "user" / "save";
        const auto older = saves / "0000000000000000" / "00000000000000010000000000000002" / "0400C3F00006E000";
        const auto newer = saves / "account" / "00000000000000010000000000000002" / "0400486024DEC000";
        touch(older / "save.dat"); touch(newer / "0" / "account.sav");
        const auto located = [&](const fs::path& rom) { return locate({L"eden", root / "emu" / "Lichii" / "lichii.exe", rom, L"Game"}, env); };
        const auto kart = located(root / "roms" / "Mario Kart World [0400C3F00006E000].nsp");
        if (kart.id != L"0400C3F00006E000" || kart.items.size() != 1 || !same(kart.items[0], older)) return 30;
        if (located(root / "roms" / "Kart [0400C3F00006E000]" / "game.xci").items.size() != 1) return 31;
        const auto zelda = located(root / "roms" / "Ocarina [0400486024DEC000]" / "base" / "exefs" / "main");
        if (zelda.items.size() != 1 || !same(zelda.items[0], newer)) return 32;
        if (located(root / "roms" / "Ocarina [0400486024DEC800][v65536].nsp").items.size() != 1) return 33; // An update's: the base game's.
        if (!located(root / "roms" / "Ocarina.xci").id.empty()) return 34;
        // A file named without the ID: by the name in the emulator's own list of games.
        const auto listed = env.app_data / "lichii" / "cache" / "game_list";
        fs::create_directories(listed);
        std::ofstream(listed / "0400C3F00006E000.appname.txt") << "Mario Kart World";
        std::ofstream(listed / "0400486024DEC000.appname.txt") << "Ocarina of Time";
        const auto named = located(root / "roms" / "Mario Kart World (World).xci");
        if (named.id != L"0400C3F00006E000" || named.items.size() != 1 || !same(named.items[0], older)) return 37;
        std::ofstream(listed / "0400C3F00006F000.appname.txt") << "Mario Kart World"; // Another edition, never played.
        if (located(root / "roms" / "Mario Kart World.xci").id != L"0400C3F00006E000") return 38;
        if (!located(root / "roms" / "Mario Kart.xci").id.empty()) return 39;
        // The NAND right beside the program: lichii\nand\user\save.
        const auto beside = root / "emu" / "beside" / "nand" / "user" / "save" / "0000000000000000" / "A8F316A488F705DEA7045D3DCE943AA9" / "0400C3F00006E000";
        touch(beside / "save.dat");
        const auto near_program = locate({L"eden", root / "emu" / "beside" / "lichii.exe", root / "roms" / "Kart [0400C3F00006E000].nsp", L"Game"}, env);
        if (near_program.items.size() != 1 || !same(near_program.items[0], beside)) return 40;

        // The same with Lichii set up as the "Switch 2" emulator, as a Switch 2 game's usually is: beside the program, in
        // AppData, in a folder of another name; by the file's ID, by the emulator's own list, or by the unpacked game's.
        const auto second = [&](const fs::path& program, const fs::path& rom, std::wstring title = L"Game") { return locate({L"switch2", program, rom, std::move(title)}, env); };
        const auto direct = second(root / "emu" / "beside" / "lichii.exe", root / "roms" / "Kart [0400C3F00006E000].nsp");
        if (!direct.known || direct.items.size() != 1 || !same(direct.items[0], beside)) return 41;
        const auto roaming = second(root / "emu" / "Lichii" / "lichii.exe", root / "roms" / "game.xci", L"Mario Kart World");
        if (!roaming.known || roaming.id != L"0400C3F00006E000" || roaming.items.size() != 1 || !same(roaming.items[0], older)) return 42;
        const auto unpacked = root / "roms" / "Ocarina of Time" / "base" / "exefs";
        touch(unpacked / "main");
        const auto listed_name = second(root / "emu" / "Lichii" / "lichii.exe", unpacked / "main");
        if (listed_name.id != L"0400486024DEC000" || listed_name.items.size() != 1 || !same(listed_name.items[0], newer)) return 43;
        {   // main.npdm beside it says the title by itself.
            std::string meta(0x100, '\0');
            meta.replace(0, 4, "META"); meta[0x70] = '\x80'; meta.replace(0x80, 4, "ACI0");
            const unsigned char id[8] = {0x00, 0xE0, 0x06, 0x00, 0xF0, 0xC3, 0x00, 0x04};
            for (int i = 0; i < 8; ++i) meta[0x90 + i] = static_cast<char>(id[i]);
            const auto folder = root / "roms" / "dump" / "base" / "exefs";
            touch(folder / "main");
            std::ofstream(folder / "main.npdm", std::ios::binary) << meta;
            if (second(root / "emu" / "Lichii" / "lichii.exe", folder / "main").id != L"0400C3F00006E000") return 44;
        }
        const auto elsewhere = root / "emu" / "other" / "data" / "nand" / "user" / "save" / "0000000000000000" / "00000000000000010000000000000003" / "0400C3F00006E000";
        touch(elsewhere / "save.dat");
        const auto unknown = second(root / "emu" / "other" / "second.exe", root / "roms" / "Kart [0400C3F00006E000].nsp");
        if (unknown.items.size() != 1 || !same(unknown.items[0], elsewhere)) return 45;
        // A program with no data found is not given another emulator's saves; a chosen folder is used.
        fs::create_directories(root / "emu" / "empty");
        const auto strange = second(root / "emu" / "empty" / "second.exe", root / "roms" / "Kart [0400C3F00006E000].nsp");
        if (!strange.known || !strange.items.empty() || !dataFolder(L"switch2", root / "emu" / "empty" / "second.exe", env).empty()) return 46;
        env.folders[L"switch2"] = root / "emu" / "beside";
        if (second(root / "emu" / "empty" / "second.exe", root / "roms" / "Kart [0400C3F00006E000].nsp").items.size() != 1) return 47;
        env.folders.clear();
        // Ryujinx set up there: its own layout.
        fs::create_directories(root / "emu" / "ryu" / "portable" / "bis" / "user" / "save");
        if (!same(dataFolder(L"switch2", root / "emu" / "ryu" / "Ryujinx.exe", env), root / "emu" / "ryu" / "portable")) return 48;
        if (!knows(L"switch2") || !knows(L"switch") || knows(L"ps5")) return 49;
    }

    // A Switch game built for the Mac (nxnative): the folder the launcher names, once something is saved in it.
    {
        const auto saves = root / "nxnative" / "0100000000010000" / "save";
        fs::create_directories(saves);
        const GameQuery query{L"nxnative", {}, saves, L"Game"};
        if (const auto none = locate(query, env); !none.known || !none.items.empty()) return 35;
        std::ofstream(saves / "game.dat") << "x";
        if (const auto found = locate(query, env); found.items.size() != 1 || found.items[0] != saves || found.shared || found.id != L"0100000000010000") return 36;
    }

    fs::remove_all(root, ec);
    std::cout << "emulator_saves passed\n";
    return 0;
}
