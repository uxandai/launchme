# Recommended mods

Open **Game properties → Mods** for an installed game. The game details shortcut is shown after the first matching scan. Following it or closing it dismisses the tip for that library key in both interfaces. This does not hide the recommendations inside Mods.

## Systems

| Mod | Windows | Linux, a Windows game in Proton or Wine | macOS |
| --- | --- | --- | --- |
| ReShade, RenoDX | ✓ | ✓ DirectX games | – |
| OptiScaler | ✓ | ✓ | – |
| DLSS library swap | ✓ | ✓ | – |
| The other installers below | ✓ | – | – |
| An emulator's own mods, patches and cheats | ✓ | ✓ native emulators | ✓ |

**Linux.** Wine's shader compiler cannot build ReShade's effects
([Wine bug 61026](https://bugs.winehq.org/show_bug.cgi?id=61026)), so Launchme puts Microsoft's `d3dcompiler_47.dll`
beside the game: a pinned file, checked by SHA-256 before anything else is written. Wine loads a game's own library
instead of its built-in one only when told to; Launchme adds the needed `WINEDLLOVERRIDES` when it starts the game and
writes them to the Steam launch options for games Steam starts. Your own overrides win. Games with a native Linux
build, or drawn with Vulkan, are what [vkBasalt](https://github.com/DadSchoorse/vkBasalt) is for.

**macOS.** ReShade does not run on Apple's D3DMetal, and OptiScaler has only been made to work in patched builds for
single games ([an example](https://github.com/flixerdev/metalscaler)). Launchme does not offer what would most
likely keep a game from starting.

## How to maintain the index

Edit [recommended_mods.inc](../src/library/recommended_mods.inc) and rebuild. This is data compiled into the program. Scanning the library does not request anything from these sites. Fields in order are Steam AppID, exact PC title, emulator serial, category, display label and HTTPS project or package page.

* For Steam games use the exact AppID. When there is no Steam ID, PC titles match case-insensitively with no fuzzy edition matching. Use zero for a title-only entry. Keep the emulator serial empty for PC rows.
* For ROMs use zero, a descriptive title and a serial as returned by [game_serials.cpp](../src/library/game_serials.cpp). Match an uppercase six-character disc ID, a sixteen-digit Switch base title ID or a compact PlayStation serial. Keep revision-specific CRCs in the label. Two builds of one game can have different patch files.
* Place the most useful recommendation first. This label appears on the tip. Use short names for TV. Review release pages, game editions, authors and requirements before adding links. Test the longest combination of recommendations and expanded rows in both views.
* A catalog entry can open a page. An installer requires reviewed code. Do not add executable commands, unattended downloads or destination paths to the index. Use the existing injected services, a pinned package, validation, an ownership record, rollback and offline tests.

## Source inventory

| Source | Matching and scope |
| --- | --- |
| [Awesome Adaptive Triggers](https://github.com/eVenent/Awesome-Adaptive-Triggers) | Selected controller integrations and telemetry tools. Some require DSX or other software. Nexus pages open in the browser. |
| [UnhobbleX 0.0.1](https://github.com/villevu/UnhobbleX/releases/tag/v0.0.1) | CPU PhysX recommendations. Only verified local-core builds qualify for the installer below. |
| [ThirteenAG Widescreen Fixes Pack](https://github.com/ThirteenAG/WidescreenFixesPack/releases) | Individual PC widescreen and Fusion Fix releases. |
| [GC/Wii Game Fixes](https://github.com/simplysanatori/gc-wii-game-fixes) | Per-disc pointers to patches and setup instructions. |
| [Switch Ultrawide/FPS](https://github.com/Fl4sh9174/Switch-Emulator-Ultrawide-FPS-Mods) | Per-title package pages. Check update version, region and build ID. |
| [PCSX2 patches](https://github.com/PCSX2/pcsx2_patches) | Individual PNACH pages. Check the CRC displayed by the emulator before using a patch. |

## Direct installation and conflicts

For Steam 49520, 43160 and 200260 the scan checks the executable, local loader, PhysXCore size and CRC from [Games.cs](https://github.com/villevu/UnhobbleX/blob/v0.0.1/tools/UnhobbleX/Games.cs), plus the additional CUDA file required by Metro. Other builds get a link. The installer verifies the SHA-256 of both the Windows ZIP and the single loader DLL. It runs no program from that archive. The original loader is backed up as `PhysXLoader.dll.launchme-backup`. A missing `physx_par.txt` gets a thread count for [standalone operation](https://github.com/villevu/UnhobbleX/blob/v0.0.1/loader/par.c). Existing settings are left in place. Removal checks the installed loader and backup before restoring. Close the game before modifying files.

The installer rescans the folder before writing. It requests confirmation for known file collisions, third-party replacements, ReShade chaining and some potentially unstable rendering combinations. A matching filename does not prove that the DLL is active in the game. Existing hard incompatibilities still stop the operation. External links and arbitrary shader, patch and cheat combinations cannot be checked this way.

## Emulator profiles

The active emulator and the save manager's data folder determine which profile is available. Opening Mods scans the profile on a worker. Open folder goes to the mod directory, or the emulator program directory when no profile is available. Close the emulator before saving. Selections reflect saved settings. Global settings, the game version and the emulator itself determine what runs. ReShade is shared across games run by the same executable.

| Emulator | Discovery and updates |
| --- | --- |
| Eden, Lichii, Citron, yuzu and compatible Qt forks | Looks for mod subdirectories with RomFS or ExeFS in `load/<title-id>`, honoring an absolute `load_directory`. Edits the title's disabled list and its Qt array counters in `config/qt-config.ini`. Keeps DLC and other titles. |
| Ryujinx and Ryubing | Matches `mods/contents/<lowercase-id>` to entries in `games/<lowercase-id>/mods.json`. New folders start enabled. The first toggle can create the profile. JSON formatting may change. |
| Dolphin and PrimeHack | Merges Gecko, ActionReplay and OnFrame definitions in the program's `Sys/GameSettings` and the user's `GameSettings` for the three-character prefix and full disc ID. Writes selections only in the user's full-ID INI. Revision-specific files and the global cheats setting are outside this editor. |
| Cemu | Matches `graphicPacks/**/rules.txt` by title ID using the RPX metadata, filename or an exact path in GameCache. Reads the pack default and GraphicPack entries in [settings.xml](https://github.com/cemu-project/Cemu/blob/main/src/config/CemuConfig.cpp). Changes enablement while preserving presets. Packs listing several IDs require confirmation. Legacy entries with a nested filename are skipped. |

The editor warns about a second enabled FPS or widescreen variant based on names. It cannot detect arbitrary patch conflicts. The UI shows four entries at a time and the total enabled across pages. Launchme blocks edits while it tracks the game as running. An emulator started separately can still overwrite the profile on exit.

Configuration files are limited to 8 MiB and Cemu rules to 1 MiB each. A changed configuration digest aborts the write and triggers a refresh. The first edit of an existing file saves a sibling `.launchme-backup` and uses atomic replacement. To recover the initial state, close the emulator and restore that backup. Keep backups private as they can contain settings for other games.

## DSX integration

[ArtOfRallyDSX](https://github.com/Theaninova/ArtOfRallyDSX) requires Unity Mod Manager installed for the copy of the game that actually launches. The installer itself can live elsewhere. After a successful local DSX bind on Windows, Launchme creates `C:\Temp\DualSenseX\DualSenseX_PortNumber.txt` if absent. Existing port files are left untouched. With DSX enabled, start Launchme before the game and check the manager log for a loaded DSX entry. The mod sends pedal effects, gear indicators and RPM colours from the car's physics update. A successful status request alone does not confirm in-game telemetry.

Run the CTest groups `game_mods`, `emulator`, `dualsense`, `library_view_state` and `polish_english`. UI tests use fake games and injected network services.
