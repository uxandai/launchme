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

- **Two faces**: TV mode (shelves, XMB, Flix, Metro, PSfive, snitch, Glassy; fullscreen trailer viewer on `T` / `R3`, boot videos from Steam Deck Repo, Music visualizer screensaver, a CRT filter, a pad cursor on L3 + R3 and a handheld mode) and a desktop window with a sidebar, a game pane, Classic/Glass styles and dark colour themes.
- **Every store**: local installs, GOG and Epic accounts, Amazon ([guide](docs/AMAZON_GAMES.md)), Xbox and Game Pass with offline play ([guide](docs/XBOX.md)), itch.io, EA, Battle.net, Ubisoft, Prism Launcher; a Launchers tab that installs the launchers themselves and a Deals tab with free and discounted games.
- **Emulation**: EmuDeck / ES-DE ROM folders, about 30 systems with their logos, optional user-supplied console startup intro videos on launch (`%LOCALAPPDATA%\Launchme\emulation\intros\` or `assets/intros/`), emulators found or chosen by hand, BIOS readiness checks and ISO9660 / `PARAM.SFO` disc identification.
- **Your own games**: DRM-free folders, an interactive `.exe`/`.msi` installer wizard with automatic executable detection, and anything added by hand or dropped on the window.
- **Artwork**: SteamGridDB (animated too) and a dozen other sources, 4K backgrounds with FSR 1 upscaling, a variant browser and crop editor; animated wallpapers, also from Wallpaper Engine.
- **Library**: grid (with your collections as tiles), list, Stage, coverflow, game-case shelf and more; filters by play mode and an advanced filter (rules clicked together), smart collections that fill themselves; one tile per game across stores and emulators with a version picker; collections synced with Steam; Recently played.
- **Playing**: unified **Game properties** window (metadata, artwork, launch options, per-game FPS limit, scripts, mods, saves, shortcuts and NFC cartridges), Steam account switching, installs and downloads in one list, per-game logs, HDR switching and scripts before the launch, after the start and after the exit, one-click game mods (ReShade, RenoDX, OptiScaler, DLSS, DLSS 5, ANR frame generation), Proton per game on Linux (Steam games too), an in-game overlay (experimental) with a game switcher, a glass bar with the game's FPS and display mode and compact controllers and sound menus, an install queue for store downloads, GOG achievements and GOG's overlay without Galaxy (Comet).
- **Details**: metadata (descriptions translated into your language by DeepL or the AI companion, optional), playtime, achievements (also GOG, Epic, RetroAchievements and local saves of DRM-free games, with an unlock card over the game), ratings, PCGamingWiki technical badges & anti-cheat status, system requirements, screenshots and similar games.
- **Aurelia** (optional): Steam games without the Steam client, with cloud saves around play; Launchme installs the Aurelia release it was checked with ([guide](docs/AURELIA.md)).
- **Extras**: Storage Manager, Notification Center with Do Not Disturb, Sunshine / Apollo streaming sync, Screenshot gallery (Steam and built-in capture with custom keyboard/gamepad shortcuts), Glance news hub, Tarot game picker, an AI companion, widgets (a power, settings and notifications toolbar, any Discord client, system media controls, performance, downloads, controllers and sound, quick switches, and an Inactive area to hide widgets), close to tray, profile with play stats, save backups (Ludusavi), a profile backup to move launchme to another PC or Steam Deck, import from Playnite.
- **Plugins**: HowLongToBeat and Achievements built in; write your own with the [Plugin SDK](docs/plugins/README.md).
- **Sound**: interface sounds from the [UI SFX](https://github.com/romainsimon/uisfx) Minimal pack (CC0), menu music themes, and optional TV-mode background game soundtracks (YouTube via `yt-dlp` / iTunes fallback, with prefetching and cache limits).
- **Light on the PC**: drops to low priority and almost no drawing while a game runs; updates itself.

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
| [TheGamesDB](https://forums.thegamesdb.net) | public key from the forum | more artwork |
| [DeepL](https://www.deepl.com/pro-api) | API Free | translated game descriptions |

The AI companion needs a model: a free [Gemini key](https://aistudio.google.com/apikey) (**Settings → Assistant**),
or Claude, Grok or a local Ollama. All keys are stored encrypted for your Windows user (DPAPI; AES-GCM on Linux).
A key can also come from an environment variable (e.g. `STEAMGRIDDB_API_KEY`), or from a one-line text file
such as `%LOCALAPPDATA%\Launchme\steamgriddb_api_key.txt`, which launchme encrypts in place the first time it reads it.

## Building

Windows 10/11 x64, Visual Studio 2026 with the C++ workload, Git and network on the first configure.

```powershell
.\tools\build.ps1          # Release, runtime in build\vs
.\tools\build.ps1 -Test    # also runs every test
```

Installer: `tools\build-installer.ps1` (Inno Setup 6.6+). Code layout and conventions: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

### Linux (highly experimental, WIP)

SDL3 and Impeller (Vulkan/OpenGL) in place of Win32 and Direct2D; Steam, Heroic, Lutris and Prism; Windows games
through umu-launcher, Proton or Wine ([docs/LINUX_WINE.md](docs/LINUX_WINE.md)). Expect bugs. Details: [docs/linux-port.md](docs/linux-port.md).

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
