# Linux port

Launchme runs natively on Linux. It is not a Wine build: the same sources build for both systems, with
Windows code kept behind `#ifdef _WIN32` or in per-platform files. The Windows build is unchanged in
behaviour and is built from the same tree.

**Highly experimental (WIP).** Since 0.4.0 the real launcher (TV mode and the desktop window) runs on Linux, but
it has been tested far less than on Windows: expect bugs and missing pieces.

## Status

| Part | State |
| --- | --- |
| Build (`cmake/Linux.cmake`) | CMake + Ninja, GCC or Clang, C++20 without GNU extensions |
| Shared core (`launchme_core`) | Every shared source builds on Linux or has a Linux counterpart |
| Platform services | Audio (SDL3), decoding and trailers (FFmpeg), system volume (PulseAudio/PipeWire), controllers (SDL3, hidraw, BlueZ), processes (`/proc`, signals), power (logind), sensors (hwmon), memory, Discord, Steam downloads |
| Stores | Steam (native, Flatpak, Snap), Heroic (Epic and GOG, launched through its legendary/gogdl backends with the game's Wine/Proton settings), Lutris, Prism Launcher/PolyMC/MultiMC, Amazon Games (Nile), Xbox (the `launchme-xbox` helper), Aurelia, [OpenBNet](openbnet.md) for Battle.net games; store launchers (Battle.net, EA app, Epic, Ubisoft, Rockstar, GOG Galaxy) installed into a prefix of their own |
| Launcher window | The full launcher (`cmake/LinuxApp.cmake`): the Win32 surface the shared code calls is implemented on SDL3 (`src/linux/window`, `src/linux/win32`) |
| Renderer | Direct2D, DirectWrite and WIC on Impeller (`src/linux/gfx`, kernel in `src/linux/impeller`): GPU through Vulkan, else OpenGL; fonts through Fontconfig and Impeller's typography; no CPU renderer |
| Store installs | The native Linux build first (GOG `.sh`, itch.io), unpacked into the game's folder without running its installer; without one, the Windows build in its own prefix |
| Windows games | umu-launcher, Proton or Wine with a prefix manager and per-game options (Settings → Library → Proton i Wine, [LINUX_WINE.md](LINUX_WINE.md)) |
| Web view | `launchme-browser` helper on GTK 4 + WebKitGTK 6.0 when present, else the user's browser |
| Plugins | HowLongToBeat and Achievements ship as `linux-x64` packages (`.so`) in the build and AppImage |
| Packaging | An AppImage (`tools/linux/make-appimage.sh`), published with each release and used by the updater |
| Tests | CTest suites in `cmake/Linux.cmake` and `cmake/linux/*.cmake`. The optional `webkit_browser_lifecycle` needs a display with EGL |

The renderer, its SDK build and verification: [IMPELLER.md](IMPELLER.md).

## Playing on Linux

The [optional tools table](../README.md#optional-linux-tools) lists the programs used by the AppImage.
TV mode has the CRT filter on Vulkan and OpenGL, including the phosphor trail. Artwork supports the first
frame of GIFs, standard TIFFs, ICO files with PNG or uncompressed DIB entries and RLE4/RLE8 bitmaps.

## Building on Linux

Packages (Arch names): `cmake ninja gcc pkgconf icu openssl libsecret curl sdl3 ffmpeg libpulse libpng
libjpeg-turbo libwebp expat sqlite systemd-libs glib2 libarchive fontconfig freetype2 harfbuzz`, and `git python
clang` to build the Impeller SDK. Optional: `gtk4 webkitgtk-6.0 libsoup3 libx11` (the browser helper), `cargo protobuf` (the
Xbox helper, `tools/build-xbox-helper.sh`), at run time `tesseract` (text-aware cover crops) and `steam-devices`
(udev rules for the Steam Controller's hidraw access).

```sh
tools/linux/build-impeller.sh                  # once: the Impeller SDK into ~/launchme-impeller; CMake: LAUNCHME_IMPELLER_DIR
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux
ctest --test-dir build/linux --output-on-failure
./build/linux/launchme
# Optional AppImage packaging requires Rust 1.92+, Cargo, GTK 4 and WebKitGTK 6.0 development files.
cmake --build build/linux --target launchme_openbnet
LM_SRC="$PWD" bash tools/linux/make-appimage.sh "$PWD/build/linux" "$PWD/out"
```

The data folder is `$XDG_DATA_HOME/launchme` (normally `~/.local/share/launchme`); `LAUNCHME_CONFIG_DIR`
still overrides it.

### Steam Flatpak

When both clients are installed, native Steam has priority. To select the Flatpak library explicitly,
set `STEAM_DIR` to the directory containing its `steamapps`, for example
`~/.var/app/com.valvesoftware.Steam/.local/share/Steam` or `~/.var/app/com.valvesoftware.Steam/data/Steam`.
Launchme uses the Flatpak registry and sends links and launch options through
`flatpak run com.valvesoftware.Steam`. A Steam installation inside the sandbox still needs access
to the drive containing the game.

### From Windows through WSL

`tools/linux/wsl-sync.sh` mirrors the Windows checkout into the WSL file system (`~/lm/src`, fast builds),
`wsl-build.sh` configures and builds there (`-k 0`, then prints the distinct errors), and `wsl-run.sh` starts the
built launcher with a throwaway data folder on a private Xvfb display. The scripts name the checkout's Windows
path in their first lines; adjust it for another machine.

## Conventions for portable code

- **Wide strings.** `wchar_t` is UTF-16 on Windows and UTF-32 on Linux. Convert only through
  `platform/text_encoding.hpp`; never assume surrogate pairs or a 2-byte `wchar_t`.
- **Paths.** Use `path.wstring()`, not `path.native()` (on Linux `native()` is a narrow `std::string`).
  Pass `std::filesystem::path` to `std::ifstream`/`std::ofstream`, never a `std::wstring`.
- **Text comparison, case and normalization.** `platform/unicode_text.hpp`: NLS on Windows, ICU elsewhere
  (`compareNatural`, `equalIgnoreCase`, `lower`, `decompose`, `isLetterOrDigit`, `isMark`, …). Replaces
  `CompareStringEx`, `CompareStringOrdinal`, `LCMapStringEx`, `NormalizeString`, `FoldStringW`,
  `GetStringTypeW`, `IsCharAlphaNumericW` and `_wcsicmp`.
- **Process and environment.** `platform/system.hpp`: `environment()`, `processId()`, `executablePath()`,
  `randomBytes()`, `localTime()`.
- **Files.** `platform/atomic_file.hpp`: atomic writes, `replace()` (instead of `MoveFileExW`) and
  `ExclusiveLock` (instead of an unshared `CreateFileW`).
- **Encrypted files.** `platform/protected_file.hpp`: DPAPI on Windows. On Linux, AES-256-GCM with a random
  key kept in the desktop keyring (Secret Service, via libsecret), or in a `0600` `protected.key` in the data
  folder when no keyring answers. Files are not portable between systems (the same as DPAPI files between
  accounts).
- **Crash reports.** `platform/diagnostics.hpp`: minidumps on Windows; on Linux a signal handler writes
  `crashes/launchme-<time>.txt` with the signal and a backtrace.
- **MSVC CRT extensions** (`localtime_s`, `swprintf_s`, `_wtoi`, …) and a few Win32 helpers that have an
  exact POSIX equivalent (`SecureZeroMemory`, `GetTickCount64`, `Sleep`) come from
  `platform/crt_compat.hpp`, which the Linux build force-includes. Anything with platform behaviour gets a
  real port, not a shim. Note that in `swprintf` on Linux `%s` takes a narrow string; use `%ls` for
  `wchar_t*`. MSVC accepts `%ls` too.
- **Windows headers** in shared files are wrapped in `#ifdef _WIN32`.
- **Tests** may use `GetCurrentProcessId`, `GetEnvironmentVariableW` and similar through
  `tests/linux_compat/Windows.h`, a stand-in that is on the include path of test targets only.

## Known gaps

- Removed files go to the Trash of the drive they are on; where a drive allows none, the files stay and the launcher says so.
- Amazon publishes Windows builds only.
- Suspending a game (Quick Resume) stops all its processes with SIGSTOP. Going back raises its window through the window
  manager (`src/platform/window_focus_linux.cpp`): X11 and XWayland, so Proton's games too. A native Wayland window cannot
  be raised through this X11 path. Switch to it yourself if the desktop keeps Launchme in front. Stopping and
  resuming the processes (SIGSTOP and SIGCONT) works independently of the display server.
- The switcher reports RAM from PSS (RSS if unavailable) and dedicated VRAM where the driver exposes
  DRM client statistics or NVIDIA graphics process data. Missing readings stay hidden. The low-VRAM warning
  skips DRM pools up to 4 GiB to avoid false alarms on integrated GPUs. This also excludes small discrete DRM cards.
- The frame rate comes from [MangoHud](https://github.com/flightlessmango/MangoHud) (`src/platform/game_hud.cpp`): Launchme starts
  the game with it and reads the log it writes. Without MangoHud there is no reading, and a game started by the
  Steam client is not measured. The frame limit is MangoHud's too, with its two methods: *early* keeps the frame
  times even, *late* the input lag low. Custom CPU and GPU load rows work independently.
  MangoHud displays temperatures only alongside load, so disabling a load row also hides its temperature.
- Screenshots use the largest visible X11 or XWayland window belonging to the game. Window detection
  uses the window manager's client list or the root window's direct children. The game must report its process ID.
  On Wayland, when no such window can be read, Launchme asks for the active window if the
  [Screenshot portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.Screenshot.html)
  advertises that target (v3). Keep the game in front, as the portal cannot select by process ID.
  Older portals and desktops without this target retain the usual full-screen capture.
- Heroic: Amazon and sideloaded games; Lutris: games without a store; Heroic's AppImage hides its
  backends (games then launch through `heroic://`).
- Manuals (PDF) open inside Launchme with Poppler's programs (`poppler-utils`), else in the desktop's viewer.
- Flatpak Steam: automatic client process identification and library sync across sandbox namespaces
  remain experimental. Avoid running the native and Flatpak clients at the same time.
- Updates: only as an AppImage (`launchme-<version>-x86_64.AppImage` release asset with a SHA-256).
- Guide opens in Launchme’s own window on Linux. Opening it does not pause a game automatically.
  Use Quick Resume to suspend a game explicitly. MangoHud draws statistics as the game presents frames,
  or via MangoApp in gamescope. An interactive Guide must stay responsive even while the game is stopped.
- Flatpak and AppStream packaging are still open.
