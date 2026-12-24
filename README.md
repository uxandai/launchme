# Launchme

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
| ![launchme on a phone](docs/screenshots/phone.jpg) **On your phone** | ![Tabs at the top of the home screen](docs/screenshots/tabs.jpg) **Tabs at the top** |
| ![Blades home layout](docs/screenshots/blades.jpg) **Blades** | ![The side panel](docs/screenshots/panel.jpg) **Side panel** |
| ![Glance news hub](docs/screenshots/glance.jpg) **Glance** | ![AI companion](docs/screenshots/companion.jpg) **AI companion** |

## Features

- **Two faces**: TV mode for a pad (Mist, XMB, Flix, Metro, PSfive, Strips, Snitch, Blades and Glassy layouts, a glass
  bottom bar or one side panel with everything in it, an in-game overlay) and a desktop window (sidebar, game pane, Glass or Classic style, 17 colour themes).
- **On your phone** (Settings → System → Phone): scan a code, type the PIN and add the page to your phone's home screen.
  Start and install games, use it as a remote, touchpad and keyboard, chat with the assistant, see friends, Glance,
  screenshots and achievements, and beside a running game its walkthroughs, guides, soundtrack or a mod's own live page.
  It works in your home network without an account ([how it is made](docs/PHONE.md)).
- **The home screen your way**: categories, the tabs Home, Library, Settings and More, or nothing at the top; consoles
  and stores that open in their own row; battery and Wi-Fi on handhelds and laptops. Settings can be basic or advanced.
- **Light or dark**: each of the two can be dark, light or as the system is; every colour theme has both versions.
  Corners can be rounded or square, also separately for each.
- **Looks**: ready-made Steam-ish, Xbox-ish, PS5-ish, PS3-ish and Switch-ish looks, your own saved looks, a CRT
  filter, wallpapers and interface sound sets: your own (WAV, MP3 or FLAC) or AudioLoader's themes.
  Keep a still or animated wallpaper visible on the home screen and in the library, in game details, or both.
- **Search that acts**: games, collections, settings, places and friends in one search; play, open the details or add to a
  collection right there. Ctrl+K does the same in the window.
- **One library for every store**: Steam, GOG, Epic, EA, Battle.net, Ubisoft, Amazon, Xbox / Game Pass, itch.io,
  Prism Launcher, a Gacha catalog (HoYoPlay, Kuro, Yostar, Gryphline and more, 22 titles), DRM-free folders and your
  own programs; one tile per game across stores and emulators.
- **The build made for your system first**: GOG, Epic and itch.io install a game's Mac or Linux version when there is one,
  and the Windows version through Wine or Proton when there is not.
- **Downloads and installations** in one place: what is being installed now, its speed and time left, the queue, updates
  and free space, with pause, order and stop.
- **Deals**: a Stores tab laid out like a shop. Free games to keep, coming giveaways, discounts, always free games and
  free add-ons from Steam, GOG, Epic, itch.io and other shops, with prices, ratings, search and filters.
- **Launchers**: Steam, GOG Galaxy, Epic, Playnite, GeForce NOW, emulators and more, installed from one place.
- **Recomps**: a Stores tab with thousands of PC ports of console games. Drop in your own disc or cartridge image;
  launchme checks it, installs the port and adds it to the library. [How it works](docs/recomps.md).
- **Switch games on a Mac**: turns your own dump into a native application with nxnative, with a list of what runs and
  how well. [How it works and what it needs](docs/nxnative.md).
- **Battle.net with [OpenBNet](docs/openbnet.md)** offers optional account sync, direct installs and experimental
  early play for selected Windows titles. Linux includes the upstream client.
- **DualSense over Bluetooth, as if on a cable**: the optional [bridge](docs/dualsense.md) brings adaptive triggers,
  haptics, the speaker, the microphone and the light bar to games that support the controller (Windows, up to four
  controllers; experimental on Linux). Every controller has a live button, stick and trigger tester.
- **Frame pacing**: a frame limiter, global or per game, with an *even frames* mode for the steadiest motion and a *low
  latency* one, plus a frame-time graph over the game. Windows: 64-bit DirectX 10 to 12 games without anti-cheat;
  Linux: through MangoHud; macOS: Windows games.
- **Emulation**: a setup wizard that uses your ES-DE, EmuDeck or RetroDECK folders or prepares everything itself:
  emulators from their own projects, folders per console, your own BIOS files recognised by checksum
  ([guide](docs/emulation.md)). Emulators found or picked per game (xbased for original Xbox CHD images).
- **Your RomM server**: browse the ROM library you keep on another computer and download games from it straight into
  your ROM folder ([guide](docs/emulation.md#your-romm-server)).
- **Apps** beside the games: Discord, Spotify, Stremio, VLC, store launchers and your own programs, in a collection of
  their own.
- **Library** offers Grid, List, Wall, Album, Cinematic, Detailed, Coverflow and Big Box views with variants, filters, smart collections
  and Steam collections. Choose where platforms and collections appear, arrange their tiles, set backgrounds
  and pick collection logos. Restore hidden items in **Settings → Library → Platform and collection visibility**.
- **Game properties**: metadata (descriptions translated into your language, optional; IGDB, TheGamesDB, RAWG,
  ScreenScraper and the stores), artwork from SteamGridDB and others, launch options, scripts, mods (ReShade, RenoDX,
  OptiScaler, DLSS), its own soundtrack.
  Open the installation folder or locate the game executable, ROM or disc image under **Launching**.
  Browse [recommended mods](docs/recommended-mods.md) and manage supported emulator profiles under **Mods**.
- **Saves**: automatic backups of PC games (Ludusavi) and emulated games (launchme's own, with or without EmuDeck),
  every backup listed and restorable, whole-emulator backups, Steam Cloud and Aurelia cloud shown per game. Any game
  can have save folders you choose yourself.
- **Achievements**: a card over the game for Steam, GOG, Epic, Xbox, RetroAchievements, RPCS3, shadPS4 and DRM-free games,
  with its own look and sounds, and a lasting copy of what you earned, whatever the store forgets.
- **Add-ons your way**: extra textures, voices and DLC of Epic and GOG games are chosen before the installation, each
  with its size, and can be changed later.
- **Power and network on the couch**: battery, power modes, Wi-Fi and Bluetooth in the right drawer; a power limit (TDP),
  also per game, on the ROG Ally and on Linux handhelds with SteamOS Manager.
- **Wide screens**: backgrounds and screenshots made for 21:9 and 32:9 too.
- **Details**: playtime, achievements, HowLongToBeat, PCGamingWiki badges,
  ProtonDB and Steam Deck ratings (Linux).
- **Plugins**: a [catalogue](https://github.com/uxandai/launchme-plugins) to install them from, in Settings; the first one,
  NXTranslate, adds Polish translations to Switch games. You can write your own ([SDK](docs/plugins/README.md)).
- **Extras**: built-in **Soundtrack Player** (YouTube OST streaming via `yt-dlp` + offline Steam OSTs, 20-band visualizer, TV mini-player & desktop bar), game updates (Epic, GOG, Amazon, Xbox), friends from Steam, Xbox and Epic in [one list](docs/FRIENDS.md), screenshots, Notification Center, widgets, Glance news, an AI companion
  (Gemini, Claude, Grok or Ollama), Sunshine / Apollo sync, Steam account switching, Aurelia for Steam games without the Steam client ([guide](docs/AURELIA.md)).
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

### macOS (experimental)

The Mac build draws with Metal and runs Windows games in Wine (Soju), with Launchme's own bridges to the stores.
Building, the ways to play Windows games from Steam and the limits: [macOS port notes](docs/macos-port.md).

#### Opening the app: it is not signed with an Apple Developer ID

The app you build yourself opens at once. A copy that was downloaded or sent to you is put in quarantine, and macOS
refuses it ("Apple could not verify…", "unidentified developer" or "is damaged and can't be opened"). Do this only
with a copy from this repository's [releases](https://github.com/uxandai/launchme/releases) or your own build:

1. Move `Launchme.app` to `/Applications` and open it once. macOS blocks it; close the message.
2. Open **System Settings → Privacy & Security**, scroll down to **Security** and click **Open Anyway** next to
   Launchme, then confirm. The button is there for about an hour after the blocked start; macOS remembers the choice
   ([Apple's guide](https://support.apple.com/guide/mac-help/mh40616/mac)). Since macOS 15 this replaces the old
   Control-click → Open.

If there is no such button, or macOS says the app is damaged, take the quarantine off in Terminal:

```sh
xattr -dr com.apple.quarantine /Applications/Launchme.app
```

This removes the mark from Launchme alone; Gatekeeper stays on for everything else, and there is no need to turn it off.
After an update downloaded by hand the same step may be needed again.

If the app still closes at once on Apple silicon, its signature was broken on the way (for example by an archiver).
Sign it again for this Mac: `codesign --force --deep --sign - /Applications/Launchme.app`.

## License

Copyright © 2026 uxandai. [GNU GPL v3 or later](LICENSE) (releases up to 0.3.2: MIT). Third-party notices ship in
`plugin-packages/licenses/` and `assets/companion-embeddings/`; studio logos from HVR88's
[Monochrome Gaming Logos](https://github.com/HVR88/Monochrome-Gaming-Logos), case fronts from Twicethedad's
[Game Cases](https://github.com/Twicethedad/Game-Cases) (MIT). The recomp catalogue is
[RecompLauncher](https://recomplauncher.com)'s, by Ripalda ([elripalda](https://github.com/elripalda/RecompLauncher), GPL-3.0), with more ports from [recompiled-games-list](https://github.com/wangxiaoxiang5599/recompiled-games-list) by
wangxiaoxiang5599 (CC BY 4.0). Switch games are built with
[nxnative](https://github.com/seedds/nxnative) (MIT), listed by [nx-game-list](https://github.com/heyflorin/nx-game-list), with
pictures from [titledb](https://github.com/blawar/titledb). Deals come from the stores
themselves and from [CheapShark](https://www.cheapshark.com), [GamerPower](https://www.gamerpower.com) and
[FreeToGame](https://www.freetogame.com). Launchme is not affiliated with any store or console
vendor and does not bundle ROMs, BIOS files, emulators, or copyrighted console startup videos (bring your own).
Trademarks belong to their owners.
