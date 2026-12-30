# Use cases

What a player can do in Launchme, where, which code answers and what checks it. It is the map for an audit: walk the
rows of an area after changing it, on each system it runs on. New behaviour gets its row here.

**Where**: TV = the full-screen mode for a pad, D = the desktop window. Paths name the English interface.
**Checked by**: names in `code` are cases of `launcher_screens` (`build/launcher_screens <case>`, real screens without a
window), `*_tests` are CTest programs, *by hand* has no automatic check.
**Result** of the audit of December 2026: ✓ works as described; **fixed**: it did not, and what was wrong; *limit*: a known
gap that stays, with the reason. Accounts, purchases and real store downloads are not part of the automatic checks.

## Start and finding one's way

| ID | Use case | Where | Code | Checked by | Result |
| --- | --- | --- | --- | --- | --- |
| UC-001 | First start: a short tour, then platforms, a ROM folder, a game from disk, service keys | TV | `src/app/tour.cpp` | `tour` | **fixed**: macOS shows "Windows games on a Mac" instead of a Linux step |
| UC-002 | First start in the window: the "Getting started" card with its steps | D | `src/app/getting_started.cpp` | `ux-076` | ✓ |
| UC-003 | Run either introduction again (Settings → System and storage → Help and information) | TV, D | `src/app/settings_rows.cpp` | `system` | **added** |
| UC-004 | Switch between TV mode and the window | TV, D | `src/app/desktop_window.cpp` | `desktop` | ✓ |
| UC-005 | Move with a pad, keyboard, mouse or the pad's cursor | TV, D | `src/app/input.cpp`, `src/app/pad_cursor.cpp` | `main`, `pad-cursor` | **fixed**: Command works as Ctrl on macOS, and the system's own ⌘Q, ⌘W, ⌘H, ⌘M and ⌘Tab stay the system's |
| UC-153 | Type with the pad: A types, X erases (held: goes on), Y a space, L3 shift, LB/RB the caret, Start done, B hides the keyboard | TV | `src/app/keyboard.cpp`, `src/ui/onscreen_keyboard.hpp` | `keyboard` | **changed**: B erased and X hid it; the keys now show their pad buttons, and the panel stays clear of the hints |
| UC-006 | Hear where the focus is: rows, sub-sections, the end of a list, fast scrolling | TV, D | `src/platform/navigation_sound.hpp` | navigation_sound_tests | **added** |
| UC-007 | Start with the system, minimised or in the tray | TV, D | `src/app/launcher.cpp`, `src/mac/login_item_mac.cpp` | process_linux_tests | **fixed**: macOS wrote a Linux autostart file nothing reads; now a login item |
| UC-008 | Update Launchme | TV, D | `src/app/updates.cpp`, `src/platform/updater.cpp` | `updates`, updater_tests | **fixed**: macOS looked for an AppImage; now it finds the `.zip` and opens its page. *Limit*: it is replaced by hand, the app is not notarised |
| UC-009 | A second start brings the running launcher to the front, or passes it a command | D | `src/main.cpp`, `src/app/jump_list.cpp` | by hand | ✓ |
| UC-010 | Turn off, restart or sleep the computer; close Launchme | TV, D | `src/app/hud_menu.cpp` | `power`, `exit-animation` | ✓ |
| UC-165 | Choose what stands at the top of the home screen: categories, the launcher's own tabs, or nothing | TV | `src/app/main_tabs.cpp` | `main-tabs` | **added**. *Limit*: XMB, Snitch and Glassy keep their own menus |
| UC-166 | Open a console or a store in its own row on the home screen and come back to its tile | TV | `src/app/home_inside.cpp` | `home-inside` | **added**, off as it comes |
| UC-167 | See the battery and the Wi-Fi on a handheld | TV | `src/app/device_status.cpp` | `home-inside` | **added**; each can be hidden |
| UC-168 | Find settings across all available categories and jump to a specific Interface control and return to the same results | TV, D | `src/app/settings_search.cpp` | `theme-studio` | Search respects profile permissions |
| UC-171 | A home with recent games on top, tiles of the places under them and a blade for platforms, collections, friends, the profile and settings on both sides of it (Blades); Back closes one blade at a time | TV | `src/app/hub.cpp`, `src/app/places.cpp`, `src/ui/hub_renderer.cpp` | `blades` | **added** |
| UC-172 | Have everything of the bottom bar in one side panel, its icons on the side you like, and go between running games by their cards | TV | `src/app/side_panel.cpp`, `src/ui/side_panel.hpp` | `interface` | **added**, off as it comes |
| UC-173 | Find a game, collection, place, setting or friend in one search, also by tag, studio, series or a title typed with mistakes, and act on it: play, details, collection, favourites; as a list or as large covers | TV, D | `src/app/finder.cpp`, `src/app/smart_search.cpp`, `src/library/title_finder.hpp`, `src/app/desktop_quick.cpp` | `interface`, `tv-shots` | **added** |
| UC-177 | Go through the library by one list on the left: recent, collections, stores, consoles (Catalogue) | TV | `src/app/library_catalog.cpp`, `src/ui/catalog_renderer.cpp` | `new-views` | **added** |
| UC-174 | Open a game's details as a card over the home | TV | `src/app/details_media.cpp`, `src/ui/details_modal_renderer.cpp` | `interface` | **added**, off as it comes |
| UC-175 | Settings with their categories as tiles on top; a tint over the glass | TV | `src/ui/settings_top_renderer.cpp`, `src/ui/glass_renderer.cpp` | `interface`, user_settings_tests | **added**, off as it comes |

## Library

| ID | Use case | Where | Code | Checked by | Result |
| --- | --- | --- | --- | --- | --- |
| UC-020 | See every store's games together, one tile per game, choose its version | TV, D | `src/app/versions.cpp` | `version-merge` | ✓ |
| UC-021 | Browse, sort, filter and search; change the view | TV, D | `src/app/library_view.cpp` | `library-views`, `ui-refresh` | ✓ |
| UC-022 | Tell native Apple silicon games from Intel and Windows ones, and filter by it | TV, D | `src/app/mac_builds.cpp`, `src/library/mac_build.cpp` | mac_build_tests | **added** (macOS) |
| UC-023 | Collections: own, smart and Steam's; arrange, hide, pictures | TV, D | `src/app/collections.cpp`, `src/app/smart_collections.cpp` | `organization`, `collection-band` | ✓ |
| UC-024 | Arrange the home screen and the platform tiles | TV, D | `src/app/home_rows.cpp` | `home-options`, `studio-tiles` | ✓ |
| UC-025 | Hide, exclude or lock a game, and bring it back | TV, D | `src/app/tile_options.cpp` | `excluded-games`, `private-games` | ✓ |
| UC-026 | Add a game by its file, folder or installer | TV, D | `src/app/add_game.cpp`, `src/app/my_games.cpp` | `custom-games`, `manual-games` | **fixed**: off Windows only `.exe` could be picked; a Mac `.app` is one file, Linux programs are listed by what they are |
| UC-027 | Watch folders of DRM-free games | TV, D | `src/app/drm_free.cpp` | `drm-free`, drm_free_tests | **fixed**: `.app` bundles were scanned as folders |
| UC-028 | Import from Heroic, Lutris, Prism Launcher, Playnite | TV, D | `src/library/heroic.cpp`, `src/library/multimc.cpp` | linux_stores_tests | **fixed**: Prism Launcher was not found on macOS |
| UC-029 | Remove a game's files from Settings → Storage | TV, D | `src/library/storage.cpp`, `src/app/storage.cpp` | process_linux_tests | **fixed**: the folder of a game added by its file could be the user's home, a folder of many games or another game's; it now goes only when it is that game's alone, and the question names it. macOS uses its own Trash with "Put Back"; Linux uses the drive's Trash instead of copying to the home disk |
| UC-030 | See sizes and free space per drive | TV, D | `src/library/storage.cpp` | process_linux_tests, `downloads-dashboard` | **fixed**: off Windows every drive counted as the system disk |

## Getting games

| ID | Use case | Where | Code | Checked by | Result |
| --- | --- | --- | --- | --- | --- |
| UC-040 | Connect GOG, Epic, Amazon, Xbox, itch.io, Battle.net and see the games owned | TV, D | `src/app/platform_settings.cpp` | `epic`, `amazon`, `xbox`, `settings-pc` | ✓ screens; sign-ins are checked by hand |
| UC-041 | Install from GOG: the native build first, Windows' in Wine otherwise | TV, D | `src/app/gog_install.cpp`, `src/store/gog_install_native.cpp` | gog_install_tests, `store-updates` | **fixed**: off Windows nothing could be installed. *Limit*: the unpacked `.pkg` and `.sh` layouts are tested on made-up packages |
| UC-042 | Install from Epic (Legendary), Mac build first | TV, D | `src/app/epic.cpp`, `src/store/epic_legendary.cpp` | epic_tests, `epic` | **fixed**: the start through Wine, and an endless check for updates |
| UC-043 | Install from Amazon (Nile) | TV, D | `src/app/amazon.cpp` | amazon_tests, `amazon` | ✓ Windows builds only: Amazon has no others |
| UC-044 | Install from itch.io, the upload for this system first | TV, D | `src/app/itch.cpp`, `src/store/itch_install.cpp` | itch_tests, unpack_tests | **added**: updates in place |
| UC-045 | Install from Xbox / Game Pass with the helper | TV, D | `src/app/xbox.cpp`, `src/store/xbox_account.cpp` | xbox_account_tests, `xbox`, `xbox-gamepass` | **fixed**: the install button led to Microsoft's store app off Windows |
| UC-046 | Install a Battle.net game with OpenBNet | TV, D | `src/app/openbnet_install.cpp` | battlenet_tests, `battlenet` | ✓ |
| UC-047 | Install a Steam game with Steam or Aurelia; pick the drive | TV, D | `src/app/steam_install.cpp`, `src/app/aurelia.cpp` | aurelia_tests, `aurelia` | **fixed**: on macOS the Steam sign-in had no terminal to open |
| UC-191 | See a Steam installation on the same screen as GOG's and Epic's: sizes before it, steps and percentage during it, Play at the end; come back to it from the game or Downloads | TV, D | `src/app/steam_install.cpp`, `src/app/aurelia_ui.cpp`, `src/ui/install_card.hpp` | `launch-animation`, `main`, `aurelia`, game_index_tests | **added**. *Limit*: pausing and cancelling stay in Steam (with Aurelia: pause and resume on the card, cancel in its panel); sizes only of games Steam has looked up |
| UC-158 | Run games that need Steam without its client (aureliaworks) | TV, D (Linux, macOS) | `src/app/aurelia_ui.cpp`, `src/store/aurelia.cpp` | aurelia_tests | **added**, experimental; not tried with a real account |
| UC-048 | Follow, pause, order and stop every download and installation in one place | TV, D | `src/app/downloads.cpp`, `src/ui/downloads_renderer.cpp` | `downloads-dashboard`, `recomps` | **redesigned** |
| UC-049 | Queue several installations and leave the screen | TV, D | `src/app/install_queue.cpp` | `store-updates` | ✓ |
| UC-050 | Update one game or all of them | TV, D | `src/app/store_updates.cpp` | `store-updates`, store_updates_tests | ✓ |
| UC-051 | Uninstall | TV, D | `src/app/pc_platforms.cpp` | `uninstall` | **fixed**: a failed uninstaller of an Xbox game said nothing |
| UC-052 | Find deals and free games, filter and open the shop | TV, D | `src/app/store_hub.cpp`, `src/net/promos.cpp` | `store-hub`, store_hub_tests | **redesigned** |
| UC-053 | Install or remove a store's launcher or an emulator | TV, D | `src/store/launchers.cpp`, `src/store/launcher_install.cpp` | `store-hub`, store_hub_tests | **redesigned**; macOS through Homebrew, or Soju for Windows' ones |

## Recomps and Switch games

| ID | Use case | Where | Code | Checked by | Result |
| --- | --- | --- | --- | --- | --- |
| UC-060 | Browse and search the catalogue of ports, compare a game's ports | TV, D | `src/app/recomps.cpp` | `recomps`, recomps_tests | **added** |
| UC-061 | Install a port: give the disc or cartridge (drop or pick), choose options, wait, play | TV, D | `src/library/recomp_install.cpp`, `src/ui/recomps_renderer.cpp` | `recomps`, recomps_tests | **added**; save folders on macOS are Application Support |
| UC-062 | Let it install in the background and find it in Downloads | TV, D | `src/app/downloads.cpp` | `recomps` | **added** |
| UC-063 | Update a port, change its files, uninstall it with its saves kept | TV, D | `src/library/recomp_install.cpp` | recomps_tests | **added** |
| UC-064 | Switch on macOS: see what runs, and which of the listed games one has | TV, D | `src/app/nxnative.cpp` | `switch`, recomps_tests | **added** |
| UC-065 | Build a Switch game from one's own copy and keys | TV, D | `src/library/nxnative_build.cpp` | `switch` with a stand-in engine | *Limit*: a real build takes macOS 26.6 and Xcode 27 and has not been run |
| UC-066 | Change a built game's settings with the pad | TV, D | `src/app/nxnative.cpp` | `switch` | **added** |

## Playing

| ID | Use case | Where | Code | Checked by | Result |
| --- | --- | --- | --- | --- | --- |
| UC-070 | Start a game; see it start; come back to Launchme when it ends | TV, D | `src/app/game_launch.cpp`, `src/app/game_sessions.cpp` | `launch-animation`, game_session_tests | ✓ |
| UC-071 | Start a Steam game with its own options | TV, D | `src/library/steam.cpp` | steam_tests, `custom-games` | **fixed**: options could not be saved off Windows and were lost on macOS |
| UC-072 | Start a Windows game in Wine, Proton or Soju | TV, D | `src/platform/wine_runner.cpp` | wine_runner_tests | ✓ command lines; a missing engine or Rosetta is said in words |
| UC-073 | Play Windows games of Steam on a Mac: pick one of the ways | TV, D | `src/app/steam_patch.cpp` | `system`, steam_patch_tests | **added** |
| UC-074 | The in-game overlay: a menu, volume, screenshot, back to the game | TV, D | `src/app/game_overlay.cpp` | `game-overlay` | *Limit*: over other programs on Windows only; elsewhere the Guide button opens it in Launchme |
| UC-075 | Freeze a game and go back to it (Quick Resume) | TV, D | `src/app/quick_resume.cpp`, `src/mac/window_focus_mac.mm`, `src/platform/window_focus_linux.cpp` | `quick-resume`, `quick-resume-failures`, game_session_tests, linux_system_services | Linux shows game RAM and available VRAM readings in the switcher. **fixed**: off Windows the resumed game stayed behind the launcher, and Guide did nothing during a game. *Limit*: a native Wayland window cannot be raised by another program |
| UC-076 | Run scripts before, during and after a game | TV, D | `src/app/launch_scripts.cpp` | `launch-scripts` | **fixed**: labels were cut off |
| UC-077 | Limit the frame rate, show FPS | TV, D | `src/app/launch_choices.cpp`, `src/platform/hud_look.hpp`, `src/ui/hud_renderer.cpp`, `src/platform/game_hud.cpp` | `hud`, frame_limiter_tests, game_hud_tests | **added** off Windows: the reading comes from MangoHud on Linux (CPU and GPU load can be shown separately, with optional temperatures) and from Metal's HUD on macOS, the limit from MangoHud, smooth or quick to respond. *Limit*: not for games the Steam client starts; on macOS a limit only for Windows games on DXMT |
| UC-078 | Start a game with an NFC card | TV, D | `src/app/nfc.cpp`, `src/platform/nfc_reader_linux.cpp` | `nfc` | **fixed**: macOS looked for Linux's library; now its own PC/SC. Not tried with a reader |
| UC-079 | Play a ROM in the emulator found or chosen | TV, D | `src/app/game_emulator.cpp`, `src/library/emulators.cpp` | `emulation`, emulation_scan_tests | **fixed**: applications in `/Applications`, their folders and RetroArch's cores on macOS |

## Wine, Proton and prefixes

| ID | Use case | Where | Code | Checked by | Result |
| --- | --- | --- | --- | --- | --- |
| UC-090 | See what this computer still needs to run Windows games | TV, D | `src/app/compat_rows.cpp` | `compat`, `system-wording` | **added** |
| UC-091 | Install, choose and remove versions of Proton and Wine | TV, D | `src/library/compat_tools.cpp` | compat_tools_tests | ✓ Linux; macOS uses Soju, CrossOver or Wine found there |
| UC-092 | Create, name, copy and delete a prefix; see its size and games | TV, D | `src/app/compat_settings.cpp`, `src/app/compat_workers.cpp` | `compat` | **added**: a copy to try things on |
| UC-093 | Open Wine's own programs, Winetricks, a program in the prefix; end what hangs | TV, D | `src/app/compat_activate.cpp` | wine_runner_tests | **fixed**: Homebrew's programs were not found when Launchme was started from Finder |
| UC-094 | A game's options: engine, prefix, graphics, variables | TV, D | `src/app/compat_rows.cpp`, `src/model/launch_options_catalog.cpp` | `compat`, wine_runner_tests | **fixed**: macOS showed Linux switches; it has its own (D3DMetal, DXMT, MetalFX) |
| UC-095 | See how well a game runs here before buying or installing it | TV, D | `src/app/compat_ratings.cpp` | by hand | **fixed**: macOS showed ProtonDB, which rates Linux; it opens AppleGamingWiki instead |
| UC-096 | Install an official Windows launcher in a prefix of its own | TV, D | `src/app/compat_settings.cpp` | `compat` | ✓ screens |

## A game's page and properties

| ID | Use case | Where | Code | Checked by | Result |
| --- | --- | --- | --- | --- | --- |
| UC-100 | Read about a game: description, times, achievements, requirements, similar games | TV, D | `src/app/details_media.cpp`, `src/app/hardware_check.cpp` | `details-media`, `hltb-details` | ✓ |
| UC-101 | Identify a game and edit its texts | TV, D | `src/app/identify.cpp`, `src/app/metadata_find.cpp` | `metadata-find`, `rawg` | ✓ |
| UC-102 | Change its cover, background and logo | TV, D | `src/app/artwork_browser.cpp`, `src/app/bulk_covers.cpp` | `bulk-covers`, `artwork-scheduling`, linux_extra_image_formats | Linux also reads GIF, TIFF, ICO and RLE BMP. |
| UC-103 | Change its file, arguments, folder, DLL overrides | TV, D | `src/app/custom_editor_keys.cpp`, `src/ui/custom_game_renderer.cpp` | `custom-games` | **fixed**: labels in plain words that fit |
| UC-104 | Make a shortcut outside Launchme | TV, D | `src/platform/game_shortcuts.cpp` | shortcuts_tests | **fixed**: macOS gets a small app with the game's icon; the shortcut starts the game through Launchme or directly |
| UC-105 | Mods: ReShade, OptiScaler, DLSS | TV, D | `src/app/game_mods.cpp` | `game-mods`, game_mods_tests | **added** on Linux: ReShade, RenoDX, OptiScaler and DLSS for games in Proton. *Limit*: on macOS only emulators' own mods; [why](recommended-mods.md#systems) |
| UC-106 | Back up and restore saves | TV, D | `src/app/save_backups.cpp`, `src/app/save_center.cpp` | ludusavi_tests, emulator_saves_tests | **fixed**: macOS downloaded Ludusavi for Linux |
| UC-107 | A game's music | TV, D | `src/app/game_music.cpp`, `src/store/game_music.cpp` | `game-music`, game_music_tests | **fixed**: macOS downloaded yt-dlp for Linux |
| UC-108 | Read its manual | TV, D | `src/app/game_manual.cpp` | `library-views` | ✓ **Manual** in the game's menu |

## Friends, media and extras

| ID | Use case | Where | Code | Checked by | Result |
| --- | --- | --- | --- | --- | --- |
| UC-120 | See friends of Steam, Xbox, Epic and Battle.net in one list | TV, D | `src/app/friend_networks.cpp` | `friends`, friend_networks_tests | **added**; **fixed**: in the window the focus frame stayed where TV mode had left it. *Limit*: Battle.net's tab opens its client |
| UC-121 | Chat with a Steam friend | TV, D | `src/app/friend_chat.cpp` | `friends` | ✓ |
| UC-156 | See who is playing from the bottom bar | TV | `src/app/friends_popup.cpp` | `friends` | **added** |
| UC-157 | Join the game a Steam friend is playing | TV, D | `src/app/friend_join.cpp` | `friends`, `aurelia`, friend_networks_tests, aurelia_tests | **added**; not every game reads the lobby it is given |
| UC-122 | Discord: who is there, open it | TV | `src/platform/discord_linux.cpp` | `dashboard` | **fixed**: not found on macOS |
| UC-123 | Take, see and delete screenshots | TV, D | `src/app/screenshots.cpp`, `src/library/screenshots.cpp` | `screenshots`, linux_game_window_capture, linux_wayland_screenshot | Linux captures a readable X11/XWayland game window or, with a compatible Wayland portal, the active window. Other desktops capture the screen. **fixed**: deleted ones went to a folder macOS does not have |
| UC-176 | Save the last 30 seconds of a game as a clip: from the widgets or by holding the screenshot's shortcut; see clips in the gallery | TV, D | `src/app/clips.cpp`, `src/platform/clip_recorder.hpp` | `screenshots`, clip_sizes_and_pieces | *Limit*: off by default; Windows needs a card that encodes H.264, Linux gpu-screen-recorder; not on macOS |
| UC-124 | Listen to soundtracks | TV, D | `src/app/music_player.cpp` | `music-player` | see UC-107; **fixed**: the "playing" dot touched its icon in the quick bar |
| UC-125 | Sound output, volume, headphones, pads and Bluetooth | TV, D | `src/app/devices.cpp`, `src/app/headphones.cpp` | `settings-devices`, `headphones` | **fixed**: "Sound settings" and "Bluetooth settings" opened nothing off Windows |
| UC-126 | Test a pad; DualSense over Bluetooth | TV, D | `src/app/dualsense_bt.cpp` | `controllers`, `dualsense-bt` | ✓; the bridge is for Windows and Linux |
| UC-127 | Look: layout, theme, tiles, the glass sweep, wallpaper | TV, D | `src/app/theme_studio.cpp` | `theme-studio`, `system` | ✓ |
| UC-148 | Light or dark colours, each mode its own, or as the system | TV, D | `src/ui/scheme.hpp`, `src/ui/desktop_theme.hpp`, `src/platform/system_theme.cpp` | `light-mode`, `theme-studio`, scheme_tests | **added** |
| UC-149 | Rounded or square corners, each mode its own | TV, D | `src/ui/corners.hpp`, `src/app/theme_studio.cpp` | `light-mode`, `theme-studio` | **added** |
| UC-150 | The disc, cartridge or diskette of an installation leans to the mouse and its light moves | TV, D | `src/ui/disc_light.hpp`, `src/ui/media_relief.hpp`, `src/ui/recomps_renderer.cpp` | `recomps`, media_relief_tests | **added** |
| UC-151 | Coverflow and Big Box show what the game came on: a disc, a UMD, a cartridge, a game card, a diskette | TV | `src/ui/medium_renderer.cpp`, `src/ui/game_case_view.hpp` | `library-views`, media_relief_tests | **changed**: older consoles had a disc |
| UC-152 | Browse one game at a time: its box in the round, what it came on, facts and description (Big Box) | TV | `src/app/big_box.cpp`, `src/ui/big_box_renderer.cpp` | `library-views` | **added** in place of the box that opened |
| UC-159 | Glance: news of one's own games, the press in one's language (all of it or one site), the release calendar by month, by how wanted a game is, or already out | TV, D | `src/net/glance.cpp`, `src/net/steam_upcoming.cpp`, `src/ui/glance_renderer.cpp` | `glance`, glance_tests | **changed**: three Polish or English sites for everyone, and a calendar of the next few games |
| UC-160 | Choose what the game loading screen shows: logo, poster, square cover, disc or cartridge, name, nothing; with or without the progress | TV, D | `src/ui/launch_animation_renderer.cpp`, `src/app/game_launch.cpp` | `launch-animation` | **added** |
| UC-161 | Choose how a game's background meets a screen of another shape (by itself, whole with a faded edge, filling it), and set how clear it is; 21:9 and 32:9 screens | TV | `src/ui/background_renderer.cpp`, `src/ui/artwork_fit.hpp`, `src/app/settings_rows_appearance.cpp` | `artwork-fit`, `wide-screen` | **changed**: was a switch; a wide screen went dark on one side |
| UC-162 | Read what an update brings before installing it, and after | TV, D | `src/app/updates.cpp`, `src/ui/update_renderer.cpp`, `src/model/release_notes.hpp` | `updates`, updater_tests | **added** |
| UC-163 | Choose who plays: the owner, another adult, a child; a PIN, time limits | TV, D | `src/platform/profiles.hpp`, `src/app/profiles.cpp` | `profiles`, profiles_tests | done |
| UC-164 | A child sees only their games, and plays and looks; what changes a game, its files, the library or Launchme is refused where it is done, however it was reached | TV, D | `Launcher::profileMay`, `src/app/profiles.cpp` | `profiles` | **fixed**: a game's menu and the update icon went round it |
| UC-170 | See a card over the game for what was just earned, from any store or emulator that tells; choose the sources, the place and the sound | TV, D | `src/app/achievement_toasts.cpp`, `src/app/achievement_sources.cpp`, `src/app/achievement_settings.cpp`, `src/platform/achievement_card.hpp` | `achievement-cards`, steam_tests | **added** (was DRM-free games, GOG and Steam, on Windows only) |
| UC-128 | Choose UI sounds, music and AudioLoader packs in Interface or Audio | TV, D | `src/app/sound_themes.cpp` | `system`, sound_packs_tests | **added** |
| UC-129 | The assistant: chat, memory, voice, backup | TV, D | `src/app/companion.cpp` | `companion`, companion_tests | ✓; on macOS a backup knows its computer by its hardware ID, as its name may change |
| UC-180 | Choose a local model that fits the graphics card, download it with one press, see its memory, and have it leave memory for a game | TV, D | `src/app/companion_ollama.cpp`, `src/net/ollama.cpp`, [LOCAL_MODEL.md](LOCAL_MODEL.md) | `companion-ollama`, ollama_tests | **added**; measured with Ollama 0.40 on an M1, not on a Windows PC with its own graphics card |
| UC-130 | Plugins: install, settings, their store tabs | TV, D | `src/app/plugins.cpp` | `plugin-library`, plugin_tests | ✓ |
| UC-178 | See a plugin's lists as collections of the library (Backlog) | TV, D | `src/app/plugin_badges.cpp`, `src/app/collections.cpp` | `new-views`, plugin_catalogue_tests | **added** |
| UC-181 | Choose the stable or the beta channel of updates; a beta is a GitHub pre-release | TV, D | `src/app/updates.cpp`, `src/platform/updater.cpp`, `tools/version.sh` | `updates`, updater_tests | **added** |
| UC-182 | Watch a month or a year of play (its achievements too) as a short upright film and save it to a file | TV, D | `src/library/play_recap.cpp`, `src/app/recap.cpp`, `src/ui/recap_renderer.cpp`, `src/platform/film_writer.hpp` | `recap`, `profile`, profile_data_tests | **added** |
| UC-183 | Pick a game's Proton and switch the variables players use; on a Mac, Wine's own set | TV, D | `src/app/game_variables.cpp`, `src/model/launch_variables.cpp` | `custom-games`, launch_variables_tests | **added**; Linux and macOS |
| UC-184 | See a game's mods in one column: what each does, its version, whether it is the latest | TV, D | `src/app/game_mods_panel.cpp` | `game-mods` | **added** |
| UC-185 | The bottom hints without their glass bar (on by default) | TV | `src/ui/hints_renderer.cpp` | `interface` | **added** |
| UC-186 | See what a game has set differently from the general settings, undo one with a press, copy the set onto another game | TV, D | `src/app/game_changes.cpp` | `custom-games` | **added** |
| UC-187 | A game's saves in one row: the last backup's date, make one, restore, see them all | TV, D | `src/app/game_properties.cpp`, `src/app/save_center.cpp` | `custom-games`, `saves` | **added** |
| UC-188 | See the games Epic gives away in the library, on Glance and in the Stores, claim one on its page | TV, D | `src/app/giveaways.cpp`, `src/net/promos.cpp` | `giveaways`, store_hub_tests | **added**. *Limit*: the player confirms it on Epic's page |
| UC-189 | See the logo draw itself at the start, go to black and give way to the home screen or the profiles; skip it, switch it off | TV | `src/app/boot_video.cpp`, `src/ui/boot_logo_renderer.cpp` | `new-views`, `profiles`, user_settings_tests | **changed**: on by default, quicker, no gate |
| UC-190 | Without a wallpaper of my own, see the background of the game I played last on the sign-in screen; hidden and private games never show there | TV | `src/app/profiles_sign_in.cpp` | `profiles` | **added** |
| UC-192 | Keep several ways to start one game under names of my own (the same program with other options, or another program) and be asked which one at every start | TV, D | `src/app/launch_sets.cpp`, `src/ui/launch_sets_renderer.cpp`, `src/model/launch_sets.hpp` | `launch-sets`, library_state_tests | **added**. *Limit*: a game Aurelia starts takes no options; emulated games have none |
| UC-193 | See windows, screens, categories, buttons and switches move briefly instead of jumping; switch it off with Mniej ruchu | TV, D | `src/app/motion.cpp`, `src/ui/motion_renderer.cpp` | `launch-sets`, `screen-transitions`, `exit-animation` | **added** |
| UC-194 | Install launchme on Windows with one button in its own window, or choose the folder, the shortcut, Steam and for whom; update over an installed copy | Windows | `installer/launchme.iss`, `installer/ui/setup_ui.cpp`, `installer/ui/setup_screen.cpp` | `setup-window`, `tools/test-installer.ps1` | **added** |
| UC-195 | See a held tile charge, a wrong PIN shake, tabs, logos and search results move to their places, a game leave its row and a list outlined while it loads | TV, D | `src/ui/motion_renderer.cpp`, `src/ui/finder_renderer.cpp` | `micro-motion` | **added** |
| UC-196 | Turn a game's box in 3D: its plastic, the light on its uneven film, its real front, back and spine; choose the box a view shows | TV, D | `src/ui/box3d_model.cpp`, `src/ui/box3d_shader.hpp`, `src/mac/render/box.mm`, `src/artwork/box_scans.cpp` | `library-views` | **added** |
| UC-197 | Have a home of one game at a time: its box and what it came on in 3D, its name huge beside it; choose the ground and the letters, turn the box with Y | TV | `src/ui/showcase_renderer.cpp`, `src/app/showcase.cpp`, `src/ui/showcase_layout.hpp` | `new-views` | **added** |
| UC-198 | See the cartridge, card, diskette or cassette a game came on in 3D, with its real sticker and shell colour | TV, D | `src/ui/box3d_model.cpp`, `src/ui/medium_renderer.cpp`, `src/artwork/medium_scan.cpp` | `library-views` | **added** |
| UC-199 | Have the saves of my GOG and Epic games brought from their stores' clouds before a game and sent after it, without Galaxy or the Epic launcher; be asked when both sides changed | TV, D | `src/app/cloud_saves.cpp`, `src/store/gog_cloud_saves.cpp`, `src/store/cloud_saves.cpp` | `store-cloud`, cloud_saves_tests | **added**. *Limit*: opt-in; native Linux builds have no cloud at GOG |
| UC-200 | Take a game out of an automatic join of copies when it is another game | TV, D | `src/app/versions.cpp`, `src/library/versions.cpp` | `version-merge` | **added** |
| UC-201 | Limit the speed of downloads, all of them together | TV, D | `src/net/download_limit.hpp`, `src/net/limit_tunnel.cpp` | `store-cloud`, limit_tunnel_tests | **added**. *Limit*: Steam, Battle.net and Xbox downloads made by their own programs keep their own limits |
| UC-202 | Rate a game with stars in halves: click and drag, or left and right on the pad (a plugin's row, SDK 5) | TV, D | `src/app/plugin_page.cpp`, `src/ui/plugin_page_renderer.cpp`, [API.md](plugins/API.md) | `rating` | **added** |
| UC-203 | Use CRT curvature, scanlines, mask and phosphor persistence | TV | `src/ui/crt_renderer.cpp`, `src/linux/impeller/shaders/crt.frag` | `pad-cursor`, impeller_d2d_gl, impeller_d2d_vulkan | Linux supports both GPU backends. |
| UC-131 | Move settings to another computer, import a backup | TV, D | `src/app/transfer.cpp` | `transfer` | ✓ |
| UC-169 | Use the phone as a remote, a library and a second screen beside the game | web | `src/app/phone.cpp`, `res/phone/index.html`, [PHONE.md](PHONE.md) | `phone`, phone_access_tests, phone_live_tests | **added**. *Limit*: the computer has to be on; no streaming of the game itself |
| UC-179 | Play a game with its second screen on the phone: a mod's picture there, taps and drags back to the game | web | `src/net/second_screen.cpp`, `src/app/phone_live_pages.cpp`, [SECOND_SCREEN.md](SECOND_SCREEN.md) | second_screen_tests, `phone` | **added**, a proof of concept: tried with a made-up game and Balatro's bridge under LÖVE, not yet in Balatro with a real phone |

## Everywhere

| ID | Rule | Checked by |
| --- | --- | --- |
| UC-140 | No settings row speaks of a system this is not | `system-wording` |
| UC-141 | Every text has an English line; other languages fall back to English | i18n_tests |
| UC-142 | A dialog, drawer or card always takes the input before what is under it | `modal-layers` |
| UC-143 | Sizes and decimals are written one way (`src/i18n/size_text.hpp`) | `downloads-dashboard`, `recomps` |
| UC-144 | A failure says what failed and what to do; nothing ends in silence | by hand |
| UC-145 | Nothing needs a mouse in TV mode, nothing needs a pad in the window | `main`, `desktop` |
| UC-146 | The category strip never runs under the icons at the right | `psfive`, `flix` |
| UC-147 | The stores work on real catalogues, prices and pictures (needs a connection; runs only when named) | `live-stores` |
| UC-154 | A setting's description is one or two short sentences, and none that repeats the title; what is set once is on a page of its own | `settings`, i18n_tests |
| UC-155 | Game properties → Artwork shows every picture whole, in its own proportions | `custom-games` |
