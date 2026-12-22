# macOS port

Launchme builds natively for macOS from the same tree as the Windows and Linux builds. It takes the Linux
flavour of the launcher (`src/linux`, [linux-port.md](linux-port.md)) and replaces what macOS does its own way
(`src/mac`). **Experimental**: developed and tested on one Apple Silicon Mac (M1, macOS 14.3); macOS 15, 26 and 27 and Intel are untested.

## What differs from Linux

| Part | On macOS |
| --- | --- |
| Renderer | The same Direct2D surface on a Metal renderer of its own (`src/mac/render`), not Impeller. Images, text, blur and glass are drawn on the GPU; ordinary images use their own mipmaps when drawn small |
| Window, input | SDL3 (`src/linux/window`), built from its pinned release; Metal layers in `src/mac/window/gpu_mac.cpp` |
| Services | `src/mac/*.cpp`: audio volume (CoreAudio), power and battery (IOKit), processes, file watching, controllers' Bluetooth, screen capture, PDF pages |
| Temperatures | None: Apple publishes no interface for them |
| Web view | `launchme-browser`, a WKWebView in a program of its own (`src/mac/browser`) |
| Keys and tokens | AES-256-GCM; the key is in the login keychain for a build signed with a developer's certificate, else in a file only the user can read |
| Data folder | `LAUNCHME_CONFIG_DIR` overrides it, as everywhere |
| Applications | A game or emulator is picked and scanned as an `.app` (`src/platform/program_files.hpp`). Emulators and Prism Launcher are found in `/Applications` and their data in `~/Library/Application Support` |
| Shortcuts to a game | A small application with the game's icon (`src/platform/game_shortcuts.cpp`) |
| Start with the system | A login item in `~/Library/LaunchAgents` (`src/mac/login_item_mac.*`) |
| Removing files | The system's Trash with **Put Back** (`src/mac/trash_mac.mm`) |
| Drives | Every volume counts on its own, under its Finder name (`src/library/storage.*`) |
| Keyboard | Command works as Ctrl does elsewhere; ⌘Q, ⌘W, ⌘H, ⌘M and ⌘Tab stay the system's |
| Homebrew | Its folders are added to `PATH`: an application started from Finder does not get them |
| Settings links | **Sound** and **Bluetooth** open those panes of System Settings (`hostLink()` in `src/platform/launch.cpp`) |
| Steam sign-in for Aurelia | In a Terminal window |
| How games run | A link to AppleGamingWiki in the game's Wine page; ProtonDB rates Linux and is hidden |
| NFC cards | The system's PC/SC (`src/platform/nfc_reader_linux.cpp`). Not tried with a reader |
| Updates | The page of the new release is opened; the app is replaced by hand |
| Texts | Lines that name Windows, Proton or the tray are swapped in one place, `src/i18n/wording.hpp` |
| Frame rate | [Metal's own HUD](https://developer.apple.com/documentation/xcode/customizing-metal-performance-hud) measures it in the game, visibly or not, and writes it to the system log, which Launchme reads (`src/platform/game_hud.cpp`). It covers what Launchme starts itself, Windows games drawn by Apple's toolkit or DXMT included; not games the Steam client starts, and nothing drawn with OpenGL |
| Mods | An emulator's own ones. PC mods are not offered, see [recommended-mods.md](recommended-mods.md#systems) |

Suspending a game (Quick Resume) stops all its processes, and going back brings its window forward
(`src/mac/window_focus_mac.mm`). Guide on a pad can bring Launchme back from a game (Settings, Gaming and controllers).

Not on macOS: the overlay over other programs and its pop-ups (they stay in the Notification Center), GOG Galaxy's own
overlay, the DualSense Bluetooth bridge, a frame rate limit for anything but Windows games on DXMT, which [has its own](https://github.com/3Shain/dxmt/blob/main/dxmt.conf).

## Games

Mac games start as they are. A game's build is read from its files (`src/library/mac_build.*`): **Apple Silicon**
games get a mark on the tile, a filter in the library and a line in Details; Intel and Windows builds are named there.

Windows games run in Wine. The engine is [Soju](https://github.com/BCD1210/soju) (Wine with Apple's Game Porting
Toolkit and DXMT), installed from **Store → Launchers**; Launchme uses only its engine and prefixes. The stores stay on
Launchme's own bridges:

| Store | Bridge |
| --- | --- |
| Steam | [Aurelia](AURELIA.md); see below |
| Epic, GOG, Amazon | Legendary, comet and Nile, in their macOS builds |
| Battle.net | [OpenBNet](openbnet.md) (`launchme-openbnet`) |
| Xbox | [`launchme-xbox`](XBOX.md) |

A store's Mac build comes first and Windows is the fallback:

| Store | Mac build | Otherwise |
| --- | --- | --- |
| GOG | `.pkg` or `.dmg`, unpacked into the game's folder; nothing runs as administrator | The Windows installer in Wine |
| Epic | Legendary's `--platform Mac` | The Windows build in Wine |
| itch.io | The macOS upload | The Windows upload in Wine |
| Amazon, Battle.net, Xbox | None published | Always the Windows build in Wine |

**Settings → Library → Wine and Soju** starts with what this Mac still needs: the engine, Rosetta and Apple's toolkit. What
takes the owner's consent or password is a command to copy, never run by Launchme. Prefixes have a page each: the
version, size, games, Wine's own programs, Winetricks, a copy to try things on (it takes no room on APFS until it
changes), ending stuck processes and removal.

The official Windows launchers can be installed through Soju from the same page when a bridge is not enough.

[CrossOver](https://www.codeweavers.com/crossover) works as an engine too when it is installed: it is offered next to Soju
in a game's options, and its games run in a CrossOver bottle of their own.

Switch games built from your own copies are a separate thing: [nxnative.md](nxnative.md).

**Rosetta 2** runs the engine on Apple silicon, as Wine and Apple's toolkit are Intel programs. Upgrading to macOS 27
[used to remove it](https://www.macrumors.com/2026/10/26/macos-27-2-stops-removing-rosetta/) (fixed in 27.2); bring it
back with `softwareupdate --install-rosetta`. From macOS 28 Apple
[keeps it only for certain older games](https://support.apple.com/en-us/102527) and has not said that Wine is among them.
Launchme itself is native and does not use it, and an engine built for Apple silicon does not either: a Wine in
`/Applications` ("Wine Devel", "Wine Staging", "Wine Stable") is offered next to Soju in a game's options. Upstream Wine
is native since 11.23 but runs no x86 programs by itself yet; CodeWeavers has
[a preview that does](https://www.codeweavers.com/blog/mjohnson/2026/7/31/crossover-preview-the-right-to-bear-arm64-on-mac).
A game that would start through an Intel engine without Rosetta says so instead of failing silently.

### Windows games from Steam

**Settings → Aurelia → Windows games from Steam** offers the ways as cards: who each is for, what it gives and costs.

- **Steam in Wine** (default): a separate Windows Steam client in Wine, through Aurelia. The Mac's Steam is not touched.
- **[steamplay-mac](https://github.com/Drustburn/steamplay-mac)** (macOS 14+) and
  **[NotProton](https://github.com/NotProtonNot/NotProton)** (macOS 15+, needs CrossOver): community projects that switch
  Steam Play on inside the Mac client. They change `Steam.app` and replace Valve's signature, so a Steam update can undo
  them. Launchme only downloads the pinned release, checks its SHA-256 and opens it; installing is up to the user.

A way that needs a newer macOS is shown with that requirement.

### Graphics options

A Windows game's options have a Mac section (`src/model/launch_options_catalog.cpp`): the Direct3D layer (D3DMetal or
DXMT), MetalFX upscaling, ray tracing, Metal 4, the Metal HUD, synchronisation, AVX and high resolution. The Linux ones
(gamescope, Proton variables) are hidden. What a game does with them depends on the game and the engine.

## Building

Xcode's command line tools, CMake, Ninja and Homebrew's `icu4c openssl@3 curl sqlite libarchive ffmpeg fontconfig
freetype harfbuzz libpng jpeg-turbo webp`.

```sh
cmake -S . -B build-mac -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build-mac
ctest --test-dir build-mac --output-on-failure
tools/mac/make_app.py            # build-mac/app/Launchme.app; --zip also packs it for a release
```

The helpers are Rust programs: OpenBNet needs Rust 1.92 (built with the launcher when `cargo` is new enough), the Xbox
helper the version its `Cargo.toml` names (`cargo build --release --manifest-path helpers/xbox/Cargo.toml`). Both are
looked for next to the launcher.

`make_app.py` copies every library into the bundle and signs it ad hoc: it runs on the Mac that built it. Giving it to
others takes a Developer ID and notarisation, and Homebrew's FFmpeg is a GPL build. Without them the receiver has to let
the app through Gatekeeper: [the README](../README.md#macos-experimental) says how. `--zip` packs it under the name the
updater looks for (`launchme-<version>-macos-<arm64|x64>.zip`) and keeps the links and signatures inside.

`launcher_screens` draws the real screens without a window: `LAUNCHME_UI_CAPTURE_DIR=<folder> build-mac/launcher_screens
tour` (also `desktop`, `compat`, `downloads-dashboard`, `store-hub`, `theme`, `settings`, `home`, `aurelia`, `switch`) writes PNGs and checks each one's state.
