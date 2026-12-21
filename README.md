![launchme](docs/branding/readme-banner.svg)

**[Website](https://uxandai.github.io/launchme-website/)** · **[Changelog](changelog/)** · **[Download](../../releases/latest)** ·
**[Discord](https://discord.gg/JrEwvwAMKu)** · **[Architecture](docs/ARCHITECTURE.md)**

A console-style game launcher for Windows 10/11, made for a gamepad: Steam, GOG, Epic, EA, Battle.net, Ubisoft,
Amazon, Xbox, itch.io, DRM-free folders, emulators and your own programs in one library. Native C++20 (Win32, Direct2D),
no HTML UI. English, Polish, Brazilian Portuguese, Spanish, German and French.

> **Linux: highly experimental (WIP)**, built from the same sources, with Proton/Wine for Windows games.
> See [Linux](#linux-highly-experimental-wip).

![PSfive home layout](docs/screenshots/psfive.jpg)

| | |
| --- | --- |
| ![Desktop window](docs/screenshots/desktop.jpg) **Desktop window** | ![Settings in the desktop window](docs/screenshots/desktop-settings.jpg) **Settings** |
| ![XMB home layout](docs/screenshots/xmb.jpg) **XMB** | ![Metro home layout](docs/screenshots/metro.jpg) **Metro** |
| ![Game details](docs/screenshots/game-details.jpg) **Game details** | ![TV mode layouts](docs/screenshots/layouts.jpg) **TV mode layouts** |
| ![List+ library view](docs/screenshots/list-plus.jpg) **List+** | ![Coverflow library view](docs/screenshots/coverflow.jpg) **Coverflow** |
| ![Search anywhere](docs/screenshots/search.jpg) **Search** | ![Widgets drawer](docs/screenshots/widgets.jpg) **Widgets** |
| ![Glance news hub](docs/screenshots/glance.jpg) **Glance** | ![AI companion](docs/screenshots/companion.jpg) **AI companion** |

## Features

- **Two faces**: TV mode for a pad (Mist, XMB, Flix, Metro, PSfive, Snitch and Glassy layouts, a glass bottom bar,
  an in-game overlay) and a desktop window (sidebar, game pane, Glass or Classic style, dark themes).
- **Looks**: ready-made Steam-ish, Xbox-ish, PS5-ish, PS3-ish and Switch-ish looks, your own saved looks, a CRT
  filter, wallpapers and custom interface sound sets (WAV, MP3 or FLAC).
  Keep a still or animated wallpaper visible on the home screen and in the library, in game details, or both.
- **One library for every store**: Steam, GOG, Epic, EA, Battle.net, Ubisoft, Amazon, Xbox / Game Pass, itch.io,
  Prism Launcher, a Gacha catalog (HoYoPlay, Kuro, Yostar, Gryphline and more, 22 titles), DRM-free folders and your
  own programs; one tile per game across stores and emulators.
- **Battle.net with [OpenBNet](docs/openbnet.md)** offers optional account sync, direct installs and experimental
  early play for selected Windows titles. Linux includes the upstream client.
- **Controllers** have a live button, stick and trigger tester. The optional [DualSense Bluetooth bridge](docs/dualsense.md)
  brings haptics and adaptive triggers to compatible games.
- **Emulation**: EmuDeck / ES-DE ROM folders, about 30 systems, emulators found or picked per game (xbased for
  original Xbox CHD images), BIOS checks.
- **Library** offers Grid, List, Cinematic, Detailed and Coverflow views with variants, filters, smart collections
  and Steam collections. Choose where platforms and collections appear, arrange their tiles, set backgrounds
  and pick collection logos. Restore hidden items in **Settings → Library → Platform and collection visibility**.
- **Game properties**: metadata (descriptions translated into your language, optional; IGDB, TheGamesDB, RAWG,
  ScreenScraper and the stores), artwork from SteamGridDB and others, launch options, scripts, mods (ReShade, RenoDX,
  OptiScaler, DLSS), its own soundtrack.
  Open the installation folder or locate the game executable, ROM or disc image under **Launching**.
  On Windows, browse [recommended mods](docs/recommended-mods.md) and manage supported emulator profiles under **Mods**.
- **Saves**: automatic backups of PC games (Ludusavi) and emulated games (launchme's own, with or without EmuDeck),
  every backup listed and restorable, whole-emulator backups, Steam Cloud and Aurelia cloud shown per game.
- **Details**: playtime, achievements (Steam, GOG, Epic, RetroAchievements), HowLongToBeat, PCGamingWiki badges,
  ProtonDB and Steam Deck ratings (Linux).
- **Extras**: built-in **Soundtrack Player** (YouTube OST streaming via `yt-dlp` + offline Steam OSTs, 20-band visualizer, TV mini-player & desktop bar), downloads, install queue and game updates (Epic, GOG, Amazon, Xbox), screenshots, Notification Center, widgets, Glance news, an AI companion
  (Gemini, Claude, Grok or Ollama), Sunshine / Apollo sync, Steam account switching, plugins
  ([SDK](docs/plugins/README.md)), Aurelia for Steam games without the Steam client ([guide](docs/AURELIA.md)).
- **Light on the PC**: almost no drawing while a game runs; updates itself.

## Controls

| Action | Keyboard or mouse | Controller |
| --- | --- | --- |
| Open a platform or collection menu in TV mode | Right-click or hold Enter | Y or hold A |
| Open a platform or collection menu on the desktop | Right-click the sidebar entry | — |
| Open a game location in *Game properties → Launching* | Click the path or press Enter | A |
| Reorder a TV tile after selecting *Move* | ← / →, Enter to save, Esc to cancel | Left / Right, A to save, B to cancel |
| Go back from the first option on a nested settings page | ↑ then Enter, or Esc | Up then A, or B |
| Clear recent TV searches | Select *Clear search history* and confirm with Enter | Select and confirm with A |
| Screensaver: open the shown game / step through games | Enter / ← → or PgUp PgDn | A / LB RB |
| Soundtrack Player playback | Space (play/pause), PgUp / PgDn (prev/next track), Ctrl+F (search) | X (play/pause), LB / RB (prev/next), Y (search) |

## Download

[Releases](../../releases): `launchme-<version>-win64-setup.exe` installs for your account (no admin prompt; `/ALLUSERS`
for Program Files, `/VERYSILENT` for silent), or unpack `launchme-<version>-win64.zip` anywhere. Linux:
`launchme-<version>-x86_64.AppImage`. Settings, keys and caches live in `%LOCALAPPDATA%\Launchme`
(Linux: `~/.local/share/launchme`; any folder with `LAUNCHME_CONFIG_DIR`).

## API keys (optional, free)

Nothing is needed to start; paste keys in **Settings → Media & data → Service keys** (or set the variable).

| Service | Key | For |
| --- | --- | --- |
| [SteamGridDB](https://www.steamgriddb.com) (recommended) | Preferences → API | artwork |
| [Steam Web API](https://steamcommunity.com/dev/apikey) | any domain, e.g. `localhost` | friends, uninstalled games, achievements |
| [RAWG](https://rawg.io/apidocs) | *Get API key* | ratings and metadata outside Steam |
| [ScreenScraper](https://www.screenscraper.fr) | account + developer credentials | emulated games |
| [TheGamesDB](https://forums.thegamesdb.net) | public key from the forum | console games' descriptions, more artwork |
| [IGDB](https://api-docs.igdb.com) | a free Twitch app's Client ID and Client Secret ([dev.twitch.tv/console](https://dev.twitch.tv/console)) | games' descriptions, dates and covers on every console |
| [DeepL](https://www.deepl.com/pro-api) | API Free | translated game descriptions |

The AI companion needs a model: a free [Gemini key](https://aistudio.google.com/apikey) (**Settings → Assistant**),
or Claude, Grok or a local Ollama. Her pictures and her memory model (about 90 MB) are not in the download:
**Settings → Assistant → Download required files** fetches them from GitHub, and offers updates. All keys are stored encrypted for your Windows user (DPAPI; AES-GCM on Linux).
A key can also come from an environment variable (e.g. `STEAMGRIDDB_API_KEY`), or from a one-line text file
such as `%LOCALAPPDATA%\Launchme\steamgriddb_api_key.txt`, which launchme encrypts in place the first time it reads it.

## Building

Windows 10/11 x64, Visual Studio 2026 with the C++ workload, Git and network on the first configure.
The optional Windows OpenBNet helper requires Cargo and Rust 1.92 or newer.

```powershell
.\tools\build.ps1          # Release, runtime in build\vs
.\tools\build.ps1 -Test    # also runs every test
```

Installer: `tools\build-installer.ps1` (Inno Setup 6.6+). Code layout and conventions: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

### Linux (highly experimental, WIP)

The Linux build uses SDL3 and Impeller (Vulkan/OpenGL) and supports Steam (native and Flatpak), Heroic, Lutris and Prism.
The AppImage includes HowLongToBeat and Achievements. Windows games run through
[umu-launcher, Proton or Wine](docs/LINUX_WINE.md). See the [Linux port notes](docs/linux-port.md) for limitations.

```sh
tools/linux/build-impeller.sh   # once
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/linux
./build/linux/launchme
```

## License

Copyright © 2026 uxandai. [GNU GPL v3 or later](LICENSE) (releases up to 0.3.2: MIT). Third-party notices ship in
`plugin-packages/licenses/` and `assets/companion-embeddings/`; studio logos from HVR88's
[Monochrome Gaming Logos](https://github.com/HVR88/Monochrome-Gaming-Logos), case fronts from Twicethedad's
[Game Cases](https://github.com/Twicethedad/Game-Cases) (MIT). Launchme is not affiliated with any store or console
vendor and does not bundle ROMs, BIOS files, emulators, or copyrighted console startup videos (bring your own).
Trademarks belong to their owners.
