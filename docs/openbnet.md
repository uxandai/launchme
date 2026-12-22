# OpenBNet in Launchme

Open **Settings → PC platforms → Battle.net** and turn on **Use OpenBNet**. The switch is off by default. The project button under **More options** opens [GloriousEggroll/openbnet](https://github.com/GloriousEggroll/openbnet). Launchme keeps the official client action available. Turning the switch off returns game launches to the usual Battle.net sources. Use the separate sign-out action to remove a linked account.

Launchme checks active product identifiers in local `.build.info` files. It keeps existing Battle.net identities for history and visibility overrides. Classic and Classic Era have separate identities. Enabling the switch does not sign in or download games.

## Windows

### Account and library

1. Turn on **Use OpenBNet**. Choose **Battle.net account → Sign in** and complete the official Battle.net sign-in in the WebView2 window.
2. Launchme reads game accounts, classic game names and eligible purchase titles from the account site, then closes the window. **Battle.net library** opens the merged library. The usual filters and hidden-game rules still apply. The linked profile shows the BattleTag when available and the last sync time.
3. Choose **Refresh** to sync again. If the session expired, sign in again. An error on the main game list leaves the last successful snapshot available. Some classic games, purchases, localized titles and shared product IDs may not map to a known game.
4. **More options → Sign out of OpenBNet** clears this local WebView2 profile and removes the synced library. The official client, other browsers and installed games keep their own state.

The official page handles the password and authentication challenges. Its isolated WebView2 profile manages the browser session. Launchme stores the filtered library and account label using its protected store import format. The native helper receives a product code, installation directory and optional language. It never needs a browser session. Web sign-in does not automatically sign a game in. Manual import remains available with OpenBNet disabled after sign-out.

### Installing from the library

Open a supported account game, choose **Install**, check the folder, then confirm **Download and install**. The Windows helper obtains the publisher's public build manifests and content via OpenBNet. It does not grant game licenses or sign in to a game. Unmapped titles and installations already being managed by Agent keep the official client action.

By default, each game has a separate `OpenBNet-<product>` folder under the user's Games folder. Selecting a parent in **More options** changes the default. Selecting an individual existing game folder there only affects discovery. Choose another parent in the install dialog to override the default for one game. The initial text and audio locale follows Launchme with a fallback selected from the game's supported locales. The initial CDN region is EU for Polish, German, French and Spanish and US otherwise.

The shared installer queue and **Downloads** screen show progress. **Pause** retains files. Reopen the title or its Downloads row to resume, including after restarting Launchme. Each managed destination is recorded under `installed/openbnet` in the user configuration folder. The sign-out action keeps local installs. The regular PC update check offers **Update** when the public build changes. **Uninstall** asks for confirmation and uses OpenBNet's product-specific file list. This requires a working connection. An unmanaged, nonempty folder is never adopted for an installation.

### Early play on Windows and macOS (experimental)

[Upstream issue 10](https://github.com/GloriousEggroll/openbnet/issues/10) describes the desired behavior. This fork tries early play for WoW retail, Forever, Classic, Classic Era, Diablo III and Diablo IV builds with eligible lower-priority content. The Windows library lists WoW: Forever separately for linked OpenBNet accounts, including previously synced accounts. It uses product wowf and does not increase the count of games found on the account site. [Blizzard requires a WoW subscription or game time](https://news.blizzard.com/en-us/article/24315643/return-to-azeroth-in-world-of-warcraft-forever). This is a conservative two-stage download. A game may still need a working network connection and in-game login.

* All plain files, the startup tables, priority 0 and 1 objects, and objects of unknown or large size must be in place. The helper flushes the archive, activates the build and checks for the executable. Only then can it publish **Ready to play**. The installer offers **Play** directly in the progress dialog. Returning to Downloads keeps **Pause** accessible. No percentage threshold is used.
* Remaining eligible priority 2 objects are downloaded into a separate temporary cache. This needs extra space. The helper limits the buffer to the available space and falls back to full installation if nothing can be deferred. A paused game can remain playable. Use **Downloads** to resume it.
* The game and final merge share a lock. Once the remaining content is buffered, closing the game allows the installer to reopen the archives, skip objects already present, copy the verified remainder and write the completion record. Only a finished job with an active manifest counts as **Fully installed**. Streaming individual assets on demand inside a running game depends on the game itself.
* The synthetic installer test holds the play lock, verifies that the remaining content stays outside live game data, pauses and resumes without re-downloading. This does not verify a specific live Blizzard game build.

### Local games

Open **Game properties → Launching** on desktop or TV to see the installation directory. Each path opens its own folder. A playable partial installation also shows the executable as soon as it is present. For StarCraft II, the launch file is Blizzard’s switcher. A separate detected executable points to the game under `Versions` when the background scan finds it.

For managed Windows installs the helper records the product’s relative executable path in `.launchme-executable`. Older installations and imported copies use known product paths checked against the local folder. These paths are for display only. Launching still resolves the product configuration independently.

The installer and ZIP include `launchme-openbnet.exe` next to Launchme. Launchme checks the paths from Battle.net Agent. You can also select an individual installation or a parent directory with games one level below it. Select the individual folder to resolve duplicate copies. Active or incomplete Agent installs keep their existing launch flow.

The Windows port is a native game runner. It checks the product against the manifest, reads public product metadata from Battle.net via openbnet-core and starts the configured game executable inside the installation directory. It waits for the game process to finish. A working connection and a game supporting direct launch are required. Sign in inside the game when supported. Use the official client for games that require it and for installations it manages. Launchme handles the account UI. The Windows runner does not provide social features or a shop.

Build with a recent MSVC toolchain and Rust 1.92 or newer. CMake detects Rust by default. Release builds explicitly enable the helper.

```powershell
cmake -S . -B build/temp/vs -DLAUNCHME_OPENBNET=ON
cmake --build build/temp/vs --config Release --target launchme
cargo test --locked --release --manifest-path build/temp/vs/openbnet-src/runner/Cargo.toml --target-dir build/temp/vs/openbnet-target
```

The runner source, lockfile, preparation script and Windows patch live in `helpers/openbnet`. CMake verifies the upstream archive digest and applies the patch to an isolated build tree before invoking Cargo. Building the Windows helper needs Git. The Runtime install includes the executable and upstream COPYING and NOTICE under `licenses/openbnet`.

## Linux

The AppImage carries the upstream client and sign-in helper in `usr/bin/openbnet/bin`. **OpenBNet client** opens the client to manage games and updates. Launchme reads the product-to-directory mapping from `$XDG_CONFIG_HOME/openbnet/settings.json` (normally under `~/.config`) and delegates play to `openbattlenet --play PRODUCT`. The client manages its own runtime, including umu and Proton. Its sign-in window uses GTK 4 and WebKitGTK 6.0 from the host. A packaged installation needs no Rust toolchain.

Build the Linux helper before packaging. The build host needs Cargo, Rust 1.92+, a C compiler, pkg-config, GTK 4 and WebKitGTK 6.0 development packages, curl and tar.

```sh
cmake --build build/linux --target launchme_openbnet
LM_SRC="$PWD" bash tools/linux/make-appimage.sh "$PWD/build/linux" "$PWD/build/appimage-check"
```

For development builds, lookup checks the adjacent bundle, then `$XDG_DATA_HOME/launchme/openbnet/bin` (normally under `~/.local/share`), then PATH. If none is available, the optional build action uses the same pinned source and writes a local build.log in the managed directory.

## macOS

Experimental. `launchme-openbnet` is the same runner as on Windows, built from the same source with `macos.patch` on top. It signs in, installs and updates; the game itself starts in the Wine engine Launchme uses on macOS ([macos-port.md](macos-port.md)). It is built with the launcher when Cargo and Rust 1.92 or newer are found, and looked for next to it.

## Updating the dependency

Both builds use [revision 67596dc](https://github.com/GloriousEggroll/openbnet/tree/67596dc528fe8db40d4c9d149dd2d5a21dbc2d64) under GPL-3.0-or-later. Update the archive revision and SHA-256 in both `helpers/openbnet/prepare.cmake` and `tools/linux/install-openbnet.sh`. Rebase the Windows patch and refresh the runner lockfile. Check the product IDs and CLI against upstream, refresh notices, run the offline tests and verify both packages. The Linux bundle includes the upstream notices, umu license and revision.
