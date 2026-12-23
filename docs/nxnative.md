# Switch games on a Mac (nxnative)

**Stores → Switch** (macOS only) turns your own copy of a Switch or Switch 2 game into a Mac application with
[nxnative](https://github.com/seedds/nxnative) (MIT). The game's code runs directly on Apple silicon; it is not an
emulator.

launchme includes no games and no keys and links to none. You need a dump of a game you own and the `prod.keys` of your
own console.

## What a Mac needs

Apple silicon, macOS 26.6 or newer, Xcode 27 or newer and [Homebrew](https://brew.sh). The wizard says which of these is
missing. The other tools (`xcodegen`, `zstd`, `glslang`, Python, Apple's Metal toolchain) are installed by the first
build. The list can be browsed on any Mac.

## The list

725 games when this was written, from [nx-game-list](https://heyflorin.github.io/nx-game-list/), sorted by how well they run:
works on a Mac, works partly, not confirmed by anyone yet, does not run yet. A game's page has the recommended update,
players' notes and open problems. Pictures come from [titledb](https://github.com/blawar/titledb), whose 90 MB file is
fetched when the tab is first opened and then once a month; only the part the list needs is kept.

**Choose the folder with your games** marks the ones you have. Only file names, folder names and the table of files in an
`.nsp` are read.

## Building

1. Open a game and choose **Build from your own copy**.
2. Give the game (`.nsp`, `.xci`, `.nsz`, `.xcz`, a folder; `.nup` or an unpacked dump for Switch 2), optionally its
   update and add-ons, and `prod.keys`. `~/.switch/prod.keys` is filled in when it exists.
3. Choose **Build the game**. The first build usually takes 30 to 60 minutes, twice the game's size and 10 GB.

The build runs in the background, one at a time. An interrupted or failed one continues where it stopped. The finished
game is added to the library. Your files are only linked to, never copied or changed.

**Game settings** shows the settings nxnative offers for that game (frame rate, resolution, docked or handheld, controls)
on a card for the controller. They are the same choices its own settings window keeps.

Hold Home for two seconds to leave a game. Saves are in `~/Library/Application Support/nxnative/<title ID>/save` and stay
after uninstalling. launchme's save backups cover them like any other game's: copies can be
made, listed and put back.

## Other launchers

Games built by [NX Play](https://github.com/varyform/nx-native-wrapper) or by hand are found in `/Applications`,
`~/Applications` and `~/Games`. launchme starts them and never changes them. NX Play itself is in **Stores → Launchers**;
it also does mods, cheats and iPhone installs, which launchme does not.

## Limits

- No build has been made with launchme on a real Mac that meets the requirements yet: development happened on macOS 14.3.
  The steps are covered by tests with a fake engine.
- nxnative publishes several versions a day. launchme takes the newest when you build and does not suggest a rebuild for
  each one.

## Code

| Part | Files |
|---|---|
| List, pictures, the player's files, settings, found games | `src/library/nxnative.*` |
| What this Mac has, the build | `src/library/nxnative_build.cpp` |
| Tab, game page, settings card | `src/app/nxnative.cpp` |
| Queue and screen | shared with [Recomps](recomps.md) |

Tests: `recomps_tests` (offline), `launcher_screens switch` (macOS).
