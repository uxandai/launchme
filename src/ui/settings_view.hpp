#pragma once

#include <memory>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "settings_hero.hpp"
#include "../model/game.hpp"
#include "../model/devices.hpp"
#include "../i18n/i18n.hpp"

namespace settings_ui {
// Settings 2.0: nine categories, each split into titled sections (Row::section).
// Biblioteka holds the PC platforms (their pages behind the cog), "Moje gry" and the
// collections page; Emulacja the ROM folders, emulators and systems (Page::emulation opens it);
// Media i dane the background videos, emulation data and API keys.
#ifdef _WIN32
enum class Category { appearance, library, gaming, emulation, saves, media, audio, plugins, companion, profiles, system };
#else
// Linux: Zgodność (compat) after Emulacja: Proton and Wine, their prefixes and Windows games' options.
enum class Category { appearance, library, gaming, emulation, saves, compat, media, audio, plugins, companion, profiles, system };
#endif
enum class Id { font, panel_mode, details_mode, settings_icons_top, glass_colour, glass_colour_level, home_layout, ui_accent, accent, uninstalled, emulation, music, music_theme, ui_sound, toast_sound, boot_sound, opacity, fade, pc_platform, gog_callback, gog_refresh, gog_logout, quick_resume, guide_overlay, overlay_key, overlay_pad, game_fps, language, custom_add, custom_game,
                screensaver, screensaver_style, screensaver_minutes, screensaver_start, steam_key, sgdb_key, epic_callback, epic_refresh, epic_free_games, epic_logout, tile_shape, rawg_key, show_categories, xmb_posters, xmb_size,
                ea_callback, ea_refresh, ea_remove, battlenet_import, battlenet_callback, battlenet_remove, openbnet_toggle, openbnet_source, openbnet_client, openbnet_folder, openbnet_more, openbnet_library, steam_controller, pad_monitor, dualsense_bt, dualsense_bt_speaker, dualsense_bt_mic, dualsense_bt_haptics, dualsense_bt_setup, dualsense_dsx_udp, dualsense_game_light, focus_spring, flix_size,
                plugin_install, plugin_enabled, plugin_setting, plugin_remove, plugin_shop, plugin_notices, plugin_offer_install, plugin_open_page, pc_connect, pc_client, pc_refresh, pc_excluded, store_install_folder, store_install_reset, steam_sync, steam_cef_bridge,
                 app_add, app_found, app_added, app_scan, drm_scan, drm_background, drm_add_root, drm_root, drm_game, show_private, drm_games, tour, start_reset, panel_borders,
                 flix_category_all, accept_action, console_colors, metro_3d, shelves_posters, shelves_steam, shelves_category_all, sound_folder, collection_manage, windowed,
                 glow_level, cover_art_glow, glass_sweep, screenscraper, screenscraper_open, game_videos, video_folder, video_folder_reset, screenscraper_test, screenscraper_clear, video_delay, video_volume, trailer_sound, trailer_volume, steam_trailers, game_music, game_music_volume, game_music_normalize, game_music_space, game_music_ytdlp, translate_descriptions, translate_language, identify_in_background, emulation_names, emulation_rom_art, trailer_space, background_grid, background_grid_style, psfive_size, psfive_clock, custom_games,
                 // Settings 2.0.
                  glass, input_hints, audio_sources, system_volume, bt_audio, bt_devices, windows_sound, controller_pads, collections_open,
                  steam_silent_launch, steam_hide_launch_window, steam_account_switch, steam_install_dialog, steam_collection_fallback, gog_comet, gog_galaxy_service, gog_overlay, bulk_covers, screen_transitions, screen_bend, glance,
                  // Towarzyszka (Asystent).
                  companion, companion_assets, companion_look, companion_model, companion_token, companion_host, companion_test,
                  companion_voice, companion_voice_key, companion_voice_model, companion_voice_style, companion_voice_test,
                  companion_memory, companion_notes, companion_semantic_memory, companion_forget, companion_provider, companion_ollama_model, companion_model_info,
                  companion_ollama, companion_offer, companion_unload, companion_model_in_game, companion_brief, // Her own Ollama server.
                  companion_photos, companion_photo_folder, companion_guests, companion_gamification,
                  // Tryb gry → Uruchamianie: Tryb TV or the desktop window first, as two pictures; Guide as the way back from other programs.
                  launch_tv_mode, guide_home, game_bar_guide, overlay_pauses_game, overlay_compat,
                  // Tryb gry → Szybkie wznawianie (src/app/suspended_games.cpp).
                  suspended_on_exit, suspended_to_disk, suspended_ram_gb, page_file, handheld_mode, details_media,
                  // Biblioteka → Widoczność: copies of one game (stores, emulated) as one tile.
                  merge_versions,
                  // Dostosuj wygląd → Inne: Tryb TV's CRT filter (src/ui/crt_view.hpp).
                  crt, crt_mask, crt_warp_x, crt_warp_y, crt_mask_level, crt_scanlines, crt_glow, crt_phosphor,
                  pad_cursor, // Interfejs → Tryb TV: L3 + R3 as a mouse.
                  // Interfejs  Okno desktopowe: posters' marks of their store; games not installed in black and white.
                  desktop_platform_badges, desktop_gray_uninstalled,
                  // Interfejs → Panel boczny (the desktop window): Sklep, Platformy, Wydawcy i developerzy shown.
                  sidebar_store, sidebar_platforms, sidebar_studios,
                  // Integracje i AI → Discord: its web client in Launchme (web_panel.cpp); the program the Widżety's tile opens.
                  discord_web, discord_web_start, discord_web_open, discord_presence, discord_program, discord_program_reset,
                  // Integracje i AI → Przeglądarka: open, the search engine, its widget, the start page's pages.
                  web_open, web_search, web_tile, web_pages_reset,
                  // Interfejs → Okno desktopowe: the window's glass style, colours; the selected poster's outline and glow.
                  desktop_glass, desktop_theme, desktop_poster_glow, desktop_accent, desktop_button,
                  // Towarzyszka: the Tavily key for her web search (szukaj_w_sieci).
                   companion_web_key, companion_feed_folder, companion_backup, companion_reply_length, companion_import_folder, companion_typing, companion_weather, companion_translates,
                   // Towarzyszka: who she talks with - your name or nickname and your gender (she says "on"/"ona").
                   companion_user_name, companion_user_gender,
                   // Towarzyszka: her chat and Launchfeed in a phone's browser (companion_remote.cpp).
                   companion_remote, companion_remote_address,
                   // System: start with Windows; startup monitor; the version and the data folder (logs, crash reports).
                   autostart, startup_monitor, windows_hibernate, ubi_direct, ubi_connect, ubi_login, ubi_refresh, ubi_logout, ubi_repair, about, logs, discord,
                   // A tile grouping related settings on a page of their own (Control::page, Row::page).
                   page,
                   // Interfejs → Zaznaczona okładka: the glow's animation (still, pulsing or a travelling outline).
                   glow_motion,
                   // Interfejs → Wygląd: the focused button's colour and the other buttons' tint.
                   button_color, button_idle,
                   // Interfejs → Zaznaczona okładka: the outline an empty ring away from its tile.
                   focus_gap,
                   // Interfejs → Tryb TV: how tiles appear; the artwork of search results.
                   tile_entrance, search_art, search_look,
                   // Interfejs: opens the theme studio (Dostosuj wygląd).
                   theme_studio, theme_music_file, ready_look, theme_advanced, theme_focus_preset, theme_glass_preset, theme_transition_mode, theme_backdrop_preset, theme_hints_preset,
                   // Opcje układu: the default home's facts under the logo.
                   shelves_achievements, xmb_achievements, flix_playtime, flix_last_played, flix_year, flix_platform, flix_rating, flix_achievements, flix_summary, shelves_hero_facts, shelves_size, shelves_lift, shelves_logo_center, mist_top, mist_expand, mist_text, mist_compact, mist_summary, xmb_text, xmb_lower, xmb_compact, xmb_hide_meta, psfive_text, psfive_lower, psfive_compact, psfive_hide_meta, blades_categories, blades_shape, blades_art,
                   blades_library, blades_stores, blades_downloads, blades_shots, blades_glance, blades_assistant, blades_music, blades_achievements, blades_longest, blades_gallery, blades_phone,
                   strips_slanted, showcase_ground, showcase_letters, showcase_colour, showcase_order, showcase_across, showcase_timeline, showcase_consoles, showcase_pack, layout_reset, gacha_folder, gacha_hoyo, gacha_kuro, gacha_pin, gacha_unpin,
                   // Integracje i AI: the Stores' built-in tabs, Launchery and Promocje (src/app/store_hub.cpp).
                   store_hub,
                   // Towarzyszka → Gdzie mieszkają: one city for all of them, and the chosen one's own.
                   companion_city, companion_city_own,
                   // System → Aktualizacje: Launchme's own update (src/app/updates.cpp) and whether to look for one.
                   update, update_check, update_channel,
                   // Platformy PC → MultiMC / Prism: the launcher picked by hand (portable MultiMC).
                   multimc_path, studio_publishers, studio_developers, studio_companies, studio_min_games, two_pads_category, two_pads_library, studio_hidden, studio_hidden_entry, studio_show_all,
                   updated_row, discovery_row, home_section, library_tab, home_row, home_row_new, home_row_games, home_row_rename, home_row_move,
                   home_row_steam, home_row_delete, home_row_default_order, home_row_reset, home_row_options, home_tab_icons, tile_place, tile_all, tile_member, flix_rail, excluded_games, excluded_game, excluded_restore_all,
                   // System → Wydajność: the low memory mode (AppSettings::low_memory) and Kompresja grafik
                   // (AppSettings::texture_compression), Efekty wysokiej jakości (AppSettings::hq_effects).
                   download_limit, // System: downloads' speed (src/net/download_limit.hpp).
                   low_memory, texture_compression, background_yield, hq_effects,
                   // System → Okno i język: hidden in the notification area while a game runs, and closing
                   // the window hides it there (src/app/tray.cpp).
                   hide_while_playing, close_to_tray, aurelia, aurelia_open, aurelia_cloud, aurelia_default,
                   // Biblioteka → Uruchamianie → Mody gier (src/app/game_mods.cpp): the badges, each mod's preferred
                   // method (Row::key: its slug), the downloaded releases' cache.
                   mod_badges, mod_method, reshade_key, mod_cache,
                   // Biblioteka → Amazon Games: Nile (the helper), the sign-in address, sync and sign-out.
                   amazon_helper, amazon_callback, amazon_refresh, amazon_logout,
                   // Biblioteka → Xbox: the Xodus-based helper, sync, sign-out and Instalacja przez Launchme.
                   xbox_helper, xbox_refresh, xbox_logout, xbox_own_install, xbox_offline,
                   // Biblioteka → Gry dodane ręcznie: find and download their missing covers.
                   custom_covers,
                   // Linux: Biblioteka → Proton i Wine (src/app/compat_rows.cpp): the default tool, the
                   // installed tools and components, umu-launcher, downloads, the prefixes folder.
                   compat_engine, compat_command, compat_default_tool, compat_defaults, compat_prefixes, compat_prefix_root, compat_umu, compat_tool,
                   compat_source, compat_release, compat_steam_target, compat_auto_update,
                   steam_game_mode, steam_game_tool, steam_game_switch, steam_game_options, compat_source_refresh, compat_status,
                   // The prefix manager and one prefix's page (Row::key: its path, UTF-8).
                   prefix_new, prefix_entry, prefix_name, prefix_tool, prefix_folder, prefix_size, prefix_games, prefix_create,
                   prefix_program, prefix_winetricks, prefix_run, prefix_copy, prefix_kill, prefix_delete,
                   // A game's (or the default) Wine/Proton options: the accordion's sections (Control::fold,
                   // Row::key the section's id), an option (Row::key its catalog id), WINEDLLOVERRIDES
                   // presets (Row::key their DLLs), environment variables (Row::key the index).
                   launch_scope, launch_fold, launch_option, launch_dll, launch_env, launch_env_add, launch_env_preset, launch_edit_game,
                   // Zgodność: a game from a Windows installer; a game's shortcuts in Steam, on the desktop, in the menu.
                   compat_install_game, launch_steam, launch_shortcut_desktop, launch_shortcut_menu, launch_log,
                   // Biblioteka → Co pokazywać: not installed games in Ostatnio grane.
                   recent_uninstalled,
                   // A Windows game's page: its ProtonDB and Steam Deck rating.
                   launch_protondb,
                   // Zgodność → Sklepy i launchery: the page, and one launcher to install (Row::key: its id).
                   compat_stores_open, compat_store_install,
                   // Zapisy (src/app/save_center*.cpp): backups after each game, and Ludusavi itself; before each
                   // game, how many are kept, Ludusavi's folder, the cloud of Aurelia, the list's filter, a game
                   // (Row::key its game key), a backup now (Row::key the game key, or "emu:" and the emulator),
                   // a backup to restore (Row::key: see save_center.cpp), a folder to open (Row::key its path),
                   // an emulator (Row::key its ID), the lists read again; Biblioteka's door to it.
                   save_backups, ludusavi, save_before_game, save_keep, save_ludusavi_folder, save_aurelia, save_filter,
                   // Cloud saves of GOG and Epic (src/app/cloud_saves.cpp): the switch; a game's sync and its own switch (Row::key its game key).
                   save_store_cloud, save_store_cloud_now, save_store_cloud_game,
                   save_game_entry, save_backup_now, save_restore_entry, save_open_folder, save_emulator_entry, save_refresh,
                   save_info, save_open_center, save_search, save_sort, save_show_all,
                   save_limit, save_ludusavi_title, save_title_query, save_title_pick, save_title_auto,
                   // An emulator's data folder chosen by hand (Row::key its ID), and found by itself again.
                   save_emulator_folder, save_emulator_auto,
                   // One game's page: the game Ludusavi found is the right one (its first backup follows), a folder of
                   // saves added by hand, one taken away (Row::key its path), and the game's own answer to backups after play.
                   save_confirm, save_folder_add, save_folder_remove, save_auto_game,
                   // Biblioteka → Skróty gier: every installed game into the Start/applications menu or Steam.
                   shortcuts_direct, shortcuts_all_menu, shortcuts_all_steam,
                   // A game's (or the default) options: their search and its clearing; WINEDLLOVERRIDES
                   // from the presets list (Row::key their DLLs) or typed in.
                   launch_search, launch_search_clear, launch_dll_preset, launch_dll_add,
                   // A game's page: winetricks and Wine programs with its own Proton or Wine and prefix.
                   launch_tricks,
                   // Interfejs / Biblioteka → Widoki bibliotek: Tryb TV's default view per library kind.
                   default_view_console, default_view_collection, default_view_studio, default_view_pc, default_view_all, default_grid_options, default_grid_art, default_grid_columns, default_view_reset,
                   // Dostosuj wygląd: inverted alias of uninstalled ("Tylko zainstalowane") and bottom quick-bar items.
                   installed_only, quick_bar_store, quick_bar_downloads, quick_bar_controllers, quick_bar_audio, quick_bar_widgets,
                   // Media i dane → Źródła grafik: one source on or off (Row::key its slug); TheGamesDB's key.
                   artwork_source, thegamesdb_key, igdb_client, igdb_secret, deepl_key,
                   // Interfejs → Tapeta: the picker, back to none, and where it shows.
                   wallpaper_pick, wallpaper_clear, wallpaper_menus, wallpaper_artwork, wallpaper_tiles,
                   hide_home_game_background, hide_details_game_background,
                   // Interfejs → Tryb TV: the special tiles in the first row; the "+" tile (Dodaj grę).
                   home_tiles, add_game_tile, stores_tile,
                   // Opcje układu: PSfive's details under the row; Metro's light theme. Okna: the game menu as a dialog.
                   psfive_details, psfive_summary, metro_light, snitch_colour_icons,
                   glassy_dim, glassy_tint, glassy_large_tiles, glassy_title, glassy_list_meta, glassy_visualizer, glassy_video, glassy_clock,
                   qe_categories,
                   menu_dialog, emulation_source, emulation_folder, emulation_folder_reset, emulation_folder_extra, emulation_folder_add, emulation_setup,
                   // Biblioteka → Emulacja (src/app/emulation_settings.cpp): a system's row (Row::key its folder),
                   // the other systems' fold; a system's page: its emulator, how it was found, the program
                   // chosen by hand and its reset, the launch arguments and the command they make.
                   show_battery, show_wifi, home_inside, home_top,
                   phone, phone_remote, phone_keyboard, phone_games, phone_friends, phone_shots, phone_live_port, phone_second_screen, phone_pin, phone_paired, // System → Telefon (src/app/phone.cpp).
                   romm_address, romm_code, romm_refresh, romm_logout, // Emulacja → Serwer RomM (src/app/romm.cpp).
                   emulation_system, emulation_more, platforms_more, emulation_emulator, emulation_detected, emulation_program,
                    emulation_program_reset, emulation_arguments, emulation_preview,
                    emulation_system_folder, emulation_system_folder_reset, emulation_system_rescan,
                   // DRM-free → Katalogi: the page of the scanned folders.
                   drm_roots,
                   // Metro / Flix → Pasek kategorii (AppSettings::metro_category_tabs / flix_category_tabs).
                   metro_category_tabs, flix_category_tabs, psfive_category_tabs,
                   // XMB → Platforma jako logo i opcje w stylu PS3; Metro → Tytuł w rogu.
                   xmb_platform_badge, xmb_landscape, xmb_recent_icon, xmb_favorites_icon, xmb_title_glow, xmb_icons_only, metro_title_corner,
                   // Okna i podpowiedzi → Wygląd podpowiedzi (AppSettings::hint_style).
                   hint_style, hint_size, hint_colors, hints_clean, box_scans,
                   // Interfejs → Kolory: Tryb TV's and the window's (AppSettings::tv_scheme / desktop_scheme).
                   tv_scheme, desktop_scheme,
                   tv_corners, desktop_corners, // Rounded or square (AppSettings::tv_square / desktop_square).
                   // Biblioteka → Uruchamianie: FPS widget's one-time ETW permission (src/platform/etw_access.cpp).
                   fps_access, fps_graph, fps_frametime, fps_frametime_spike, fps_limiter, fps_limit, fps_limit_precise, fps_limit_mode, fps_badges, hud_enabled, hud_layout, hud_label_colors, hud_load, hud_font, hud_size, hud_level, hud_text_color, hud_background, hud_corner, cpu_temp_source, hud_pin, fps_game_limit, fps_limiter_status,
                   // Sterowanie → Przycisk Guide: Guide in a game opens on the widgets.
                   // Search in Settings (src/app/settings_search.cpp): the field, and a found setting (Row::key its place in the index).
                   settings_search, settings_hit,
                   // Opcje układu → PSfive: how much darker the background picture is.
                   psfive_dim,
                   // System → Kopia i przenoszenie (src/app/transfer.cpp): a part to export or import (Row::key its
                   // slug), the password, export, open a backup, merge or replace, path rules, import, the job's
                   // status; Playnite: where its library is, found on its own, an option (Row::key), import.
                   transfer_part, transfer_password, transfer_export, transfer_import, transfer_mode, transfer_paths, transfer_apply,
                   transfer_status, playnite_source, playnite_find, playnite_option, playnite_apply, foreign_add,
                   lan_receive, lan_target, lan_pin, lan_part, lan_send,
                   // Profile (src/app/profiles.cpp): the people, one person's page, a child's rules (Row::key which).
                   profile_person, profile_add, profile_switch, profile_sign_in, profile_name, profile_avatar, profile_kind, profile_admin, profile_pin,
                   profile_pin_missing, profile_steam, profile_rule, profile_collection, profile_collection_page, profile_time_page,
                   profile_minutes, profile_hours, profile_delete, profile_status, profile_unlock,
                   // Interfejs → Start: startup video (SteamDeckRepo / disk), emulation console intro and exit animation.
                   boot_video_pick, boot_video_clear, boot_video_random, boot_video_fill, boot_video_preview,
                   emulation_launch_intro, emulation_intros_folder,
                   exit_animation, exit_color, boot_logo, tv_text, less_motion, quick_bar_fold, launch_centre, launch_status,
                   // Interfejs → Tło i szkło / Media i dane → Okładki: non-4K background upscaler and 4K background downloads.
                   wallpaper_upscale, backgrounds_4k, artwork_fit, artwork_zoom, artwork_clarity, backdrop_fade,
                   // Dźwięk → Dźwięki interfejsu: the set's volume, mute and the moments it plays at.
                   ui_volume, ui_muted, ui_sound_moves, ui_sound_menus, ui_sound_launch, ui_sound_keys, ui_sound_jingles, ui_sound_packs,
                   sound_themes, sound_theme, sound_themes_more, sound_themes_retry,
                   // Media i dane → Zrzuty ekranu: gallery visibility, folder, format and shortcuts.
                   screenshots_tile, glance_tile, screenshots_bar, screenshots_steam, screenshots_jpeg, screenshots_outside_games, clips,
                   screenshots_folder, screenshots_folder_reset, screenshots_extra, screenshots_extra_add, screenshots_extra_minecraft, screenshot_key, screenshot_key_custom,
                   screenshot_pad, screenshot_pad_custom, screenshots_open,
                   // System → Pamięć masowa (src/app/storage.cpp): drive bars, largest games, duplicates and caches.
                   storage_refresh, storage_drive, storage_duplicate, storage_clear_cache, storage_game,
                   storage_sort, storage_drive_filter,
                   // Powiadomienia (src/app/notifications.cpp): Do Not Disturb while playing + open Notification Center.
                   notifications_dnd, notifications_open,
                   // System → Osiągnięcia (src/app/achievement_settings.cpp): the card over a game and whose achievements get it.
                   achievement_cards, achievement_place, achievement_sound, achievement_try, achievement_local, achievement_recomp, steam_achievement_toasts, achievement_aurelia,
                   achievement_gog, achievement_epic, achievement_xbox, achievement_retro, achievement_trophies, keep_achievements,
                   // Emulacja: BIOS verifier rescan.
                   emulation_bios_rescan,
                   // Integracje i AI → Moonlight: client + Sunshine / Apollo integration (src/net/sunshine.hpp, src/platform/moonlight.hpp).
                   moonlight_button, moonlight_path, moonlight_host, moonlight_host_mac, moonlight_wol,
                   moonlight_resolution, moonlight_fps, moonlight_bitrate, moonlight_codec, moonlight_audio,
                   moonlight_display, moonlight_hdr, moonlight_audio_on_host, moonlight_virtual_display,
                   sunshine_enabled, sunshine_url, sunshine_user, sunshine_password, sunshine_test, sunshine_pair_pin,
                   // Media i dane → PCGamingWiki: technical facts lookup and badges toggle.
                   pcgw_enabled, pcgw_badges, protondb_enabled,
                   // Biblioteka → Platformy: itch.io (src/store/itch.hpp).
                   itch_key, itch_refresh, itch_logout,
                   // Kontrolery → the in-game overlay's look, and its door into Dostosuj wygląd → Nakładka.
                   overlay_style, overlay_studio,
                   // Pasek dolny / Nakładka: Kontrolery and Dźwięk as a compact menu over the bar or full screen.
                   device_menu,
                   // Odtwarzacz soundtracków (src/app/music_player.cpp): visibility and playback rules.
                   music_tile, music_bar, friends_bar, sidebar_music, music_mute_on_game, music_resume_tv, music_resume_desktop, music_player_volume,
                   // Integracje i AI → Gdzie skończyłeś (src/app/save_resume.cpp): toggle, AI synopsis toggle, supported games list, rescan and Discord request.
                   save_resume, save_resume_ai, save_resume_game, save_resume_refresh, save_resume_discord };
inline bool hasOptionsButton(Id id) { return id == Id::plugin_enabled || id == Id::pc_platform; }
// layout: drawn preview tiles in the row (one per home layout); Row::choice is the active one.
// count: Row::value as a large number with a chevron; activating opens a sub-list.
// sources: two tiles side by side (Row::tiles: output and input); A opens a picker of the tile's choices.
// pads: a gallery of controller tiles with their pictures, the last one pairs a new pad.
// avatar: two animated previews of the companion's looks; Row::choice is the active one.
// page: a tile opening its page of settings (Row::page): Row::value as a short summary and a chevron.
// fold: an accordion section's heading: Row::checked open (the rows after it, Row::indent 1, are its
// contents), Row::value a short summary; activating opens or closes it.
enum class Control { choice, toggle, slider, secret, platform, action, layout, text, count, sources, pads, avatar, page, fold, pictures };
// Drill-down pages: a row opens a page whose rows replace its category's list; Back returns to the
// row it was opened from. Pages nest (a DRM-free catalogue → its found games).
enum class Page {
    plugin, platform, drm_games, screenscraper, custom_games,
    // Settings grouped behind one tile (Control::page).
    videos, service_keys, sounds, screensaver,
    sound_themes, // Dźwięki interfejsu → Motywy AudioLoadera: deckthemes.com's sound themes (src/app/sound_themes.cpp).
    companion_model, companion_voice, companion_remote,
    // Linux: Proton i Wine; one download source's releases (key: its id); the prefix manager; one
    // prefix (key: its path); Wine/Proton options of a game (key: its game key) or the default (key empty).
    compat, compat_source, prefixes, prefix, launch_options,
    steam_game, // Linux: a Steam game's own Proton version and launch options, as Steam keeps them (key: its game key).
    compat_stores, // Linux: store launchers installed in a prefix of their own (Battle.net, EA app...).
    game_shortcuts, // One game's shortcuts outside Launchme (key: its game key); Tryb TV's way to them.
    artwork_sources, // Media i dane → Źródła grafik: the galleries of "Zmień grafikę", each on or off.
    // Biblioteka → Emulacja: the ROM folder, the emulators and the console row; one system (key: its folder).
    emulation, emulation_system,
    phone, // Asystent → Telefon: launchme in the phone's browser.
    companion, // Asystent → Asystent AI: the companion's switch, look, chat, services and memory.
    achievements, // Tryb gry → Osiągnięcia: the card over a game, by where they are earned, and the lasting copy.
    romm, // Emulacja → Serwer RomM: the player's own ROM server.
    hud,         // Tryb gry → Licznik wydajności: what stands over a game (settings_rows_hud.cpp).
    fps_limiter, // Tryb gry → Limit klatek: the frame limiter and the limits of single games.
    // Tryb gry: the pads' own settings, the overlay's shortcuts, suspended games, and what the launcher does while a game runs.
    controllers, overlay, quick_resume, while_playing,
    dualsense, // Tryb gry → Ustawienia kontrolerów → DualSense: Bluetooth BT+ bridge, speaker/haptics/mic, drivers and DSX UDP 6969.
    hidden_studios, // Biblioteka → Ukryci wydawcy i developerzy: each one with a switch to show it again.
    excluded_games, // Biblioteka → Co pokazywać → Wykluczone gry: each title with Przywróć.
    // Biblioteka → Ekran główny i kolekcje: every home row (key: its id on Page::home_row) with where it shows.
    home_rows, home_row, tile_visibility, tile_places, tile_members,
    // Biblioteka's other pages: what the libraries list, their default views, starting games, saves, shortcuts.
    library_visibility, library_views, default_grid, launching, outside_shortcuts,
    drm_roots, // DRM-free → Katalogi: adding a folder and every folder with its removal.
    settings_search, // Search in every category's settings: the field and the settings found (src/app/settings_search.cpp).
    system_help, system_updates, interface_keys, interface_details,
    // System → Kopia i przenoszenie: export and its parts; a picked backup's import; Playnite's library read; LAN transfer.
    transfer, transfer_import, transfer_lan, playnite,
    // System → Pamięć masowa: overview and drill-down library sorted by size or last played.
    storage, storage_games,
    // Profile: one person (key: their id), a child's collections, and the hours and minutes of play (key: the id).
    profile, profile_collections, profile_time,
    // What is set once, behind one row: Media i dane → Opcje muzyki z gier, Dźwięk → Odtwarzacz soundtracków,
    // System → Wydajność and Sunshine / Apollo.
    discord, browser, save_resume, // Integracje i AI (web_panel.cpp, save_resume.cpp).
    game_music, soundtracks, performance, sunshine,
    // Media i dane → Zrzuty ekranu: save folder, format, shortcuts and TV visibility.
    screenshots,
    // Zapisy: every game with its backups' state; one game (key: its game key); the emulators; one
    // emulator (key: its ID).
    saves_list, save_game, save_emulators, save_emulator, save_ludusavi_title
};
// A row drawn as tiles, with State::tile picking one of them.
inline bool tiled(Control control) { return control == Control::sources || control == Control::pads; }
inline std::wstring companionImportHelp() {
    return std::wstring(tr(L"Wskaż wspólny folder, np. companion_import. Przykładowa struktura:")) +
        L"\n\ncompanion_import/photos/saki/1.png\ncompanion_import/photos/saki/10-19/2.png\ncompanion_import/feed/saki/1.png + 1.txt\n\n" +
        tr(L"Zamiast saki użyj klucza postaci. Zdjęcia: PNG, JPEG, WebP, GIF lub BMP; opis o tej samej nazwie w TXT jest opcjonalny. Zakresy 00-09 … 50-59 odblokowują się z poziomem postaci (od pierwszej liczby; najwyższy poziom to 50). Feed wymaga pary zdjęcie + TXT. Brak plików oznacza brak zdjęć lub postów.");
}
// Polish keys: draw them through tr(). Indexed like AppSettings::HomeLayout.
inline constexpr std::array<const wchar_t*, 10> home_layouts{L"Mist", L"XMB", L"Flix", L"Metro", L"PSFive", L"Snitch", L"Blades", L"Glassy", L"Strips", trKey(L"Gablota")};
// Gablota's ground and letters, indexed like AppSettings::ShowcaseGround and ShowcaseLetters.
inline constexpr std::array<const wchar_t*, 6> showcase_grounds{trKey(L"Noc"), trKey(L"Kolor pudełka"), trKey(L"Papier"), trKey(L"Tapeta"), trKey(L"Tło gry"), trKey(L"Jednolite")};
// AppSettings::ShowcaseColour; the first and the last are not of one colour: 0 here.
inline constexpr std::array<const wchar_t*, 6> showcase_colours{trKey(L"Z pudełka"), trKey(L"Muzeum"), trKey(L"Piasek"), trKey(L"Granat"), trKey(L"Grafit"), trKey(L"Akcent")};
inline constexpr std::array<uint32_t, 6> showcase_colour_values{0, 0xDDE4DC, 0xEFE6D3, 0x16243B, 0x18191C, 0};
inline constexpr std::array<const wchar_t*, 3> showcase_orders{trKey(L"Zwykła"), trKey(L"Od najstarszych"), trKey(L"Od najnowszych")};
inline constexpr std::array<const wchar_t*, 2> showcase_ways{trKey(L"Pionowo"), trKey(L"Poziomo")};
inline constexpr std::array<const wchar_t*, 2> showcase_letters{trKey(L"Cienkie"), trKey(L"Grube")};
inline constexpr std::array<const wchar_t*, 3> blade_shapes{trKey(L"Klasyczny"), trKey(L"Łuk gładki"), trKey(L"Prosty")};
inline constexpr std::array<const wchar_t*, 3> blade_arts{trKey(L"Plakaty"), trKey(L"Kwadraty"), trKey(L"Poziome")};
inline constexpr std::array<const wchar_t*, 3> glassy_tints{trKey(L"Ciemne szkło"), trKey(L"Neutralne"), trKey(L"Kolor okładki")};
inline constexpr int home_layout_count = static_cast<int>(home_layouts.size());
// The layout tiles of Settings, the desktop window's settings and the walkthrough are a slider:
// `visible` tiles at a time, the one cut at an edge shows there are more. Its leftmost slot
// (fractional while it glides) keeps `focus` in the middle.
inline float layoutFirst(int focus, float visible) {
    const float last = std::max(0.0f, static_cast<float>(home_layout_count) - visible);
    return std::clamp(static_cast<float>(focus) - (visible - 1.0f) * 0.5f, 0.0f, last);
}
// Tile sizes (70..130 %) and the row's height (0..24 %): thirteen stops each.
inline bool tileSize(Id id) { return id == Id::xmb_size || id == Id::psfive_size || id == Id::flix_size || id == Id::shelves_size; }
inline float tileSizeLevel(int percent) { return std::clamp((percent - 70) / 60.0f, 0.0f, 1.0f); }
inline int tileSizeAt(float level) { return 70 + 5 * static_cast<int>(std::round(std::clamp(level, 0.0f, 1.0f) * 12)); }
inline float liftLevel(int percent) { return std::clamp(percent / 24.0f, 0.0f, 1.0f); }
inline int liftAt(float level) { return 2 * static_cast<int>(std::round(std::clamp(level, 0.0f, 1.0f) * 12)); }
// Powiększenie tła (100..150 %): six stops.
inline float artworkZoomLevel(int percent) { return std::clamp((percent - 100) / 50.0f, 0.0f, 1.0f); }
inline int artworkZoomAt(float level) { return 100 + 10 * static_cast<int>(std::round(std::clamp(level, 0.0f, 1.0f) * 5)); }
// Rozmiar wskaźników (50..150 %): eleven stops.
inline float hudSizeLevel(int percent) { return std::clamp((percent - 50) / 100.0f, 0.0f, 1.0f); }
inline int hudSizeAt(float level) { return 50 + 10 * static_cast<int>(std::round(std::clamp(level, 0.0f, 1.0f) * 10)); }
// Stepped sliders: the number of positions (0 = a continuous slider).
inline int sizeSteps(Id id) { return tileSize(id) || id == Id::shelves_lift ? 13 : id == Id::companion_reply_length ? 3 : id == Id::hud_size ? 11 : id == Id::artwork_zoom ? 6 : 0; }
// Indexed like AppSettings::AcceptAction.
inline constexpr std::array<const wchar_t*, 2> accept_actions{trKey(L"Uruchom / instaluj"), trKey(L"Szczegóły")};
inline constexpr std::array<int, 4> video_delays{1, 3, 5, 10};
inline constexpr std::array<int, 6> dualsense_haptics_gains{50, 75, 100, 150, 200, 300}; // Percent.
inline constexpr std::array<int, 4> trailer_spaces{100, 250, 500, 1000}; // MB
inline constexpr std::array<int, 5> game_music_spaces{100, 250, 500, 1000, 2000}; // MB
inline constexpr std::array<int, 8> download_limits{0, 1, 2, 5, 10, 25, 50, 100}; // MB/s (System); 0 none.
inline constexpr std::array<int, 5> suspended_ram_sizes{0, 4, 8, 16, 32}; // GB of suspended games left in RAM; 0 none.
inline constexpr std::array<int, 4> studio_min_counts{1, 2, 3, 5};      // Najmniej gier of a studio.
inline constexpr std::array<const wchar_t*, 4> video_volumes{trKey(L"Wyciszony"), trKey(L"Cicho"), trKey(L"Normalnie"), trKey(L"Głośno")};
inline constexpr std::array<double, 4> video_volume_levels{0.0, 0.2, 0.45, 0.8};
// Indexed like AppSettings::GridStyle.
inline constexpr std::array<const wchar_t*, 3> grid_styles{trKey(L"Kropki"), trKey(L"Linie poziome"), trKey(L"Kratka")};
// Indexed like AppSettings::TileShape.
inline constexpr std::array<const wchar_t*, 3> tile_shapes{L"Squircle", trKey(L"Zaokrąglone"), trKey(L"Kwadratowe")};
struct CategoryInfo { const wchar_t* title; const wchar_t* description; };
// Indexed like Category.
inline constexpr auto categories = std::to_array<CategoryInfo>({
    {trKey(L"Interfejs"), trKey(L"Układ ekranu, wygląd, kolory i wygaszacz.")},
    {trKey(L"Biblioteka"), trKey(L"Platformy, kolekcje i skróty.")},
    {trKey(L"Tryb gry"), trKey(L"Start, pady, przycisk Xbox, nakładka, wstrzymywanie gier i FPS.")},
    {trKey(L"Emulacja"), trKey(L"Folder ROM-ów, emulatory i systemy.")},
    {trKey(L"Zapisy"), trKey(L"Kopie zapisów gier i emulatorów, Ludusavi i chmura.")},
#ifndef _WIN32
    {trKey(L"Zgodność"), trKey(L"Proton, Wine, prefiksy i domyślne opcje gier Windows.")},
#endif
    {trKey(L"Media i dane"), trKey(L"Okładki, filmy w tle i klucze usług.")},
    {trKey(L"Dźwięk"), trKey(L"Urządzenia audio, głośność, muzyka i dźwięki.")},
    {trKey(L"Pluginy"), trKey(L"Rozszerzenia launchera i ich ustawienia.")},
    {trKey(L"Integracje i AI"), trKey(L"Asystent, telefon, Discord, Moonlight, przeglądarka i sklepy.")},
    {trKey(L"Profile"), trKey(L"Kto korzysta z Launchme, logowanie i zasady dziecka.")},
    {trKey(L"System i pamięć"), trKey(L"Dyski, aktualizacje, język, kopia i wydajność.")}
});
// Indexed like AppSettings::HintGlyphs.
inline constexpr std::array<const wchar_t*, 4> hint_glyph_styles{trKey(L"Automatycznie"), L"Xbox", L"PlayStation", L"Nintendo"};
// Lexend (OFL, Google Fonts) travels with the program: assets/fonts/Lexend-*.ttf.
inline constexpr std::array<const wchar_t*, 5> fonts{L"SST", L"Segoe UI", L"Consolas", L"Arial", L"Lexend"};
// Indexed like AppSettings::ScreensaverStyle.
inline constexpr std::array<const wchar_t*, 2> screensaver_styles{trKey(L"Tła gier"), trKey(L"Visualizer muzyki")};
// Console colours keep their brand names in every language. After the presets each accent
// picker lists "Inny…" (Choice::custom), which opens the HSV editor (ColorEditor).
inline constexpr std::array<uint32_t, 7> accents{0, 0xEEEEEE, 0x9A9A9A, 0x52B043, 0x0070D1, 0xE60012, 0x34BEED};
inline constexpr std::array<const wchar_t*, 7> accent_names{
    trKey(L"Z okładki"), trKey(L"Biały"), trKey(L"Szary"), L"Xbox Green", L"PlayStation Blue", L"Switch Red", L"Wii Blue"};
// The colourless accent is the interface's own ink: white in the dark one, black in the light one. Its name says
// what is seen.
inline const wchar_t* accentName(const wchar_t* name, bool light) {
    const std::wstring_view text = name;
    return !light ? name : text == L"Biały" ? trKey(L"Czarny") : text == L"Biały (domyślny)" ? trKey(L"Czarny (domyślny)") : name;
}
// Interface accent always needs a concrete colour; the first entry is the default.
inline constexpr std::array<uint32_t, 6> ui_accents{0xEEEEEE, 0x9A9A9A, 0x52B043, 0x0070D1, 0xE60012, 0x34BEED};
inline constexpr std::array<const wchar_t*, 6> ui_accent_names{
    trKey(L"Biały (domyślny)"), trKey(L"Szary"), L"Xbox Green", L"PlayStation Blue", L"Switch Red", L"Wii Blue"};
// The focused button's fill: the interface accent (0) by default, white or a console colour.
// Odcień szkła (AppSettings::glass_rgb), 0: none.
inline constexpr std::array<uint32_t, 9> glass_colours{0, 0x3B82F6, 0x22C3D6, 0x3DDC84, 0x8E6CFF, 0xFF4F8B, 0xE5484D, 0xFF8A2A, 0xF5C542};
inline constexpr std::array<const wchar_t*, 9> glass_colour_names{
    trKey(L"Bez odcienia"), trKey(L"Niebieski"), trKey(L"Turkusowy"), trKey(L"Miętowy"), trKey(L"Fioletowy"), trKey(L"Różowy"), trKey(L"Czerwony"),
    trKey(L"Pomarańczowy"), trKey(L"Złoty")};
inline constexpr std::array<uint32_t, 8> button_colors{0, 0xF5F5F5, 0x0070D1, 0x52B043, 0xE60012, 0x34BEED, 0x8E6CFF, 0xFF8A2A};
inline constexpr std::array<const wchar_t*, 8> button_color_names{
    trKey(L"Jak akcent interfejsu"), trKey(L"Biały"), L"PlayStation Blue", L"Xbox Green", L"Switch Red", L"Wii Blue",
    trKey(L"Fioletowy"), trKey(L"Pomarańczowy")};
// Exit animation's vertical light trail: All games' cyan by default, the interface accent (0) or a console colour.
inline constexpr std::array<uint32_t, 9> exit_colors{0x57D1F0, 0, 0xF5F5F5, 0x0070D1, 0x52B043, 0xE60012, 0x8E6CFF, 0xFF8A2A, 0xF5C542};
inline constexpr std::array<const wchar_t*, 9> exit_color_names{
    trKey(L"Cyjan (domyślny)"), trKey(L"Jak akcent interfejsu"), trKey(L"Biały"), L"PlayStation Blue", L"Xbox Green", L"Switch Red",
    trKey(L"Fioletowy"), trKey(L"Pomarańczowy"), trKey(L"Złoty")};
// Indexed like AppSettings::HudLevel and HudCorner; the counter's words: AppSettings::hud_white first, 0 the interface accent.
inline constexpr std::array<const wchar_t*, 5> hud_levels{trKey(L"Wyłączony"), trKey(L"Tylko FPS"), trKey(L"Kompaktowy"), trKey(L"Pełny"), trKey(L"Własny")};
inline constexpr std::array<const wchar_t*, 4> hud_corners{trKey(L"Lewy górny róg"), trKey(L"Prawy górny róg"), trKey(L"Lewy dolny róg"), trKey(L"Prawy dolny róg")};
// Indexed like AppSettings::hud_layout; the short names stand in the counter's own dialog.
inline constexpr std::array<const wchar_t*, 3> hud_layouts{trKey(L"Lista (pionowo)"), trKey(L"Pasek (w jednej linii)"), trKey(L"Pasek przyklejony do krawędzi")};
inline constexpr std::array<const wchar_t*, 3> hud_layouts_short{trKey(L"Lista"), trKey(L"Pasek"), trKey(L"Przyklejony pasek")};
// Indexed like hud_font_names; the first is translated, the others are names.
inline constexpr std::array<const wchar_t*, 7> hud_fonts{trKey(L"Jak w interfejsie"), L"SST", L"Segoe UI", L"Lexend", L"Arial", L"Consolas", L"Bahnschrift"};
inline constexpr std::array<uint32_t, 7> hud_text_colors{0xF7F7F7, 0, 0x7CF29A, 0x57D1F0, 0xF5C542, 0xFF8A2A, 0xFF7AB0};
inline constexpr std::array<const wchar_t*, 7> hud_text_color_names{
    trKey(L"Biały (domyślny)"), trKey(L"Jak akcent interfejsu"), trKey(L"Zielony"), trKey(L"Cyjan"), trKey(L"Złoty"), trKey(L"Pomarańczowy"), trKey(L"Różowy")};
inline constexpr std::array<const wchar_t*, 2> boot_video_fits{trKey(L"Dopasuj"), trKey(L"Wypełnij ekran")};
// Indexed like AppSettings::ButtonIdle.
// Desktop window surface style tiles (AppSettings::desktop_glass): Szkło (the default) first.
inline constexpr std::array<const wchar_t*, 2> desktop_glass_styles{trKey(L"Szkło"), trKey(L"Klasyczny")};
// The desktop window's colours (AppSettings::desktop_theme, desktop_theme.hpp).
inline constexpr std::array<const wchar_t*, 17> desktop_themes{
    trKey(L"Grafit (domyślny)"), trKey(L"Granat"), trKey(L"Las"), trKey(L"Piasek"), trKey(L"Śliwka"),
    trKey(L"Morze"), trKey(L"Wino"), trKey(L"Indygo"), trKey(L"Czerń"),
    L"Catppuccin Mocha", L"Catppuccin Macchiato", L"Catppuccin Frappé",
    L"Tokyo Night", L"Rosé Pine", L"Nord", L"Dracula", L"Gruvbox"};
// The desktop window's accent (AppSettings::desktop_accent_rgb).
inline constexpr std::array<uint32_t, 15> desktop_accents{
    0xEEEEEE, 0xB4BEFE, 0xCBA6F7, 0xFAB387, 0xF5C2E7, 0x89DCEB,
    0xFF8A2A, 0x3DDC84, 0x3B82F6, 0x22C3D6, 0x8E6CFF, 0xFF4F8B, 0xE5484D, 0xF5C542, 0x52B043};
inline constexpr std::array<const wchar_t*, 15> desktop_accent_names{
    trKey(L"Biały (domyślny)"), trKey(L"Lawendowy"), L"Mauve", trKey(L"Brzoskwiniowy"), trKey(L"Różany"), trKey(L"Niebo"),
    trKey(L"Pomarańczowy"), trKey(L"Miętowy"), trKey(L"Niebieski"), trKey(L"Turkusowy"), trKey(L"Fioletowy"),
    trKey(L"Różowy"), trKey(L"Czerwony"), trKey(L"Złoty"), L"Xbox Green"};
inline constexpr std::array<uint32_t, 11> desktop_buttons{0, 0xF5F5F5, 0xFF8A2A, 0x3DDC84, 0x3B82F6, 0x22C3D6, 0x8E6CFF, 0xFF4F8B, 0xE5484D, 0xF5C542, 0x52B043};
inline constexpr std::array<const wchar_t*, 11> desktop_button_names{
    trKey(L"Jak akcent"), trKey(L"Biały"), trKey(L"Pomarańczowy"), trKey(L"Miętowy"), trKey(L"Niebieski"), trKey(L"Turkusowy"), trKey(L"Fioletowy"),
    trKey(L"Różowy"), trKey(L"Czerwony"), trKey(L"Złoty"), L"Xbox Green"};
inline constexpr std::array<const wchar_t*, 3> button_idles{trKey(L"Szare szkło (domyślne)"), trKey(L"W kolorze przycisku"), trKey(L"Ciemne")};
// Indexed like AppSettings::TileEntrance.
inline constexpr std::array<const wchar_t*, 3> menu_looks{trKey(L"Przy okładce"), trKey(L"Duże okno"), trKey(L"Panel z prawej")}; // Launcher::menuLook.
inline constexpr std::array<const wchar_t*, 3> menu_look_hints{trKey(L"Małe menu obok gry"), trKey(L"Na środku ekranu, z ikonami"), trKey(L"Wysuwa się z boku jak widżety")};
inline constexpr std::array<const wchar_t*, 2> corner_shapes{trKey(L"Zaokrąglone"), trKey(L"Kwadratowe")}; // AppSettings::tv_square, desktop_square.
inline constexpr std::array<const wchar_t*, 3> schemes{trKey(L"Jak w systemie"), trKey(L"Ciemne"), trKey(L"Jasne")}; // AppSettings::Scheme.
// Animacja wyłączenia: none, then AppSettings::ExitStyle.
inline constexpr std::array<const wchar_t*, 5> exit_styles{trKey(L"Brak"), trKey(L"Smuga światła"), trKey(L"Rozmazanie"), trKey(L"Gasnący telewizor"), trKey(L"Kafle")};
inline constexpr std::array<const wchar_t*, 3> tv_text_sizes{trKey(L"Zwykły"), trKey(L"Duży"), trKey(L"Bardzo duży")}; // AppSettings::tv_text.
inline constexpr std::array<const wchar_t*, 6> launch_centres{trKey(L"Logo"), trKey(L"Plakat"), trKey(L"Kwadratowa okładka"),
    trKey(L"Płyta lub kartridż"), trKey(L"Nazwa"), trKey(L"Samo tło")}; // AppSettings::LaunchCentre.
inline constexpr std::array<const wchar_t*, 5> hint_styles{trKey(L"Szklane"), trKey(L"Białe"), trKey(L"Mocne kolory"), trKey(L"Kolorowy obrys"), trKey(L"Muzealne")}; // AppSettings::HintStyle.
inline constexpr std::array<const wchar_t*, 3> hint_sizes{trKey(L"Zwykłe"), trKey(L"Większe"), trKey(L"Największe")}; // AppSettings::hint_size.
inline constexpr std::array<const wchar_t*, 3> tile_entrances{trKey(L"Powiększanie po kolei"), trKey(L"Wysuwanie z dołu"), trKey(L"Bez animacji")};
// Indexed like AppSettings::FocusGap.
inline constexpr std::array<const wchar_t*, 3> focus_gaps{trKey(L"Brak"), trKey(L"Obrys odsunięty na zewnątrz"), trKey(L"Grafika odsunięta do środka")};
// Indexed like AppSettings::SearchArt.
// Indexed like AppSettings::AchievementPlace.
inline constexpr std::array<const wchar_t*, 4> achievement_sound_names{trKey(L"Z zestawu dźwięków"), trKey(L"Dzwonki"), trKey(L"Klasyczny"), trKey(L"Brak")}; // AppSettings::AchievementSound.
inline constexpr std::array<const wchar_t*, 6> achievement_place_names{trKey(L"Prawy dolny róg"), trKey(L"Na dole pośrodku"), trKey(L"Lewy dolny róg"),
                                                                       trKey(L"Prawy górny róg"), trKey(L"Na górze pośrodku"), trKey(L"Lewy górny róg")};
// Indexed like AppSettings::ArtworkFit.
inline constexpr std::array<const wchar_t*, 3> artwork_fits{trKey(L"Automatycznie"), trKey(L"Cały obraz"), trKey(L"Wypełnij ekran")};
// Indexed like AppSettings::BackdropFade.
inline constexpr std::array<const wchar_t*, 4> backdrop_fades{trKey(L"Z dołu"), trKey(L"Z lewej"), trKey(L"Po skosie"), trKey(L"Z dołu i z lewej")};
inline constexpr std::array<const wchar_t*, 2> search_looks{trKey(L"Lista z podglądem"), trKey(L"Duże okładki")}; // AppSettings::SearchLook.
inline constexpr std::array<const wchar_t*, 3> search_arts{trKey(L"Pionowe plakaty"), trKey(L"Kwadratowe okładki"), trKey(L"Poziome kafle")};
// Indexed like AppSettings::OverlayKey and AppSettings::OverlayPad.
inline constexpr std::array<const wchar_t*, 5> overlay_keys{L"Shift+Tab", L"Ctrl+Tab", L"Shift+F1", L"Ctrl+Shift+O", trKey(L"Wyłączony")};
inline constexpr std::array<const wchar_t*, 3> overlay_pads{L"Guide / PS", L"View + Menu", L"L3 + R3"};
// Indexed like AppSettings::OverlayStyle.
inline constexpr std::array<const wchar_t*, 2> overlay_styles{trKey(L"Kółka"), trKey(L"Szklany pasek")};
inline constexpr std::array<const wchar_t*, 2> device_menus{trKey(L"Kompaktowe"), trKey(L"Pełnoekranowe")};
// Indexed like AppSettings::ScreenshotKey and AppSettings::ScreenshotPad.
inline constexpr std::array<const wchar_t*, 6> screenshot_keys{L"Alt+F12", L"F12", L"Ctrl+Shift+S", L"Alt+S", L"Print Screen", trKey(L"Wyłączony")};
inline constexpr std::array<const wchar_t*, 5> screenshot_pads{L"Guide + RB", L"Guide + RT", L"View + RB", L"LB + RB + View", trKey(L"Wyłączony")};
inline constexpr std::array<const wchar_t*, 2> screenshot_formats{L"PNG", L"JPEG (92%)"};
// Indexed like AppSettings::HomeTiles.
inline constexpr std::array<const wchar_t*, 3> home_tops{trKey(L"Kategorie"), trKey(L"Zakładki"), trKey(L"Nic")}; // AppSettings::HomeTop.
inline constexpr std::array<const wchar_t*, 3> home_tile_places{trKey(L"Jak w układzie"), trKey(L"Na początku rzędu"), trKey(L"Na końcu rzędu")};
struct Choice { std::wstring label; uint32_t color = 0; bool custom = false; std::wstring key; std::wstring detail = {}; }; // detail: a line under it (Control::pictures).

// "Inny…" colour: hue (0..360), saturation and value (0..1) edited with three sliders.
// focus: 0..2 the sliders, 3 the Save button.
struct ColorEditor {
    bool open = false;
    Id target = Id::ui_accent;
    std::wstring title;
    float hue = 0, saturation = 0, value = 1;
    int focus = 0;
    bool dragging = false;
    // focus: the three sliders, then Save (right) and Cancel (left) on the bottom line.
    static constexpr int sliders = 3, save = 3, cancel = 4;
    static uint32_t rgb(float hue, float saturation, float value) {
        hue = std::fmod(std::fmod(hue, 360.0f) + 360.0f, 360.0f);
        saturation = std::clamp(saturation, 0.0f, 1.0f); value = std::clamp(value, 0.0f, 1.0f);
        const float c = value * saturation, h = hue / 60.0f, x = c * (1 - std::fabs(std::fmod(h, 2.0f) - 1)), m = value - c;
        float r = 0, g = 0, b = 0;
        switch (static_cast<int>(h)) {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
        }
        const auto byte = [](float channel) { return static_cast<uint32_t>(std::lround(std::clamp(channel, 0.0f, 1.0f) * 255)); };
        return byte(r + m) << 16 | byte(g + m) << 8 | byte(b + m);
    }
    uint32_t rgb() const { return rgb(hue, saturation, value); }
    void set(uint32_t color) {
        const float r = ((color >> 16) & 255) / 255.0f, g = ((color >> 8) & 255) / 255.0f, b = (color & 255) / 255.0f;
        const float high = std::max({r, g, b}), low = std::min({r, g, b}), delta = high - low;
        value = high;
        saturation = high > 0 ? delta / high : 0;
        if (delta <= 0) return; // Grey: keep the previous hue, so the slider does not jump.
        hue = high == r ? 60 * std::fmod((g - b) / delta, 6.0f) : high == g ? 60 * ((b - r) / delta + 2) : 60 * ((r - g) / delta + 4);
        if (hue < 0) hue += 360;
    }
    // Normalised slider position and its inverse.
    float level(int slider) const { return slider == 0 ? hue / 360.0f : slider == 1 ? saturation : value; }
    void setLevel(int slider, float level) {
        level = std::clamp(level, 0.0f, 1.0f);
        if (slider == 0) hue = std::min(level * 360.0f, 359.0f); else if (slider == 1) saturation = level; else value = level;
    }
    // One press of Left/Right: 6° of hue, 5% of saturation or value.
    void step(int slider, int amount) {
        if (slider == 0) hue = std::clamp(std::round(hue / 6.0f) * 6.0f + amount * 6.0f, 0.0f, 359.0f);
        else setLevel(slider, std::round(level(slider) * 20.0f + amount) / 20.0f);
    }
};
// One tile of a Control::sources or Control::pads row.
// sources: caption "Odtwarzanie"/"Nagrywanie", title the default device, level its volume (-1 unknown),
//          choices every device of that direction (Choice::key = endpoint ID), choice the default one.
// pads:    title the pad's name, value its connection and battery, picture its family; key the
//          Bluetooth address for Połącz/Rozłącz (action), empty = the "Sparuj kontroler" tile.
struct Tile {
    std::wstring caption, title, value, key, pad_id;
    devices::Picture picture = devices::Picture::none;
    float level = -1;
    std::optional<int> battery;
    std::optional<uint32_t> led_color;
    int player_index = 0;
    bool muted = false, input = false, connected = true, pair = false, charging = false;
    std::wstring action; // Button caption; empty: the tile has no action.
    std::vector<Choice> choices;
    int choice = 0;
    devices::ReportTiming timing;
};
// A big tile with a picture at its left, what is chosen in a pill and one button (Renderer::drawFeaturedTile).
enum class Featured { none, studio, companion, phone, lan_transfer };
struct Row {
    Id id;
    Control control;
    std::wstring title, description, value;
    bool checked = false;
    float level = 0; // Normalized slider position.
    std::vector<Choice> choices;
    int choice = 0;
    GameSource source = GameSource::steam;
    std::string key; // Id::custom_game / drm_game: the game's ID; Id::drm_root: the folder (UTF-8).
    bool locked = false; // Shown in its current state; the switch does not change.
    bool lifted = false; // Picked up to be moved (Ekran główny i kolekcje): a thick accent frame, the reorder mark.
    bool faded = false;  // Shown nowhere (a hidden home row): its title dimmed, still focused and opened as any row.
    std::string plugin_setting; // Plugin setting/contribution ID; key identifies its owner.
    std::vector<std::wstring> tags;
    // Nonempty: a section heading drawn above this row (Layout::section_gap). Headings are never
    // focused; navigation moves between rows as before.
    std::wstring section;
    std::vector<Tile> tiles; // Control::sources and Control::pads.
    Page page = Page::plugin; // Control::page: the page it opens.
    // More than two: the description wraps to this many lines and the row grows to fit them.
    int lines = 0;
    // Nested under an open Control::fold heading: drawn inset by this many steps.
    int indent = 0;
    // One line (the title, `detail` under it) while another row has the focus; the focused row grows to
    // show its description (Layout::of, settings_sheet::Layout::of).
    bool dense = false;
    std::wstring detail; // Dense rows: what it sets ("PROTON_DXVK_LOWLATENCY=1").
    // A pill before the controls ("Ta gra": the game's own value, not the default's). With `reset`
    // (what goes back to the default) it is a button: a click, Delete or the pad's X.
    std::wstring badge;
    std::string reset;
    bool badge_danger = false; // Destructive pill button (red tint + trash glyph: Odinstaluj / Usuń pliki).
    bool to_trash = false;     // badge_danger: the files go to the Recycle Bin, nothing is uninstalled.
    // Control::action whose button removes something: the same red bin, and a red "Potwierdź" in its place once
    // pressed (Launcher::settingsRemoves).
    bool removes = false;
    Featured featured = Featured::none;
    std::wstring logo; // Emulacja's systems: their logo's file in assets/systems (src/library/system_logos.hpp).
    std::string app;    // Aplikacje: the app whose mark stands before its name (src/library/app_marks.hpp; its id or its name).
    std::string avatar; // Profile: the person's picture (res/avatars, without ".png").
    float progress = -1; // 0..1: total fill bar under the row's text; negative: none.
    float progress_secondary = -1; // 0..1: accent overlay segment inside the bar (e.g. Launchme games share of a drive).
    wchar_t icon = 0; // A picture in a small tile before the text (a drive, a section of the launch options).
    std::shared_ptr<const Hero> hero; // The page's first row: the head over it (settings_hero.hpp).
    int cover_slot = -1; // Index into Renderer::storage_covers_ for square game thumbnails in Storage rows.
    // The list a picker shows for this row: its choices, or those of the focused source tile.
    const std::vector<Choice>& pickList(int tile) const {
        if (control == Control::sources && !tiles.empty()) return tiles[std::clamp(tile, 0, static_cast<int>(tiles.size()) - 1)].choices;
        return choices;
    }
    int picked(int tile) const {
        if (control == Control::sources && !tiles.empty()) return tiles[std::clamp(tile, 0, static_cast<int>(tiles.size()) - 1)].choice;
        return choice;
    }
    const std::wstring& pickTitle(int tile) const {
        if (control == Control::sources && !tiles.empty()) return tiles[std::clamp(tile, 0, static_cast<int>(tiles.size()) - 1)].caption;
        return title;
    }
    // Rows whose editing state is a picker of choices.
    bool picker() const { return control == Control::choice || control == Control::sources; }
    bool pictures() const { return id == Id::profile_avatar; } // Of those, the one that shows pictures in a grid (PictureGrid).
};

// Biblioteka → Emulacja's tile among the platforms: their icon column and a cog (Opcje) in place of a chevron.
inline bool optionsTile(const Row& row) { return row.control == Control::page && row.id == Id::page && row.page == Page::emulation; }

// A row's identity: rows of one kind (DRM-free folders, collections, plugin settings, page tiles)
// are told apart by their key, source and plugin setting.
struct RowRef {
    Id id = Id::font;
    GameSource source = GameSource::steam;
    std::string key, setting;
    static RowRef of(const Row& row) { return {row.id, row.source, row.key, row.plugin_setting}; }
    bool matches(const Row& row) const { return row.id == id && row.source == source && row.key == key && row.plugin_setting == setting; }
};
// One open page: what it shows (plugin: its ID in key; platform: the GameSource in value) and the
// place in its parent's list it was opened from, restored by Back.
struct PageFrame {
    Page page = Page::plugin;
    std::string key;
    int value = 0;
    int parent_row = 0;
    float parent_scroll = 0;
    std::optional<RowRef> opener; // Found again by identity when the page closes.
};

// The categories the person playing may not open (a bit each; Launcher::profileClosedCategories): they are left out
// of the rail in both windows, and the ones after them move up.
inline uint32_t closed_categories = 0;
inline bool categoryOpen(int index) { return index >= 0 && index < static_cast<int>(categories.size()) && !(closed_categories >> index & 1u); }
// The place of a category in the rail: how many open ones are above it.
inline int categorySlot(int index) {
    int slot = 0;
    for (int i = 0; i < index; ++i) slot += categoryOpen(i);
    return slot;
}
// The next open category that way; the same one when there is none.
inline int nextCategory(int index, int step) {
    for (int i = index + step; i >= 0 && i < static_cast<int>(categories.size()); i += step) if (categoryOpen(i)) return i;
    return index;
}

struct State {
    int category = 0;
    bool options = false;
    bool editing = false;
    int choice = 0;
    // The desktop window's open list: its first shown choice (-1: around `choice`, as it opens). The pointer
    // moves `choice` within it and the wheel scrolls it, so the list never slides from under the pointer.
    int choice_first = -1;
    int subcontrol = 0;
    // Up from the first category or the first nested row reaches its column's Back button.
    bool back_focused = false;
    bool page_back_focused = false;
    bool icons_top = false; // Ikony na górze: the categories are a row of tiles over the list.
    // Pages opened from the category's rows, innermost last; empty: the category's own list.
    std::vector<PageFrame> pages;
    // Set when a page closes: the row it was opened from, focused by the next rebuild of the rows.
    std::optional<RowRef> reopen;
    // The focused tile of a Control::sources / Control::pads row.
    int tile = 0;
    std::array<int, categories.size()> selected{};
    std::array<float, categories.size()> scroll{};
    int row() const { return selected[category]; }
    float offset() const { return scroll[category]; }
    bool backFocused() const { return back_focused && !options; }
    bool pageBackFocused() const { return page_back_focused && !options && subpage(); }
    // A page opened from a row of its category (its rows replace the category's list).
    bool subpage() const { return !pages.empty(); }
    const PageFrame* top() const { return pages.empty() ? nullptr : &pages.back(); }
    bool in(Page page) const {
        return std::any_of(pages.begin(), pages.end(), [&](const PageFrame& frame) { return frame.page == page; });
    }
    bool at(Page page) const { return !pages.empty() && pages.back().page == page; }
    // The plugin whose options page is open; empty: the plugin list.
    std::string plugin() const {
        for (const auto& frame : pages) if (frame.page == Page::plugin) return frame.key;
        return {};
    }
    // The PC platform whose page is open (also under its DRM-free game list); empty: the overview.
    std::optional<GameSource> platform() const {
        for (const auto& frame : pages) if (frame.page == Page::platform) return static_cast<GameSource>(frame.value);
        return std::nullopt;
    }
    // Opens a page from the focused row: its list starts at the first row.
    void open(Page page, std::string key = {}, int value = 0, std::optional<RowRef> opener = std::nullopt) {
        pages.push_back({page, std::move(key), value, row(), offset(), std::move(opener)});
        selected[category] = 0; scroll[category] = 0;
        options = true; back_focused = page_back_focused = editing = false; subcontrol = 0;
        reopen.reset();
    }
    // Back from the innermost page to the row it was opened from.
    void close() {
        if (pages.empty()) return;
        auto frame = std::move(pages.back());
        pages.pop_back();
        selected[category] = frame.parent_row; scroll[category] = frame.parent_scroll;
        reopen = std::move(frame.opener);
        back_focused = page_back_focused = editing = false; options = true; subcontrol = 0;
    }
    // Closes `page` and every page opened from it; false when it is not open.
    bool close(Page page) {
        if (!in(page)) return false;
        while (!pages.empty()) { const bool last = pages.back().page == page; close(); if (last) break; }
        return true;
    }
    // Back to the category's own list at the place the outermost page was opened from.
    void closeAll() {
        while (!pages.empty()) close();
        reopen.reset();
    }
    void clamp(int count) { selected[category] = std::clamp(row(), 0, std::max(0, count - 1)); }
    void selectCategory(int index) {
        closeAll();
        category = std::clamp(index, 0, static_cast<int>(categories.size()) - 1);
        if (!categoryOpen(category)) category = static_cast<int>(Category::profiles);
        options = editing = back_focused = page_back_focused = false;
        subcontrol = 0;
        tile = 0;
    }
    void move(int amount, int rows) {
        if (pageBackFocused()) {
            if (amount > 0) enter(rows);
            return;
        }
        if (options) {
            if (amount < 0 && row() == 0 && subpage()) {
                options = false;
                page_back_focused = true;
                subcontrol = 0;
            } else { selected[category] += amount; clamp(rows); }
            return;
        }
        if (back_focused) { if (amount > 0) back_focused = false; return; } // Down returns to the first category.
        int next = nextCategory(category, amount < 0 ? -1 : 1);
        if (amount < 0 && next == category) { back_focused = true; return; }  // Up from the first one: Back at the top.
        for (int left = std::abs(amount) - 1; left > 0; --left) next = nextCategory(next, amount < 0 ? -1 : 1); // PageUp, PageDown.
        selectCategory(next);
    }
    void enter(int count) { if (count > 0) { options = true; back_focused = page_back_focused = false; subcontrol = 0; clamp(count); } }
    // False means the caller should leave Settings. Back never changes a value.
    bool back() {
        if (editing) { editing = false; return true; }
        if (options) { options = false; subcontrol = 0; return true; }
        return false;
    }
};

struct Rect {
    float left, top, right, bottom;
    bool contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
};

// A profile's picture is chosen from all of them at once, in the middle of the screen or window.
struct PictureGrid {
    float width = 0, height = 0;
    int count = 0;
    bool desktop = false;
    static constexpr int columns = 10;
    static constexpr float head = 72, edge = 28;
    int rows() const { return (std::max(1, count) + columns - 1) / columns; }
    float pitch() const {
        return std::max(28.0f, std::min({desktop ? 64.0f : 92.0f, (width - 48 - 2 * edge) / static_cast<float>(columns), (height - 48 - head - edge) / static_cast<float>(rows())}));
    }
    Rect panel() const {
        const float w = pitch() * static_cast<float>(columns) + 2 * edge, h = head + pitch() * static_cast<float>(rows()) + edge;
        return {(width - w) * 0.5f, (height - h) * 0.5f, (width + w) * 0.5f, (height + h) * 0.5f};
    }
    Rect cell(int index) const {
        const auto p = panel();
        const float step = pitch(), inset = step * 0.07f, x = p.left + edge + step * static_cast<float>(index % columns), y = p.top + head + step * static_cast<float>(index / columns);
        return {x + inset, y + inset, x + step - inset, y + step - inset};
    }
    int hit(float x, float y) const {
        for (int i = 0; i < count; ++i) if (cell(i).contains(x, y)) return i;
        return -1;
    }
    // Up and down keep the column; the last, shorter row takes its last picture.
    int moved(int from, int across, int down) const {
        const int to = from + across + down * columns;
        if (to >= 0 && to < count) return to;
        return down > 0 && from / columns < rows() - 1 ? count - 1 : from;
    }
};

// One-shot preview. Repeated mouse moves inside the same tile never restart it;
// leaving and entering again (or changing keyboard/pad focus) does.
struct LayoutPreview {
    int option = -1;
    uint64_t started = 0;
    bool final_frame = false;
    void focus(int next, uint64_t now) {
        if (next == option) return;
        option = next; started = now; final_frame = next >= 0;
    }
    float seconds(uint64_t now) const { return option < 0 ? 0 : std::min(2.0f, static_cast<float>(now >= started ? now - started : 0) / 1000.0f); }
    bool tick(uint64_t now) {
        if (option < 0) return false;
        if (seconds(now) < 2) return true;
        const bool draw = final_frame; final_frame = false; return draw;
    }
};

// Geometry is shared by rendering, pointer hit testing and focus scrolling.
// Header: a page opened from a category has its heading (its capitals start at heading_cap_top) with the way back
// under it. A category's own list has none: the lit category beside it says the same, so its rows start at the
// top, level with the rail's. Every row control is centred on the row's centre line.
struct Layout {
    float width, height;
    // The page's first row of previews or tiles (home layouts, the companions, sound sources or the
    // controller gallery), -1 none.
    int layout_index = -1;
    bool compact = false; // Thin rows of a long list (DRM-free games).
    std::vector<int> sections; // Rows with a section heading (or its room) above them, ascending (Row::section).
    // Every row taller or shorter than row_height (previews, tiles, a long description, a dense row
    // without the focus) with its height, ascending.
    std::vector<std::pair<int, float>> talls;
    static constexpr float row_height = 102, row_step = 120, row_center = row_height * 0.5f;
    static constexpr float compact_height = 70, compact_step = 82;
    static constexpr float button_height = 44, button_radius = 8, layout_height = 304;
    static constexpr float sources_height = 178, pads_height = 252, tile_gap = 16, pad_tile_width = 216, avatar_height = 330, pictures_height = 382;
    float tall_height = layout_height;
    float head = 0; // Taken by the page's head over the first row (Row::hero), with the room above it.
    float head_top = 0; // That room: a category's own list starts level with the rail's first.
    bool import_help = false;
    // The categories along the top: the row slides so that the open one (`category`) stays in the middle.
    bool icons_top = false, subpage = false;
    int category = 0;
    static constexpr float top_offset = 146, top_tile = 188, top_step = 200, top_tile_top = 98, top_tile_height = 110;
    float side() const { return std::max(57.0f, (width - 1240) * 0.5f); }
    float topScroll() const {
        const float total = static_cast<float>(categorySlot(static_cast<int>(categories.size()))) * top_step - (top_step - top_tile), room = width - 2 * 57;
        if (total <= room) return (total - room) * 0.5f; // All of them, centred.
        return std::clamp(static_cast<float>(categorySlot(category)) * top_step - (room - top_tile) * 0.5f, 0.0f, total - room);
    }
    float headingCap() const { return heading_cap_top + (icons_top ? top_offset : 0); }
    static float tallHeight(Control control) {
        return control == Control::sources ? sources_height : control == Control::pads ? pads_height : control == Control::avatar ? avatar_height : control == Control::pictures ? pictures_height : layout_height;
    }
    static bool tall(Control control) { return control == Control::layout || control == Control::avatar || control == Control::pictures || tiled(control); }
    // One more line of a description (Row::lines) beyond the two every row has room for.
    static constexpr float description_line = 22;
    static constexpr float featured_height = 184;
    // focused: a dense row (Row::dense) shows its description only then.
    static float rowHeightOf(const Row& row, bool focused = true) {
        if (row.featured != Featured::none) return featured_height;
        if (tall(row.control)) return tallHeight(row.control);
        if (row.dense && !focused) return compact_height;
        return row.lines > 2 ? row_height + (row.lines - 2) * description_line : row_height;
    }
    // A row's badge (Row::badge), before its controls; a button when the row has Row::reset.
    static bool isIconBadge(const Row& item) { return item.badge_danger && item.badge == L"\uE74D"; }
    static bool hasDangerBadge(const Row& item) { return item.badge_danger && !item.reset.empty() && !item.badge.empty(); }
    static bool removeAsked(const Row& item) { return item.removes && item.value == tr(L"Potwierdź"); }
    static constexpr float bin_width = 48, confirm_width = 156; // A bin, and "Potwierdź" in its place.
    Rect badge(int index, float scroll, Control control) const {
        const auto r = row(index, scroll);
        const float y = middle(r), right = controlsLeft(control) - (control == Control::toggle ? 12.0f : 16.0f);
        return {right - 132, y - 17, right, y + 17};
    }
    static float badgeExtra(const Row& item) { return item.badge.size() > 13 ? 28.0f : 0.0f; } // "Eksperymentalne"
    Rect badge(int index, float scroll, const Row& item) const {
        if (item.badge_danger) {
            const auto r = row(index, scroll);
            const float y = middle(r), right = r.right - 24.0f;
            const float w = isIconBadge(item) ? bin_width : confirm_width;
            return {right - w, y - 22.0f, right, y + 22.0f};
        }
        auto one = badge(index, scroll, item.control);
        one.left -= badgeExtra(item);
        return one;
    }
    static constexpr float badge_space = 148; // What a badge takes from the row's text.
    static constexpr float heading_cap_top = 90, described_top = 186, rail_top = 156;
    static constexpr float footer_logo = 36; // System's logo on the hints line.
    // Extra space above a row that starts a section; its heading is centred section_label above the row.
    static constexpr float section_gap = 78, section_label = 34;
    static constexpr float first_top = rail_top - section_gap; // A category's own list: its first row level with the rail's first.
    // Without the rows: the Interfejs layout preview is its second row, under Gotowy wygląd (settings_rows_appearance.cpp).
    static Layout of(float width, float height, int category) {
        Layout result{width, height};
        if (category == static_cast<int>(Category::appearance)) { result.layout_index = 1; result.talls = {{1, layout_height}}; }
        return result;
    }
    // The page currently shown by `state` (plugin list, compact DRM-free game list).
    static Layout of(float width, float height, const State& state) {
        auto result = of(width, height, state.category);
        result.icons_top = state.icons_top; result.category = state.category; result.subpage = state.subpage();
        result.compact = state.at(Page::drm_games);
        if (state.subpage()) { result.layout_index = -1; result.talls.clear(); }
        return result;
    }
    // The same page with its section headings and tall rows taken from `rows`.
    static Layout of(float width, float height, const State& state, const std::vector<Row>& rows) {
        auto result = of(width, height, state);
        result.import_help = state.row() >= 0 && state.row() < static_cast<int>(rows.size()) && rows[state.row()].id == Id::companion_import_folder;
        result.layout_index = -1;
        result.talls.clear();
        if (!rows.empty() && rows.front().hero) {
            result.head_top = result.subpage || result.icons_top ? 0 : section_gap;
            result.head = result.head_top + rows.front().hero->height(true) + Hero::gap;
        }
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            if (!result.compact) {
                const float h = rowHeightOf(rows[i], state.options && state.row() == i);
                if (h != row_height) result.talls.push_back({i, h});
                if (tall(rows[i].control) && result.layout_index < 0) { result.layout_index = i; result.tall_height = h; }
            }
            // A category's list without a heading over its first row still starts level with the rail's first.
            if (!rows[i].section.empty() || (i == 0 && !result.subpage && !result.icons_top && !rows[i].hero)) result.sections.push_back(i);
        }
        return result;
    }
    bool sectionStart(int index) const { return std::binary_search(sections.begin(), sections.end(), index); }
    float sectionOffset(int index) const {
        return static_cast<float>(std::upper_bound(sections.begin(), sections.end(), index) - sections.begin()) * section_gap;
    }
    float rowStep() const { return compact ? compact_step : row_step; }
    static float middle(const Rect& r) { return (r.top + r.bottom) * 0.5f; }
    float listTop() const {
        if (!subpage) return icons_top ? top_tile_top + top_tile_height + 8 : first_top;
        return described_top + (icons_top ? top_offset : 0);
    }
    float railRight() const { return std::clamp(width * 0.255f, 326.0f, 374.0f); }
    float contentLeft() const { return icons_top ? side() : railRight() + 56; }
    float contentRight() const { return width - (icons_top ? side() : 64); }
    // The hints start 53 units above the bottom. Keep a small gap below the last visible row.
    float listBottom() const { return height - 72; }
    Rect rail(int index) const { return {56, rail_top + index * 74, railRight() - 22, rail_top + 64 + index * 74}; }
    // Settings' categories down the rail: comfortably spaced across the full rail height
    // (Back sits above the rail, not below it).
    float categoryStep() const {
        const int count = categorySlot(static_cast<int>(categories.size()));
        if (count <= 1) return 70.0f;
        const float bottom_margin = height < 800.0f ? 28.0f : 44.0f;
        const float max_pill = height < 800.0f ? 42.0f : 52.0f;
        return std::min(70.0f, (height - bottom_margin - rail_top - max_pill) / static_cast<float>(count - 1));
    }
    Rect categoryRail(int index) const {
        if (icons_top) { const float x = 57 + static_cast<float>(categorySlot(index)) * top_step - topScroll(); return {x, top_tile_top, x + top_tile, top_tile_top + top_tile_height}; }
        const float step = categoryStep();
        const float max_pill = height < 800.0f ? 42.0f : 52.0f;
        const float gap = height < 800.0f ? 8.0f : 12.0f;
        const float pill = std::min(max_pill, std::max(28.0f, step - gap));
        const float top = rail_top + static_cast<float>(categorySlot(index)) * step;
        return {56, top, railRight() - 22, top + pill};
    }
    // Back: a glass dot level with the heading (the rail's pill glides up onto it); backBar is the line at the bottom the file browser's buttons use.
    Rect backButton() const { return icons_top ? Rect{57, 34, 97, 74} : Rect{56, 86, 92, 122}; }
    Rect pageBack() const { const float y = 84 + (icons_top ? top_offset : 0); return {contentLeft(), y, contentLeft() + 42, y + 42}; }
    Rect backBar() const { return {56, height - 110, railRight() - 22, height - 62}; }
    Rect saveStatus() const { return {contentLeft(), height - 55, contentLeft() + 340, height - 13}; }
    Rect hero(float scroll) const { return {contentLeft(), listTop() + head_top - scroll, contentRight(), listTop() - scroll + head - Hero::gap}; }
    Rect row(int index, float scroll) const {
        const float y = listTop() + rowOffset(index) - scroll;
        return {contentLeft(), y, contentRight(), y + rowHeight(index)};
    }
    float rowHeight(int index) const {
        if (compact) return compact_height;
        for (const auto& [row, tall] : talls) if (row == index) return tall;
        return row_height;
    }
    float rowOffset(int index) const {
        float extra = 0;
        for (const auto& [row, tall] : talls) if (row < index) extra += tall - row_height;
        return head + index * rowStep() + extra + sectionOffset(index);
    }
    // Tiles of a Control::sources row (two halves) or Control::pads row (a sliding gallery whose
    // `focus` tile stays in view). Shared by drawing, clicks and the focus frame.
    int visibleTiles(Control control, int count) const {
        if (control == Control::sources) return count;
        return std::max(1, static_cast<int>((contentRight() - contentLeft() + tile_gap) / (pad_tile_width + tile_gap)));
    }
    int firstTile(Control control, int count, int focus) const {
        const int visible = visibleTiles(control, count);
        return count <= visible ? 0 : std::clamp(focus - visible / 2, 0, count - visible);
    }
    Rect tile(int index, float scroll, Control control, int which, int count, int focus) const {
        const auto r = row(index, scroll);
        if (control == Control::sources) {
            const int n = std::max(1, count);
            const float w = (r.right - r.left - tile_gap * (n - 1)) / n, left = r.left + which * (w + tile_gap);
            return {left, r.top, left + w, r.bottom};
        }
        const float left = r.left + (which - firstTile(control, count, focus)) * (pad_tile_width + tile_gap);
        return {left, r.top, left + pad_tile_width, r.bottom};
    }
    int hitTile(int index, float scroll, Control control, int count, int focus, float x, float y) const {
        const int first = firstTile(control, count, focus), end = std::min(count, first + visibleTiles(control, count));
        for (int i = first; i < end; ++i) if (tile(index, scroll, control, i, count, focus).contains(x, y)) return i;
        return -1;
    }
    Rect field(int index, float scroll) const { const auto r = row(index, scroll); const float y = middle(r); return {r.right - 324, y - 22, r.right - 24, y + 22}; }
    Rect actionButton(int index, float scroll) const { auto r = field(index, scroll); r.left = r.right - 176; return r; }
    static float actionWidth(const Row& item) { return std::clamp(46.0f + 9.2f * static_cast<float>(item.value.size()), 176.0f, 300.0f); }
    Rect actionButton(int index, float scroll, const Row& item) const {
        if (hasDangerBadge(item)) {
            const auto b = badge(index, scroll, item);
            const float right = b.left - 12.0f;
            return {right - 156.0f, b.top, right, b.bottom};
        }
        auto r = actionButton(index, scroll);
        if (item.removes) { r.left = r.right - (removeAsked(item) ? confirm_width : bin_width); return r; }
        r.left = r.right - actionWidth(item); // A longer value gets a wider button, as far as a choice's field.
        return r;
    }
    // "Odinstaluj" at the end of a plugin's row moves the rest of its controls to the left.
    static float dangerRoom(const Row& item) { return hasDangerBadge(item) ? (isIconBadge(item) ? bin_width : confirm_width) + 12.0f : 0.0f; }
    static constexpr float options_controls = 324; // A switch with its word and the options' button, from the row's right edge.
    Rect pluginCog(int index, float scroll, const Row& item) const {
        const auto r = row(index, scroll);
        const float y = middle(r), right = r.right - 24 - dangerRoom(item);
        return {right - 48, y - 22, right, y + 22};
    }
    // Left edge of a row's right-hand controls; the row's title and description end before it.
    float controlsLeft(Control control) const {
        const float right = contentRight();
        switch (control) {
        case Control::slider: return right - 400;     // Value readout, then − track +.
        case Control::toggle: return right - 206;     // State label, then the switch.
        case Control::platform: return right - 440;   // State label, switch, then the connect button.
        case Control::layout: case Control::avatar: case Control::pictures: return contentLeft() + 24;
        case Control::count: return right - 220;      // The number, then a chevron.
        case Control::page: case Control::fold: return right - 300; // A short summary, then a chevron.
        default: return right - 324;
        }
    }
    Rect minus(int index, float scroll) const {
        const auto r = row(index, scroll); const float y = middle(r);
        return {r.right - 306, y - 22, r.right - 262, y + 22};
    }
    Rect plus(int index, float scroll) const {
        const auto r = row(index, scroll); const float y = middle(r);
        return {r.right - 68, y - 22, r.right - 24, y + 22};
    }
    Rect track(int index, float scroll) const {
        const auto r = row(index, scroll); const float y = middle(r);
        return {r.right - 247, y - 16, r.right - 77, y + 16};
    }
    // Slider value readout, right-aligned just before the minus button (drawn only).
    Rect sliderValue(int index, float scroll) const {
        const auto m = minus(index, scroll);
        return {m.left - 84, m.top, m.left - 12, m.bottom};
    }
    // Preview tile of a Control::layout row; option 0 is left. The large row (Interfejs) is a slider of
    // layout_visible tiles; `first` is its leftmost slot (layoutFirstOf, gliding in the renderer).
    static constexpr float layout_tile = 136, layout_step = 148, layout_visible = 3.6f;
    Rect layoutOption(int index, float scroll, int option, float first = 0) const {
        const auto r = row(index, scroll);
        if (index == layout_index) {
            const float pitch = (r.right - r.left - 48 + 16) / layout_visible;
            const float left = r.left + 24 + (static_cast<float>(option) - first) * pitch;
            return {left, r.top + 84, left + pitch - 16, r.bottom - 20};
        }
        const float step = std::min(layout_step, (r.right - r.left - 48 + layout_step - layout_tile) / home_layout_count);
        const float right = r.right - 24 - (home_layout_count - 1 - option) * step;
        return {right - (step - (layout_step - layout_tile)), r.top + 10, right, r.bottom - 10};
    }
    // Where the layout slider shows its tiles: the renderer clips to it, a pointer outside it hits none.
    Rect layoutBand(int index, float scroll) const {
        const auto r = row(index, scroll);
        return index == layout_index ? Rect{r.left + 18, r.top + 70, r.right - 18, r.bottom - 8} : r;
    }
    // One of `count` pictures of a Control::pictures row: 16:9 with its words under it.
    Rect picture(int index, float scroll, int which, int count) const {
        const auto r = row(index, scroll);
        constexpr float gap = 24;
        const float w = std::min((r.right - r.left - 48 - gap * static_cast<float>(count - 1)) / static_cast<float>(std::max(1, count)), 392.0f), left = r.left + 24 + static_cast<float>(which) * (w + gap);
        return {left, r.top + 88, left + w, r.bottom - 14};
    }
    float layoutFirstOf(int index, int choice) const { return index == layout_index ? layoutFirst(choice, layout_visible) : 0.0f; }
    // A Control::avatar row: a slider of the companions' cards under its title, up to three at a
    // time; `first` is the leftmost one shown (avatarFirst). A card out of view is empty.
    static constexpr int avatar_visible = 3;
    static int avatarFirst(int choice, int count) { return std::clamp(choice - 1, 0, std::max(0, count - avatar_visible)); }
    Rect avatarOption(int index, float scroll, int option, int count, int first) const {
        const auto r = row(index, scroll);
        const int visible = std::clamp(count, 1, avatar_visible), slot = option - first;
        if (slot < 0 || slot >= visible) return {};
        const float w = (r.right - r.left - 48 - 16.0f * static_cast<float>(visible - 1)) / static_cast<float>(visible);
        const float left = r.left + 24 + static_cast<float>(slot) * (w + 16);
        return {left, r.top + 84, left + w, r.bottom - 20};
    }
    // The same card while the slider glides: `first` fractional, a card partly in view kept (the
    // renderer clips the band). Empty: wholly out of view.
    Rect avatarSlide(int index, float scroll, int option, int count, float first) const {
        const auto r = row(index, scroll);
        const int visible = std::clamp(count, 1, avatar_visible);
        const float slot = static_cast<float>(option) - first;
        if (slot <= -1 || slot >= static_cast<float>(visible)) return {};
        const float w = (r.right - r.left - 48 - 16.0f * static_cast<float>(visible - 1)) / static_cast<float>(visible);
        const float left = r.left + 24 + slot * (w + 16);
        return {left, r.top + 84, left + w, r.bottom - 20};
    }
    Rect connect(int index, float scroll) const {
        return actionButton(index, scroll);
    }
    int hitRail(float x, float y, std::optional<float> scroll = {}) const {
        if (icons_top && scroll) x += *scroll - topScroll();
        for (int i = 0; i < static_cast<int>(categories.size()); ++i) if (categoryOpen(i) && categoryRail(i).contains(x, y)) return i;
        return -1;
    }
    int hitRow(float x, float y, int count, float scroll) const {
        if (y < listTop() || y >= listBottom()) return -1;
        if (head > 0 || !sections.empty() || talls.size() > 1 || (talls.size() == 1 && talls.front().first != layout_index)) {
            // Headings or several tall rows between rows: a short list, found by its rectangles.
            for (int i = 0; i < count; ++i) if (row(i, scroll).contains(x, y)) return i;
            return -1;
        }
        float local = y - listTop() + scroll;
        if (layout_index >= 0 && local >= layout_index * row_step) {
            if (local < layout_index * row_step + tall_height)
                return layout_index < count && row(layout_index, scroll).contains(x, y) ? layout_index : -1;
            local -= tall_height - row_height;
        }
        const int index = static_cast<int>(std::floor(local / rowStep()));
        return index >= 0 && index < count && row(index, scroll).contains(x, y) ? index : -1;
    }
    float maxScroll(int count) const {
        return count > 0 ? std::max(0.0f, rowOffset(count - 1) + rowHeight(count - 1) - (listBottom() - listTop())) : 0;
    }
    float ensureVisible(int index, int count, float scroll) const {
        auto r = row(index, scroll);
        if (sectionStart(index)) r.top -= section_gap; // Bring the row's heading into view with it.
        if (!index) r.top -= head;
        if (r.top < listTop()) scroll -= listTop() - r.top;
        else if (r.bottom > listBottom()) scroll += r.bottom - listBottom();
        return std::clamp(scroll, 0.0f, maxScroll(count));
    }
    // A long list (the sound folder's files) shows as many choices as fit and scrolls with the
    // highlighted one (`selected`, -1 = the top).
    int visibleChoices() const { return std::max(3, static_cast<int>((height - 200) / 54)); }
    int firstChoice(int count, int selected) const {
        const int visible = visibleChoices();
        return count <= visible || selected < 0 ? 0 : std::clamp(selected - visible / 2, 0, count - visible);
    }
    Rect picker(int count) const {
        const float h = 100.0f + std::min(count, visibleChoices()) * 54;
        const float w = std::min(620.0f, width - 96);
        return {(width - w) * 0.5f, (height - h) * 0.5f, (width + w) * 0.5f, (height + h) * 0.5f};
    }
    Rect choice(int index, int count, int selected = -1) const {
        const auto p = picker(count);
        const int row = index - firstChoice(count, selected);
        return {p.left + 18, p.top + 83 + row * 54, p.right - 18, p.top + 133 + row * 54};
    }
    int hitChoice(float x, float y, int count, int selected = -1) const {
        const int first = firstChoice(count, selected), end = std::min(count, first + visibleChoices());
        for (int i = first; i < end; ++i) if (choice(i, count, selected).contains(x, y)) return i;
        return -1;
    }
    Rect secretPanel() const {
        const float w = import_help ? 800.0f : 680.0f, h = import_help ? 560.0f : 252.0f;
        return {(width - w) * 0.5f, (height - h) * 0.5f, (width + w) * 0.5f, (height + h) * 0.5f};
    }
    Rect secretSave() const { const auto p = secretPanel(); return {p.right - 204, p.bottom - 72, p.right - 28, p.bottom - 28}; }
    Rect secretCancel() const {
        const auto s = secretSave();
        return {s.left - 192, s.top, s.left - 16, s.bottom};
    }
    Rect secretBrowse() const { const auto p = secretPanel(); return {p.left + 28, p.bottom - 72, p.left + 248, p.bottom - 28}; }
    // "Inny…" colour editor (ColorEditor): the swatch on the left with its hex below, three labelled
    // sliders (label, track, readout), then Cancel and Save at the bottom right.
    Rect colorPanel() const { return {width * 0.5f - 390, height * 0.5f - 200, width * 0.5f + 390, height * 0.5f + 200}; }
    Rect colorSwatch() const { const auto p = colorPanel(); return {p.left + 28, p.top + 84, p.left + 188, p.top + 244}; }
    Rect colorLabel(int slider) const {
        const auto p = colorPanel(); const float y = p.top + 104 + slider * 70.0f;
        return {p.left + 220, y - 20, p.left + 360, y + 20};
    }
    Rect colorTrack(int slider) const {
        const auto p = colorPanel(); const float y = p.top + 104 + slider * 70.0f;
        return {p.left + 370, y - 16, p.right - 116, y + 16};
    }
    Rect colorValue(int slider) const { const auto t = colorTrack(slider); return {t.right + 14, t.top, colorPanel().right - 28, t.bottom}; }
    Rect colorSave() const { const auto p = colorPanel(); return {p.right - 204, p.bottom - 72, p.right - 28, p.bottom - 28}; }
    Rect colorCancel() const { const auto s = colorSave(); return {s.left - 192, s.top, s.left - 16, s.bottom}; }
};
// The focus stands on the row's red button (a plugin's row: past its options).
inline bool dangerFocused(const State& state, const Row& row) { return state.editing && Layout::hasDangerBadge(row) && (row.control != Control::platform || state.subcontrol == 1); }
} // namespace settings_ui
