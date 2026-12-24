// Gry emulowane from the ROM folder (src/library/emulation_scan.cpp): the built-in parsers' globs,
// titles, the setup found on disk and the commands. With "--live" it lists what this computer's
// EmuDeck / ES-DE setup holds (a diagnostic run, nothing is checked).
#include "../src/library/emulation_scan.hpp"
#include "fixture_path.hpp"
#include "../src/platform/text_encoding.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <string_view>

using namespace emulation_scan;

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--live") {
        const auto setup = load(systemEnvironment(), {});
        const auto out = [](const std::wstring& text) { std::cout << text_encoding::utf8Lenient(text); };
        out(L"roms: " + setup.paths.roms.wstring() + L" (" + setup.paths.origin + L")\ntools: " + setup.paths.tools.wstring() +
            L"\nemulators: " + setup.paths.emulators.wstring() + L"\n");
        const auto result = scan(setup);
        out(L"games: " + std::to_wstring(result.games.size()) + L", hidden " + std::to_wstring(result.hidden) + L", excluded " + std::to_wstring(result.excluded) + L"\n");
        for (const auto& game : result.games)
            out(game.platform + L" | " + game.name + L" | " + game.rom.wstring() + L"\n    " + game.play_action->target + L" " + game.play_action->arguments +
                L"  [" + game.play_action->working_directory.wstring() + L"]\n");
        return 0;
    }
    // Globs as Steam ROM Manager reads them.
    if (match(L"**/${title}@(.bin|.chd|.iso)", L"Game (Europe).chd") != L"Game (Europe)") return 1;
    if (match(L"**/${title}@(.bin|.chd|.iso)", L"sub/Game.ISO") != L"Game") return 2;
    if (match(L"**/${title}@(.bin|.chd|.iso)", L"Game.txt")) return 3;
    if (match(L"**/${title}/PS3_GAME/USRDIR/@(eboot.bin|iso.bin.edat)", L"Demon's Souls/PS3_GAME/USRDIR/EBOOT.BIN") != L"Demon's Souls") return 4;
    if (match(L"${title}/**/*.rpx", L"Zelda BotW/code/U-King.rpx") != L"Zelda BotW") return 5;
    if (match(L"${title}@(.wux|.wua)", L"sub/Game.wux")) return 6; // No "**/": the system folder's top only.
    if (match(L"{genesis/**/!(homebrew),megadrive/**}/${title}@(.md)", L"genesis/homebrew/x.md")) return 7;
    if (match(L"{genesis/**/!(homebrew),megadrive/**}/${title}@(.md)", L"genesis/eu/Sonic.md") != L"Sonic") return 8;
    // Titles as a shelf shows them.
    if (displayTitle(L"Legend of Zelda, The - The Wind Waker (Europe) (En,Fr,De,Es,It)") != L"The Legend of Zelda - The Wind Waker") return 10;
    if (displayTitle(L"Final Fantasy Resonance [0100606026F12000][v0]") != L"Final Fantasy Resonance") return 11;
    if (displayTitle(L"CannonFodder_v1.2_CD32") != L"Cannon Fodder") return 12;
    if (displayTitle(L"Yoshis Crafted World v1.0.1") != L"Yoshis Crafted World") return 13;
    // Systems and platforms.
    if (platformForSystem(L"ps2") != L"PS2" || platformForSystem(L"psx") != L"PS1" || platformForSystem(L"snes") != L"SNES" ||
        platformForSystem(L"fbneo") != L"Arcade" || platformForSystem(L"tic80") != L"Retro") return 20;
    if (systemOf(fixturePath(L"K:\\Emulation\\roms\\ps2\\Game.iso")) != L"ps2" || systemOf(fixturePath(L"K:\\x\\Game.iso"), fixturePath(L"K:\\x")) != L"") return 21;
    if (!romFile(L"a.nsp") || !romFile(L"a.chd") || romFile(L"a.exe") || romFile(L"a.txt")) return 22;
    // A typed command.
    const auto typed = commandAction(fixturePath(L"\"C:\\Emu\\pcsx2.exe\" -fullscreen %ROM%"), fixturePath(L"D:\\Games\\a b.iso"));
    if (typed.target != fixturePath(L"C:\\Emu\\pcsx2.exe") || typed.arguments != L"-fullscreen \"" + fixturePath(L"D:\\Games\\a b.iso") + L"\"") return 30;
    if (commandAction(L"\"C:\\Emu\\x.exe\"", fixturePath(L"D:\\r.bin")).arguments != L"\"" + fixturePath(L"D:\\r.bin") + L"\"") return 31;
    // A program picked for one game: the emulator its name says (its own program, a build or a fork).
    {
        const std::pair<std::wstring, std::wstring_view> programs[] = {
            {fixturePath(L"K:\\Emulation\\custom_emulators\\ryujinx-1.3.3-win_x64\\publish\\Ryujinx.exe"), L"ryujinx"},
            {fixturePath(L"C:\\Emu\\Ryujinx.Ava.exe"), L"ryujinx"}, {fixturePath(L"C:\\Emu\\Ryubing.exe"), L"ryujinx"},
            {L"/home/deck/Applications/Ryujinx-1.3.3-x64.AppImage", L"ryujinx"},
            {fixturePath(L"C:\\Emu\\eden.exe"), L"eden"}, {fixturePath(L"C:\\Emu\\citron.exe"), L"citron"}, {fixturePath(L"C:\\Emu\\yuzu.exe"), L"yuzu"},
            {fixturePath(L"C:\\Emu\\suyu.exe"), L"yuzu"}, {fixturePath(L"C:\\Emu\\sudachi.exe"), L"yuzu"},
            {fixturePath(L"K:\\Emulation\\custom_emulators\\switch2\\orchid-v0.7.0-windows-x86_64-pgo\\orchid.exe"), L"switch2"},
            {fixturePath(L"C:\\Emu\\Eglantine.exe"), L"switch2"}, {fixturePath(L"C:\\Emu\\KytyPS5.exe"), L"ps5"},
            {fixturePath(L"C:\\Emu\\xenia_canary.exe"), L"xenia"}, {fixturePath(L"C:\\Emu\\xenia.exe"), L"xenia"},
            {fixturePath(L"D:\\Games\\xbased-1.3.9-windows-x64\\xbased.exe"), L"xbased"}, {L"/home/deck/Applications/xbased-1.3.9-x86_64.AppImage", L"xbased"},
            {fixturePath(L"C:\\Emu\\pcsx2-qtx64-avx2.exe"), L"pcsx2"}, {fixturePath(L"C:\\Emu\\rpcs3.exe"), L"rpcs3"},
            {fixturePath(L"C:\\Emu\\Dolphin.exe"), L"dolphin"}, {fixturePath(L"C:\\Emu\\PrimeHack.exe"), L"primehack"},
            {fixturePath(L"C:\\Emu\\duckstation-qt-x64-ReleaseLTCG.exe"), L"duckstation"}, {fixturePath(L"C:\\Emu\\shadPS4.exe"), L"shadps4"},
            {fixturePath(L"C:\\Emu\\Cemu.exe"), L"cemu"}, {fixturePath(L"C:\\Emu\\citra-qt.exe"), L"azahar"}, {L"/usr/bin/dolphin-emu", L"dolphin"},
            {fixturePath(L"C:\\Emu\\my-emulator.exe"), L""}, {L"", L""}};
        for (const auto& [program, id] : programs)
            if (emulators::forProgram(program) != id) {
                std::cout << "forProgram: " << text_encoding::utf8Lenient(program) << '\n';
                return 32;
            }
    }
    // Emulators found and set by hand (src/library/emulators.hpp), in a fixture folder only.
    {
        const auto root = std::filesystem::temp_directory_path() / L"launchme-emulators-fixture";
        std::error_code error;
        std::filesystem::remove_all(root, error);
        const auto write = [](const std::filesystem::path& file, const std::string& text) {
            std::filesystem::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << text;
        };
        const auto pcsx2 = root / L"Programs" / L"PCSX2" / L"pcsx2-qtx64.exe";
        write(pcsx2, "exe");
        write(root / L"Emulation" / L"tools" / L"launchers" / L"pcsx2.ps1",
              "$emulatorFile = \"" + text_encoding::utf8(pcsx2.generic_wstring()) + "\"\r\nemulatorInit\r\n");
        write(root / L"Emulation" / L"roms" / L"ps2" / L"Game.iso", "iso");
        write(root / L"Program Files" / L"Dolphin" / L"Dolphin.exe", "exe");
        const auto manual = root / L"Elsewhere" / L"duck.exe";
        write(manual, "exe");
        Environment environment;
        environment.windows = true; environment.registry = false;
        environment.home = root; environment.app_data = root / L"AppData";
        environment.system_root = fixturePath(L"C:\\Windows");
        environment.program_dirs = {root / L"Program Files"};
        const auto roms = root / L"Emulation" / L"roms";
        auto setup = load(environment, roms);
        const auto* script = setup.found(L"pcsx2");
        if (!script || script->via != emulators::Via::emudeck_script || script->target != pcsx2.lexically_normal()) return 40;
        const auto* dolphin = setup.found(L"dolphin");
        if (!dolphin || dolphin->via != emulators::Via::known_path) return 41;
        if (setup.found(L"duckstation") == nullptr || setup.found(L"duckstation")->found()) return 42;
        const auto play = action(*setup.forSystem(L"ps2"), setup, roms / L"ps2" / L"Game.iso");
        if (!play.hidden || play.arguments.find(L"pcsx2.ps1") == std::wstring::npos) return 43;
        // By hand: DuckStation's program and arguments (%ROM% placed), and PS1 started with it.
        emulators::Choices choices;
        choices.overrides["duckstation"] = {manual, L"-batch %ROM% -fullscreen"};
        choices.systems["psx"] = "duckstation";
        setup = load(environment, roms, choices);
        const auto* duck = setup.found(L"duckstation");
        if (!duck || duck->via != emulators::Via::manual) return 44;
        const auto ps1 = action(*setup.forSystem(L"psx"), setup, fixturePath(L"D:\\r.chd"));
        if (ps1.target != manual.lexically_normal().wstring() || ps1.arguments != L"-batch \"" + fixturePath(L"D:\\r.chd") + L"\" -fullscreen") return 45;
        // A system chosen for an emulator that is not found has no command.
        choices.systems["ps2"] = "retroarch";
        setup = load(environment, roms, choices);
        if (!action(*setup.forSystem(L"ps2"), setup, fixturePath(L"D:\\a.iso")).target.empty()) return 46;
        // A ROM folder: two system folders with games.
        write(roms / L"snes" / L"Mario.sfc", "rom");
        if (!romFolder(roms) || romFolder(root / L"Programs")) return 47;
        // PS3 (RPCS3: PS3_GAME folders and .iso disc dumps), PS4 (shadPS4), PS Vita (Vita3K) and ScummVM.
        {
            const auto emulators = root / L"AppData" / L"EmuDeck" / L"Emulators";
            write(emulators / L"RPCS3" / L"rpcs3.exe", "exe");
            write(emulators / L"shadps4-qt" / L"shadPS4QtLauncher.exe", "exe");
            write(emulators / L"vita3k" / L"Vita3K.exe", "exe");
            write(root / L"Emulation" / L"tools" / L"launchers" / L"scummvm.ps1", "$emulatorFile = \"\"\r\n");
            write(roms / L"ps3" / L"MotorStorm - Apocalypse (Europe) (En,Fr,Pl) (v02.00).iso", "iso");
            write(roms / L"ps3" / L"Demon's Souls" / L"PS3_GAME" / L"USRDIR" / L"EBOOT.BIN", "elf");
            write(roms / L"ps3" / L"Demon's Souls" / L"PS3_GAME" / L"USRDIR" / L"internal.iso", "iso");
            write(roms / L"ps4" / L"shortcuts" / L"Bloodborne.lnk", "lnk");
            write(roms / L"ps4" / L"CUSA00900" / L"eboot.bin", "elf");
            write(roms / L"psvita" / L"PCSE00000" / L"eboot.bin", "elf");
            write(roms / L"scummvm" / L"Monkey Island" / L"monkey.scummvm", "monkey");
            // Xbox: xbased (beside EmuDeck's emulators) takes CHD and XISO images too.
            write(emulators / L"xbased" / L"xbased.exe", "exe");
            write(roms / L"xbox" / L"Halo (USA).chd", "chd");
            write(roms / L"xbox" / L"Fable (Europe).xiso", "xiso");
            choices = {};
            setup = load(environment, roms, choices);
            const auto result = scan(setup);
            const auto game = [&](std::wstring_view platform, std::wstring_view title) -> const Game* {
                for (const auto& entry : result.games) if (entry.platform == platform && entry.name == title) return &entry;
                return nullptr;
            };
            const auto* motorstorm = game(L"PS3", L"MotorStorm - Apocalypse");
            const auto* demons = game(L"PS3", L"Demon's Souls");
            const auto* bloodborne = game(L"PS4", L"Bloodborne");
            const auto* cusa = game(L"PS4", L"CUSA00900");
            const auto* vita = game(L"PS Vita", L"PCSE00000");
            const auto* monkey = game(L"Retro", L"monkey");
            if (!motorstorm || !demons || result.system_counts.at(L"ps3") != 2 || !bloodborne || !cusa || !vita || !monkey) return 48;
            const auto* halo = game(L"Xbox", L"Halo");
            if (!halo || !game(L"Xbox", L"Fable") || result.system_counts.at(L"xbox") != 2 ||
                halo->play_action->target.find(L"xbased.exe") == std::wstring::npos ||
                halo->play_action->arguments != L"\"" + (roms / L"xbox" / L"Halo (USA).chd").wstring() + L"\"") return 93;
            if (motorstorm->play_action->target.find(L"rpcs3.exe") == std::wstring::npos ||
                motorstorm->play_action->arguments != L"--no-gui \"" + (roms / L"ps3" / L"MotorStorm - Apocalypse (Europe) (En,Fr,Pl) (v02.00).iso").wstring() + L"\"")
                return 89;
            // Standalone PS3 Blu-ray .iso outside roms\ps3 (sector 1 header or PS3VOLUME PVD).
            {
                const auto bd_iso = root / L"Downloads" / L"MotorStorm.iso";
                std::string image(0x8050, '\0');
                image.replace(0x0800, 12, "PlayStation3");
                write(bd_iso, image);
                if (guessPlatform(bd_iso) != L"PS3") return 90;
                std::fill(image.begin(), image.end(), '\0');
                image.replace(0x8028, 9, "PS3VOLUME");
                write(bd_iso, image);
                if (guessPlatform(bd_iso) != L"PS3") return 91;
            }
            // No EmuDeck launcher for shadPS4: its shortcut starts itself; the game's folder goes to the program.
            if (bloodborne->play_action->target != (roms / L"ps4" / L"shortcuts" / L"Bloodborne.lnk").wstring()) return 49;
            if (cusa->play_action->target.find(L"shadPS4QtLauncher.exe") == std::wstring::npos ||
                cusa->play_action->arguments.find(L"eboot.bin") == std::wstring::npos) return 50;
            // Vita3K by its title ID; ScummVM through EmuDeck's launcher with the file in its --path word.
            if (vita->play_action->arguments != L"-F -r \"PCSE00000\"") return 51;
            if (!monkey->play_action->hidden || monkey->play_action->arguments.find(L"'--path=" + (roms / L"scummvm" / L"Monkey Island" / L"monkey.scummvm").wstring() + L"'") ==
                std::wstring::npos) return 52;
            // RetroArch without the system's core: missing; with it: not.
            const auto retroarch = emulators / L"RetroArch" / L"retroarch.exe";
            write(retroarch, "exe");
            choices.systems["snes"] = "retroarch";
            setup = load(environment, roms, choices);
            const auto& snes = *setup.forSystem(L"snes");
            if (core(snes, setup) != retroarch.parent_path() / L"cores" / L"snes9x_libretro.dll" || !coreMissing(snes, setup)) return 53;
            write(retroarch.parent_path() / L"cores" / L"snes9x_libretro.dll", "dll");
            if (coreMissing(snes, setup) || !core(*setup.forSystem(L"ps2"), setup).empty()) return 54;
        }
        // Each system's explicit folder replaces its default, including loose ROMs in the root.
        const auto custom_ps2 = root / L"Separate drive" / L"PlayStation games";
        const auto custom_switch2 = root / L"Separate drive" / L"Nintendo games";
        const auto custom_ps5 = root / L"Separate drive" / L"New PlayStation";
        write(custom_ps2 / L"New Game.iso", "iso");
        write(custom_switch2 / L"New Nintendo.xci", "rom");
        write(custom_switch2 / L"Nested" / L"Nintendo NSP.nsp", "rom");
        write(custom_ps5 / L"New Sony" / L"eboot.bin", "elf");
        write(custom_ps5 / L"Nested" / L"Another Sony" / L"EBOOT.BIN", "elf");
        write(custom_ps5 / L"New Sony" / L"module.elf", "support file");
        write(custom_ps5 / L"New Sony" / L"data.bin", "support file");
        write(custom_ps5 / L"Empty Game" / L"readme.txt", "not a game");
        write(custom_ps5 / L"readme.txt", "ignored");
        write(roms / L"switch" / L"Original.nsp", "rom");
        write(roms / L"Loose.nsp", "rom");
        choices = {};
        choices.roms = {{"ps2", custom_ps2}, {"switch2", custom_switch2}, {"ps5", custom_ps5}};
        choices.overrides["ps5"] = {manual, L"--game %ROM% --custom"};
        choices.overrides["switch2"] = {pcsx2, L"--rom %ROM%"};
        setup = load(environment, roms, choices);
        if (setup.forSystem(L"ps2")->folder != custom_ps2 || !setup.forSystem(L"ps2")->present ||
            setup.forSystem(L"ps5")->platform != L"PS5" || setup.forSystem(L"switch2")->platform != L"Switch 2") return 70;
        auto result = scan(setup);
        if (result.system_counts[L"ps2"] != 1 || result.system_counts[L"ps5"] != 2 ||
            result.system_counts[L"switch2"] != 2 || result.system_counts[L"switch"] != 2) return 71;
        for (const auto& game : result.games) {
            if (game.platform == L"PS2" && game.name != L"New Game") return 72;
            if (game.platform == L"PS5" && (game.play_action->target != manual.wstring() ||
                game.play_action->arguments != L"--game \"" + game.rom.wstring() + L"\" --custom")) return 73;
            if (game.platform == L"PS5" && game.name != L"New Sony" && game.name != L"Another Sony") return 81;
            if (game.platform == L"Switch 2" && game.play_action->target != pcsx2.wstring()) return 74;
        }
        // Missing override: no silent fallback to the old folder. Reset: defaults are scanned again.
        choices.roms["switch"] = root / L"Disconnected";
        result = scan(load(environment, roms, choices));
        if (result.system_counts.contains(L"switch")) return 75;
        choices.roms.erase("switch");
        choices.roms.erase("ps2");
        result = scan(load(environment, roms, choices));
        if (result.system_counts[L"switch"] != 2 || result.system_counts[L"ps2"] != 1) return 76;
        for (const auto& game : result.games) if (game.platform == L"PS2" && game.name != L"Game") return 77;
        // No global folder or EmuDeck: only the two manual profiles, separately configured.
        Environment standalone; standalone.windows = true; standalone.registry = false;
        setup = load(standalone, {}, choices);
        result = scan(setup);
        if (!setup.paths.roms.empty() || result.games.size() != 4 || result.system_counts[L"ps5"] != 2 ||
            result.system_counts[L"switch2"] != 2) return 78;
        choices.overrides.clear();
        setup = load(standalone, {}, choices);
        if (setup.emulatorFor(*setup.forSystem(L"ps5")) || setup.emulatorFor(*setup.forSystem(L"switch2")) ||
            !action(*setup.forSystem(L"ps5"), setup, custom_ps5 / L"New Sony" / L"eboot.bin").target.empty()) return 79;
        // Multiple rules for one system share its override (PS4: shortcuts and extracted games).
        choices.roms = {{"ps4", roms / L"ps4"}};
        setup = load(standalone, {}, choices);
        if (scan(setup).system_counts[L"ps4"] != 2) return 80;
        // Switch 2 dumps kept unpacked: one game per folder, keyed by the folder, started from the newest
        // updates\<n>\exefs\main, else base\exefs\main, else <n>\exefs\main, else exefs\main; a folder with
        // no part of a ROM extension (only exefs\main) is found too.
        {
            const auto dumps = root / L"Switch 2 dumps";
            write(dumps / L"KirbyAirRiders" / L"base" / L"exefs" / L"main", "nso");
            write(dumps / L"KirbyAirRiders" / L"base" / L"romfs" / L"EffectScript.nso", "part");
            write(dumps / L"KirbyAirRiders" / L"updates" / L"65536" / L"exefs" / L"main", "nso");
            write(dumps / L"KirbyAirRiders" / L"updates" / L"131072" / L"exefs" / L"main", "nso");
            write(dumps / L"Fire Emblem Fortunes Weave" / L"131072" / L"exefs" / L"main", "nso");
            write(dumps / L"Fire Emblem Fortunes Weave" / L"131072" / L"exefs" / L"subsdk0", "nso");
            write(dumps / L"Fire Emblem Fortunes Weave" / L"131072" / L"romfs" / L"data.bin", "data");
            write(dumps / L"Loose" / L"exefs" / L"main", "nso");
            write(dumps / L"Not a game" / L"readme.txt", "text");
            // Packages: a .nup beside the dumps is a game; one inside a folder makes the folder a game (a dump's
            // exefs\main still starts it when there is one).
            write(dumps / L"Standalone [0400E88025B1A000].nup", "nup");
            write(dumps / L"Packaged" / L"updates" / L"Packaged 1.0.1.nup", "nup");
            write(dumps / L"Loose" / L"updates" / L"Loose 1.0.1.nup", "nup");
            choices = {};
            choices.roms = {{"switch2", dumps}};
            choices.overrides["switch2"] = {pcsx2, L"%ROM%"};
            result = scan(load(standalone, {}, choices));
            if (result.system_counts[L"switch2"] != 5) return 82;
            const auto packaged = std::find_if(result.games.begin(), result.games.end(), [&](const Game& item) { return item.install_directory == dumps / L"Packaged"; });
            const auto standalone_nup = std::find_if(result.games.begin(), result.games.end(), [&](const Game& item) { return item.rom == dumps / L"Standalone [0400E88025B1A000].nup"; });
            if (packaged == result.games.end() || packaged->name != L"Packaged" || packaged->rom != dumps / L"Packaged" / L"updates" / L"Packaged 1.0.1.nup" ||
                standalone_nup == result.games.end() || standalone_nup->name != L"Standalone" || standalone_nup->platform != L"Switch 2") return 87;
            const std::pair<const wchar_t*, std::filesystem::path> expected[] = {
                {L"KirbyAirRiders", dumps / L"KirbyAirRiders" / L"updates" / L"131072" / L"exefs" / L"main"},
                {L"Fire Emblem Fortunes Weave", dumps / L"Fire Emblem Fortunes Weave" / L"131072" / L"exefs" / L"main"},
                {L"Loose", dumps / L"Loose" / L"exefs" / L"main"}};
            for (const auto& [folder, main] : expected) {
                const auto game = std::find_if(result.games.begin(), result.games.end(), [&](const Game& item) { return item.install_directory == dumps / folder; });
                if (game == result.games.end() || game->rom != main || game->app_id != romAppId(dumps / folder)) return 83;
            }
            // From a picked exefs\main (or a folder inside the dump) back to the game's folder.
            if (switch2Folder(dumps / L"KirbyAirRiders" / L"updates" / L"65536" / L"exefs" / L"main") != dumps / L"KirbyAirRiders" ||
                switch2Folder(dumps / L"KirbyAirRiders" / L"base" / L"exefs" / L"main") != dumps / L"KirbyAirRiders" ||
                switch2Folder(dumps / L"KirbyAirRiders" / L"base") != dumps / L"KirbyAirRiders" ||
                switch2Folder(dumps / L"Fire Emblem Fortunes Weave" / L"131072" / L"exefs" / L"main") != dumps / L"Fire Emblem Fortunes Weave" ||
                switch2Folder(dumps / L"Loose" / L"exefs" / L"main") != dumps / L"Loose" ||
                switch2Folder(dumps / L"Loose") != dumps / L"Loose") return 84;
            // Dodaj grę: the dump's folder (or its exefs) is a Switch 2 game started from its newest main.
            const auto picked = folderGame(dumps / L"KirbyAirRiders" / L"base" / L"exefs");
            if (!picked || picked->platform != L"Switch 2" || picked->rom != expected[0].second || picked->title != L"KirbyAirRiders") return 85;
            if (folderGame(dumps / L"Not a game")) return 86;
            // A ROM beside dumps with more files than one scan reads is still found: the walk goes level by level.
            {
                const auto big = root / L"Switch 2 big";
                std::filesystem::create_directories(big / L"Aaa dump" / L"romfs");
                for (int i = 0; i < 30500; ++i) std::ofstream(big / L"Aaa dump" / L"romfs" / (L"f" + std::to_wstring(i) + L".dat"), std::ios::binary);
                write(big / L"Zzz [0100000000000000].nup", "nup");
                choices = {};
                choices.roms = {{"switch2", big}};
                choices.overrides["switch2"] = {pcsx2, L"%ROM%"};
                result = scan(load(standalone, {}, choices));
                if (result.system_counts[L"switch2"] != 1 || result.games.empty() || result.games.front().rom != big / L"Zzz [0100000000000000].nup" ||
                    result.games.front().name != L"Zzz") return 88;
            }
        }
        std::filesystem::remove_all(root, error);
    }
    std::cout << "emulation_scan passed\n";
    return 0;
}
