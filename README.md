# Launchme

![launchme](docs/branding/readme-banner.svg)

**[Website](https://uxandai.github.io/launchme-website/)** · **[Download](../../releases/latest)** · **[Changelog](changelog/)** ·
**[Discord](https://discord.gg/JrEwvwAMKu)**

All your games in one library, on a screen made for a gamepad: Steam, GOG, Epic, Battle.net, Xbox, EA, Ubisoft, Amazon,
itch.io, emulators, DRM-free folders and your own programs. On the couch it looks like a console, at the desk it is a
quick window. Free, open source, and native C++20: there is no web page inside.

![PSfive home layout](docs/screenshots/psfive.jpg)

## Download

Two channels: **stable** ([latest release](../../releases/latest)) and **beta** ([pre-releases](../../releases), built from the
`beta` branch, new things earlier and sometimes rough). Switch in Settings → System and storage → Updates.

| System | File | Good to know |
| --- | --- | --- |
| **Windows 10/11** | [`win64-setup.exe`](../../releases/latest), or [`win64.zip`](../../releases/latest) to unpack anywhere | Installs for your account, without an admin prompt (`/ALLUSERS` for Program Files, `/VERYSILENT` for silent) |
| **Linux** (experimental) | [`x86_64.AppImage`](../../releases/latest) | Windows games run through [Proton or Wine](docs/LINUX_WINE.md). See [optional Linux tools](#optional-linux-tools) |
| **macOS on Apple silicon** (experimental) | [`macos-arm64.zip`](../../releases/latest) | Not signed with an Apple Developer ID: [how to open it](#macos-experimental) |

launchme updates itself on Windows and Linux; on a Mac it tells you when a new version is out. It speaks English, Polish, German, French, Spanish and Brazilian Portuguese. Settings, keys and
caches live in `%LOCALAPPDATA%\Launchme` (Linux: `~/.local/share/launchme`; any folder with `LAUNCHME_CONFIG_DIR`).

## What it looks like

| | |
| --- | --- |
| ![Blades home layout](docs/screenshots/blades.jpg) **Blades** | ![TV mode layouts](docs/screenshots/layouts.jpg) **More home layouts** |
| ![XMB home layout](docs/screenshots/xmb.jpg) **XMB** | ![Metro home layout](docs/screenshots/metro.jpg) **Metro** |
| ![List+ library view](docs/screenshots/list-plus.jpg) **The library as List+** | ![Coverflow library view](docs/screenshots/coverflow.jpg) **Coverflow** |
| ![Game details](docs/screenshots/game-details.jpg) **Game details** | ![Search anywhere](docs/screenshots/search.jpg) **Search that acts** |
| ![Desktop window](docs/screenshots/desktop.jpg) **The desktop window** | ![Settings in the desktop window](docs/screenshots/desktop-settings.jpg) **Settings** |
| ![The side panel](docs/screenshots/panel.jpg) **The side panel, also over a game** | ![Widgets drawer](docs/screenshots/widgets.jpg) **Widgets** |
| ![launchme on a phone](docs/screenshots/phone.jpg) **On your phone** | ![Glance news hub](docs/screenshots/glance.jpg) **Glance, the news** |

## What it does

**Games**
- **One tile per game**, across stores and emulators. Install, update and start games of Steam, GOG, Epic, Amazon, Xbox,
  Battle.net ([OpenBNet](docs/openbnet.md)) and itch.io; the Mac or Linux version first, when there is one. Steam games
  also without the Steam client, through [Aurelia](docs/AURELIA.md).
- **Ubisoft on Windows** offers a choice in Settings → Library → Ubisoft. Use Ubisoft Connect or opt into experimental downloads, updates and repairs in Launchme. Close Ubisoft Connect before signing in to Launchme. The optional helper downloads on first use.
- **Game identification** recognizes abbreviations like GTA6 and alternative titles from IGDB and RAWG.
- **Emulation** with a setup guide: your ES-DE, EmuDeck or RetroDECK folders, or everything prepared for you, and your own
  BIOS files checked ([guide](docs/emulation.md)). Your [RomM server](docs/emulation.md#your-romm-server) works too.
- **Recomps**: thousands of PC ports of console games. Drop in your own disc or cartridge image, launchme does the rest
  ([how](docs/recomps.md)). On a Mac also [Switch games as native applications](docs/nxnative.md).
- **Saves**: back up PC and emulated games and sync GOG and Epic saves without their launchers. If both copies change, compare their dates and choose which one to keep.
- **Deals**: free games to keep and discounts from many shops on one page.
- **Mods**: ReShade, RenoDX, OptiScaler and DLSS in and out with one button ([list](docs/recommended-mods.md)), and a
  [catalogue of plugins](https://github.com/uxandai/launchme-plugins), or [your own](https://github.com/uxandai/launchme-plugins/blob/main/CONTRIBUTING.md).

**On the couch**
- **Ten home layouts**: Mist, Blades, PSfive, XMB, Flix, Metro, Glassy, Strips, Snitch and Showcase. Ten library views, from a plain grid to Big Box.
- **Flix** lets you toggle individual game details. **XMB** can show achievement progress alongside the platform logo.
- **Interface** saves the layout, colours, wallpaper, controller prompts, interface sounds and local music together in personal styles. In Sound, press A or Enter on a sound set to preview it. Browse AudioLoader sets from DeckThemes.
- **Video wallpapers** include installed Wallpaper Engine projects. With Aurelia enabled and signed in, choose Steam Workshop in the video wallpaper gallery to search for videos tagged Everyone. Confirm a subscription to install and apply a video.
- **Dark or light, rounded or square**, a CRT filter and 17 colour themes for the desktop window.
- **Over the game**: one page for the game (screenshot, clip, pause, volume, achievements left, frame limit, screen translation), widgets or a side panel, your controllers, temperatures, cooling and GPU presets ([guide](docs/cooling.md)), music, friends, power and Wi-Fi.
- **DualSense over Bluetooth as if on a cable**: triggers, haptics, speaker and microphone ([bridge](docs/dualsense.md)).
- **Discord and a browser inside** (Windows): calls, conversations and recent channels from Discord's official web version in the side panel, or beside the sidebar in the desktop window (experimental, off by default), incoming calls as a notification you can answer, and a full-screen browser driven by the controller.
- **Even frames**: a frame limiter, for all games or one, and a performance overlay from a plain FPS number to temperatures, load and a frame-time graph. With Lossless Scaling installed, its frame generation and scaling are switched in the side panel, without its window.
- **Quick resume**: suspend a game, play another and come back, also after closing the launcher. Suspended games can be moved out of RAM.
- **Where you left off**: optional native offline save reader that shows your current mission, location and key stats right in place of the game's description across TV and desktop views.
- **Moonlight & Sunshine / Apollo**: pair clients by PIN, wake your host over LAN, sync game shortcuts and stream directly from a combined Moonlight button beside Play / Install.
- **Your phone** as a remote, keyboard and touchpad, without an account ([how](docs/PHONE.md)). Open a supported game's
  [second screen](docs/SECOND_SCREEN.md) under *Now* to play by touch, or see a suggested game and its description between sessions.

**Looking after your things**
- **Windows hibernation** in Settings → System and storage lets you add Hibernate alongside Sleep on supported PCs. Changing it affects all Windows users and requires administrator approval.
- **Saves** backed up by themselves: PC games (Ludusavi) and emulated ones, every backup listed and restorable.
- **Achievements** of Steam, GOG, Epic, Xbox, RetroAchievements and more, with their own card, look and sounds.
- **Profiles**, also for children: chosen games only, time limits, no settings — plus direct encrypted LAN profile transfer between two Launchme devices.
- **Screenshots, soundtracks, friends** ([one list](docs/FRIENDS.md)), covers from SteamGridDB, HowLongToBeat, ProtonDB.
- **An AI companion**, if you want one: Gemini, Claude, Grok or a local Ollama. One switch in the settings turns her off.
- **Light on the PC**: next to nothing is drawn while a game runs.

More in the [changelog](changelog/) and in [docs](docs/); how the code is laid out: [architecture](docs/ARCHITECTURE.md).

<details>
<summary><b>Controls worth knowing</b></summary>

| Action | Keyboard or mouse | Controller |
| --- | --- | --- |
| Open a platform or collection menu in TV mode | Right-click or hold Enter | Y or hold A |
| Open a platform or collection menu on the desktop | Right-click the sidebar entry | — |
| Open a game location in *Game properties → Launching* | Click the path or press Enter | A |
| Reorder a TV tile after selecting *Move* | ← / →, Enter to save, Esc to cancel | Left / Right, A to save, B to cancel |
| Search in Settings | Ctrl+F or F3 | X |
| Answer / decline a Discord call | Ctrl+Enter / Ctrl+Del | L3 / R3 |
| Use the reset or remove button of the focused Settings row | Delete | Y |
| Showcase and Big Box: turn the box | F2 or drag it | Press the right stick |
| Go back from the first option on a nested settings page | ↑ then Enter, or Esc | Up then A, or B |
| Clear recent TV searches | Select *Clear search history* and confirm with Enter | Select and confirm with A |
| Screensaver: open the shown game / step through games | Enter / ← → or PgUp PgDn | A / LB RB |
| Soundtrack Player playback | Space (play/pause), PgUp / PgDn (prev/next track), Ctrl+F (search) | X (play/pause), LB / RB (prev/next), Y (search) |
| Toggle launcher FPS counter | Shift+F9 | — |

</details>

<details>
<summary><b>API keys (optional, free)</b></summary>

You can start without keys. Add optional keys in **Settings → Media & data → Service keys** or set the corresponding environment variables.
Launchme can fetch public Steam achievement names, descriptions, icons and rarity without a key. Unlocks come from the player's local files or account.

| Service | Key | For |
| --- | --- | --- |
| [SteamGridDB](https://www.steamgriddb.com) (recommended) | Preferences → API | artwork |
| [Steam Web API](https://steamcommunity.com/dev/apikey) | any domain, e.g. `localhost` | friends, uninstalled games, account unlocks missing from the Steam client cache |
| [RAWG](https://rawg.io/apidocs) | *Get API key* | ratings and metadata outside Steam |
| [ScreenScraper](https://www.screenscraper.fr) | account + developer credentials | emulated games |
| [TheGamesDB](https://forums.thegamesdb.net) | public key from the forum | console games' descriptions, more artwork |
| [IGDB](https://api-docs.igdb.com) | a free Twitch app's Client ID and Client Secret ([dev.twitch.tv/console](https://dev.twitch.tv/console)) | games' descriptions, dates and covers on every console |
| [DeepL](https://www.deepl.com/pro-api) | API Free | translated game descriptions |

The AI companion needs a model: a free [Gemini key](https://aistudio.google.com/apikey) (**Settings → Integrations & AI**),
or Claude, Grok or a local Ollama, whose models launchme picks for your graphics card and moves out of the way of a game ([docs/LOCAL_MODEL.md](docs/LOCAL_MODEL.md)). Her pictures and her memory model (about 90 MB) are not in the download:
**Settings → Integrations & AI → Download required files** fetches them from GitHub, and offers updates. All keys are stored encrypted for your Windows user (DPAPI; AES-GCM on Linux).
A key can also come from an environment variable (e.g. `STEAMGRIDDB_API_KEY`), or from a one-line text file
such as `%LOCALAPPDATA%\Launchme\steamgriddb_api_key.txt`, which launchme encrypts in place the first time it reads it.

</details>

### Optional Linux tools

The AppImage includes most of its libraries. Pick the extras you need below. Package names vary by distribution.
For graphics drivers and build requirements, see the [Linux port notes](docs/linux-port.md).

| To use | Look for | Without it |
| --- | --- | --- |
| Windows games | Proton with `umu-run` (umu-launcher), Proton alone, or Wine | Native Linux games still run. [Choosing a runner](docs/LINUX_WINE.md) |
| FPS counter, CPU and GPU load, frame limit | MangoHud (`mangohud`), or MangoApp with gamescope | Games start without Launchme’s counter or limit. Games started by the Steam client use Steam’s own launch options. |
| Per-game scaling and display options | `gamescope` | Games use the desktop compositor. Launchme skips this wrapper inside Steam Game Mode. |
| GameMode optimisations | GameMode (`gamemoderun`) | Launchme skips the wrapper. |
| Last 30 seconds as a video clip | `gpu-screen-recorder` | Still screenshots remain available. |
| X11 and XWayland game windows | `libX11` and a game that reports its process ID | Screenshots fall back to desktop tools. After Quick Resume you may need to switch back to the game manually. |
| Active-window screenshots on native Wayland | `xdg-desktop-portal` with a desktop backend that offers Screenshot v3’s active-window target. Keep the game in front. | Launchme tries a full-screen capture. |
| Full-screen screenshots | **Wayland** — `grim`, a screenshot-capable desktop portal, `spectacle` or `gnome-screenshot`. **X11** — `maim`, `scrot` or the portal | Launchme can still capture a readable X11 or XWayland game window via `libX11`. |
| PDF manuals inside Launchme | Poppler’s `pdfinfo` and `pdftoppm` (often `poppler-utils`) | Manuals open in the desktop PDF viewer. |
| Articles and videos in the browser helper | GTK 4 and WebKitGTK 6.0 | Links open in the default browser. |
| Text-aware cover cropping | `tesseract` | Automatic crops skip text recognition. |
| Direct Steam Controller access | Controller udev rules (often `steam-devices`) | The system may deny access to the controller’s raw input device. |
| NVIDIA VRAM readings | NVML (`libnvidia-ml.so.1` from the NVIDIA driver) | Launchme uses the DRM statistics the driver provides and hides unavailable readings. |

### macOS (experimental)

The Mac build draws with Metal and runs Windows games in Wine (Soju), with launchme's own bridges to the stores.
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

## Building

Windows 10/11 x64, Visual Studio 2026 with the C++ workload, Git and network on the first configure.
The optional Windows OpenBNet helper requires Cargo and Rust 1.92 or newer.

```powershell
.\tools\build.ps1          # Release, runtime in build\vs
.\tools\build.ps1 -Test    # also runs every test
```

Installer: `tools\build-installer.ps1` (Inno Setup 6.6+). Code layout and conventions: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). macOS: [port notes](docs/macos-port.md).

**Linux** uses SDL3 and Impeller (Vulkan/OpenGL); limits are in the [port notes](docs/linux-port.md).

```sh
tools/linux/build-impeller.sh   # once
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/linux
./build/linux/launchme
```

## License

Copyright © 2026 uxandai. [GNU GPL v3 or later](LICENSE) (releases up to 0.3.2: MIT). Third-party notices ship in
`plugin-packages/licenses/` and `assets/companion-embeddings/`; studio logos from HVR88's
[Monochrome Gaming Logos](https://github.com/HVR88/Monochrome-Gaming-Logos), case fronts from Twicethedad's
[Game Cases](https://github.com/Twicethedad/Game-Cases) (MIT), 3D consoles from Open Console CAD (MIT) by way of
[Pixel Museum](https://github.com/LoZazaMastro/Pixel-Museum) and, CC BY 4.0, from SiulLunar (GameCube), wikiti (Game Boy Color), Pewter03
(PlayStation 3), zerescas (Dreamcast), Taohid Animation (PlayStation 5), dark_igorek (Amiga 500, Master System) and denisstephane (IBM PC) on Sketchfab, listed with their changes in the pack's `CREDITS.txt`. The recomp catalogue is
[RecompLauncher](https://recomplauncher.com)'s, by Ripalda ([elripalda](https://github.com/elripalda/RecompLauncher), GPL-3.0), with more ports from [recompiled-games-list](https://github.com/wangxiaoxiang5599/recompiled-games-list) by
wangxiaoxiang5599 (CC BY 4.0). Switch games are built with
[nxnative](https://github.com/seedds/nxnative) (MIT), listed by [nx-game-list](https://github.com/heyflorin/nx-game-list), with
pictures from [titledb](https://github.com/blawar/titledb). Deals come from the stores
themselves and from [CheapShark](https://www.cheapshark.com), [GamerPower](https://www.gamerpower.com) and
[FreeToGame](https://www.freetogame.com). Launchme is not affiliated with any store or console
vendor and does not bundle ROMs, BIOS files, emulators, or copyrighted console startup videos (bring your own).
Trademarks belong to their owners.
