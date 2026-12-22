# Recomps

**Stores → Recomps** lists PC ports made by recompiling or decompiling console games.

The catalogue is [RecompLauncher](https://recomplauncher.com)'s, kept by Ripalda
([elripalda](https://github.com/elripalda/RecompLauncher), GPL-3.0). launchme reads its public
`pc-catalog.json`, refreshes it in the background and keeps the last copy for offline use. The ports belong to
their own authors, who are named on every game's page.

## Installing

1. Open a game and choose **Install**.
2. Drop your own disc or cartridge image on the window, or pick it. Where the catalogue describes the expected
   file, launchme checks that it is this game and release.
3. Choose **Next**. launchme downloads the port, compares its SHA-256 with the catalogue when one is given,
   unpacks it, places your files and adds the game to the library.

On a Mac the native macOS build of a port is used when there is one, else its Windows build in Wine.

Ports without a setup description are downloaded and unpacked; their author's own steps are shown at the end.
A port offered only as a setup program is started only when you choose to.

launchme includes no game data. You need your own copy of the game.

## Where things are

- Games: `Games/Recomps` in your user folder. Change it on the installer's file step.
- The list of installed ports, the catalogue copy and save backups: `recomps` in launchme's configuration folder.
- Uninstalling deletes the port's folder after copying the saves its setup description declares. Your disc image
  is not touched unless you put it inside that folder.

## Code

| Part | Files |
|---|---|
| Catalogue, search, filters | `src/library/recomp_catalog.*` |
| Disc and cartridge recognition | `src/library/recomp_media.*` |
| Setup descriptions, file checks | `src/library/recomp_manifest.*` |
| Download, unpack, update, uninstall | `src/library/recomp_install.*` |
| Tab, screen and queue | `src/app/recomps.cpp`, `src/app/recomps_state.hpp` |
| Geometry and drawing | `src/ui/recomps_view.hpp`, `src/ui/recomps_renderer.cpp` |

Tests: `recomps_tests` (offline).
