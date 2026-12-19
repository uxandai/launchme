# Recommended mods

On Windows, open **Game properties → Mods** for an installed game. The game details shortcut is shown after the first matching scan. Following it or closing it dismisses the tip for that library key in both interfaces. This does not hide the recommendations inside Mods.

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

The active emulator and the save manager's data folder determine which profile is available. Close the emulator before saving. For Dolphin and PrimeHack only locally defined Gecko, ActionReplay and OnFrame entries in `GameSettings/<disc>.ini` can be toggled. For Ryujinx only existing `mods[].enabled` flags in `games/<lowercase-title-id>/mods.json` can be toggled. These flags describe saved selections. The emulator's global settings and the game's version still determine what runs. ReShade is shared across games run by the same emulator executable.

The reader accepts up to 1 MiB. A changed snapshot aborts the write and triggers a refresh. The first edit saves a sibling `.launchme-backup` and uses atomic replacement. To recover the initial state, close the emulator and restore that backup. Unknown schemas, other emulators and built-in codes have no write action.

Run the CTest groups `game_mods`, `library_view_state` and `polish_english`. UI tests use fake games and injected network services.
