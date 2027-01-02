#pragma once
#include "../net/discord_page.hpp"
#include "../net/web_address.hpp"
#include "../model/widget_layout.hpp"
#include "../model/companion_reply_style.hpp"

#include <array>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <cstdint>
#include <unordered_set>
#include <vector>

struct DrawerStyle {
    float opacity = 0.9f;
    float fade_fraction = 1.0f / 3.0f;
};

DrawerStyle parseDrawerStyle(std::string_view text);

inline constexpr std::array<std::string_view, 4> exit_style_names{"trail", "smear", "tv", "tiles"}; // AppSettings::ExitStyle.
inline constexpr std::array<std::string_view, 6> launch_centre_names{"logo", "poster", "square", "medium", "name", "none"}; // AppSettings::LaunchCentre.
inline constexpr std::array<std::string_view, 4> achievement_sounds{"set", "bells", "classic", "none"}; // AppSettings::AchievementSound.
inline constexpr std::array<std::string_view, 5> hud_level_names{"off", "fps", "compact", "full", "custom"}; // AppSettings::HudLevel.
inline constexpr std::array<std::string_view, 7> hud_font_names{"interface", "SST", "Segoe UI", "Lexend", "Arial", "Consolas", "Bahnschrift"}; // AppSettings::hud_font; the first: the interface's own.
inline constexpr std::array<std::string_view, 4> hud_corner_names{"top_left", "top_right", "bottom_left", "bottom_right"}; // AppSettings::HudCorner.
inline constexpr std::array<std::string_view, 6> achievement_places{"bottom_right", "bottom", "bottom_left", "top_right", "top", "top_left"}; // AppSettings::AchievementPlace.

struct AppSettings {
    DrawerStyle drawer;
    bool windowed = false; // Tryb TV in a window (F11) instead of full screen.
    // Start in Tryb TV (the console layouts below) instead of the desktop window (src/app/desktop*.cpp).
    bool launch_tv_mode = false;
    // Tryb TV on a handheld's small screen (Steam Deck, ROG Ally, Legion Go): everything a quarter
    // larger (Renderer::setHandheld: a 1280x720 canvas instead of 1600x900).
    bool handheld_mode = false;
    bool handheld_panel = false; // Tryb handhelda put the widgets and the bar into one panel: turned off, it takes them apart again.
    bool handheld_detected = false; // The first start looked at the hardware once (handheld::detect).
    bool pad_cursor = true; // Tryb TV: L3 + R3 turns the pad into a mouse (left stick moves, R2 clicks, L2 goes back).
    bool desktop_platform_badges = false;     // The desktop window's posters: the store's or console's mark top right.
    bool desktop_gray_uninstalled = false;    // ...and games not installed in black and white.
    // The desktop window's sidebar (Interfejs → Panel boczny): Soundtracki, Sklep, Platformy, Wydawcy and Developerzy shown.
    bool desktop_sidebar_store = true, desktop_sidebar_platforms = true, desktop_sidebar_studios = true, desktop_sidebar_music = true;
    // Widżety → Discord: the client its tile opens (Vesktop, Legcord…); empty: Discord's own (stable, PTB, Canary).
    std::filesystem::path discord_program;
    // Integracje i AI (src/app/web_panel.cpp): Discord's web client inside Launchme, started with it; the full-screen
    // browser's search engine (web_address::engines) and the pages on its start page, once they differ from the suggested.
    bool discord_web = false, discord_web_start = false;
    bool discord_presence = false; // The game being played on the player's Discord profile (src/net/discord_presence.hpp).
    bool save_resume = false;      // Integracje i AI → Gdzie skończyłeś: mission, location & stats from local saves.
    bool save_resume_ai = false;   // Optional cached 1-2 sentence AI story synopsis from extracted save facts.
    static constexpr size_t discord_channels_kept = 3;
    std::vector<discord_page::Channel> discord_channels; // Opened last, for the panel's section; forgotten on signing out.
    std::string browser_search = "google";
    bool web_pages_own = false;
    std::vector<web_address::Bookmark> web_pages;
    // The selected poster: an outline in the cover's colour (Kolor akcentu okładek) and its art's glow behind it.
    bool desktop_poster_glow = true;
    bool desktop_glass = true; // Frosted glass panels, corner glows and specular rims in the desktop window.
    // The interface's colours, Tryb TV's and the desktop window's: as the system's, dark or light (scheme.hpp).
    enum class Scheme { system, dark, light };
    Scheme tv_scheme = Scheme::dark, desktop_scheme = Scheme::dark;
    // Square corners on buttons, windows, lists and fields (ui/corners.hpp); tiles keep tile_shape.
    bool tv_square = false, desktop_square = false;
    int desktop_theme = 0; // The window's colours: desktop_themes in settings_view.hpp (desktop_theme.hpp).
    // The desktop window's own accent (switches, focus, progress, links) and its primary buttons
    // (Graj, Zainstaluj); 0: the button takes the accent. Tryb TV keeps ui_accent_rgb and button_rgb.
    uint32_t desktop_accent_rgb = 0xEEEEEE;
    uint32_t desktop_button_rgb = 0;
    // The desktop window: its restored position and size in physical pixels (width 0: a centred
    // default) and whether it was maximized.
    std::array<int, 4> desktop_window{};
    bool desktop_maximized = false;
    // The desktop library: poster width (DIPs), order (library_view::persistedOrder), installed games
    // only, the section shown, its selected game (library_view::selectionKey) and collapsed groups.
    int desktop_poster = 156;
    int stage_dim = 0; // Scena (every library in that view): the game's background darkened by this percent (0-80, steps of 10).
    bool shelves_achievements = false, xmb_achievements = false;
    std::array<int, 6> flix_fields{}; // Visible facts in display order, zero-padded. Legacy styles stored four slots.
    int flix_summary = 0; // None, description, save progress with description fallback.
    std::string desktop_columns; // Ordered column IDs, widths, visibility and sort.
    std::map<std::string, int> desktop_stars;
    int desktop_view = 0; // The grid's cells: 0 posters (2:3), 1 squares (covers), 2 landscape (capsules), 3 a list, 4 a table.
    // The desktop window's panes: the right one's width (dragged by its edge; 0 a quarter of the
    // window) and the left one narrow, its icons only (the toggle by the logo).
    int desktop_pane = 0;
    bool desktop_narrow = false;
    int desktop_sort = 1;
    bool desktop_installed = false;
    uint32_t desktop_filters = 0; // Filtry: library_view::Filter bits, every one required.
    std::string desktop_section = "all";
    std::string desktop_game;
    std::unordered_set<std::string> desktop_collapsed;
    // Sidebar groups folded by default (Wydawcy, Developerzy): the ones the player opened.
    std::unordered_set<std::string> desktop_expanded;
    bool show_uninstalled = true;
    // One tile per game across stores (Steam, GOG, Epic, Xbox…) and its emulated copies; Zmień wersję picks it.
    bool merge_versions = true;
    bool recent_uninstalled = false; // Ostatnio grane also lists games not installed, by the date they were added.
    bool save_backup_after_game = false; // Zapisy: a game's saves backed up when it closes (Ludusavi; emulators: Launchme).
    bool save_backup_before_game = false; // Zapisy: and when it starts (a restore point).
    std::map<std::string, bool> save_backup_games; // Game key -> its own answer to both (its switch); absent: as set above.
    int save_backup_keep = 5; // Zapisy: backups kept per game (1, 3, 5 or 10): Ludusavi's --full-limit, Launchme's own.
    int save_backup_limit_gb = 0; // Zapisy: room for Launchme's own backups (0 none, 1, 5, 10, 25, 50, 100 GB), oldest go first.
    bool show_emulation = true;
    // Steam games the account marked hidden or private appear like the others (shelves.cpp).
    bool show_private = false;
    bool show_store = false;
    std::unordered_set<std::string> enabled_pc_sources;
    bool steam_enabled = true;
    // Szczegóły → "…" → Konto Steam: a game's chosen account (app id → SteamID64); absent: the default.
    std::map<std::string, std::string> epic_launch_accounts; // App name to preferred account ID. Absent means automatic.
    std::map<std::string, uint64_t> steam_launch_accounts; // Ustawienia → Biblioteka → Steam: off hides its games, shortcuts and collections.
    // Opcje uruchamiania → Uruchamianie: a game started through a plugin launch provider instead of the
    // store's own path (Steam app id → plugin id); absent: the normal path.
    std::map<std::string, std::string> plugin_launch;
    // Platformy PC → MultiMC / Prism: a launcher the user pointed at (portable MultiMC is never
    // installed anywhere Launchme looks); empty: only the ones found on their own.
    std::filesystem::path multimc_path;
    bool openbnet_enabled = false;
    std::filesystem::path openbnet_folder; // Optional Windows games root or one installation.
    std::filesystem::path gog_install_folder, epic_install_folder, amazon_install_folder, xbox_install_folder, itch_install_folder, ubisoft_install_folder;
    std::filesystem::path gacha_folder, gacha_hoyo, gacha_kuro;
    std::vector<std::filesystem::path> gacha_pins;
    float music_volume = 0.075f;
    int music_theme = 1; // An index of music_themes.hpp (saved by its id); 1: Horizons.
    // Settings → Dźwięk → "Folder dźwięków": its audio files can be picked by name. music_file /
    // boot_file (a file name in that folder) win over music_theme / boot_sound while the folder
    // still holds them; otherwise the built-in choice plays.
    std::filesystem::path sound_folder;
    std::wstring music_file, boot_file;
    // Motyw muzyczny → Własny plik…: any audio file (.mp3, .wav, .flac) by its full path; while it exists it
    // wins over music_file and music_theme.
    std::filesystem::path music_path;
    // The launcher's file picker opens here when a request names no folder ("Ostatnio używany").
    std::filesystem::path file_browser_folder;
    int ui_sound = 0;    // Zestaw dźwięków: ui_sounds (sound_cues.hpp), ui_sound_none = Brak.
    std::wstring ui_sound_pack; // A custom set (sound_packs.hpp, <config>/sounds/<name>); empty or gone: ui_sound plays.
    int toast_sound = 0; // Powiadomienia: 0 off, 1 on (toast_sounds).
    int boot_sound = 0;
    // Dźwięki interfejsu: which moments of the set play (moves, menus and Back, a game's start), its
    // volume in percent and a mute that keeps that volume.
    bool ui_sound_moves = true, ui_sound_menus = true, ui_sound_launch = true, ui_sound_keys = true, ui_sound_jingles = true, ui_muted = false;
    int ui_volume = 100;
    std::wstring font_family = L"SST";
    uint32_t cover_accent_rgb = 0;     // Selected cover border/glow; 0 = dominant poster color.
    uint32_t ui_accent_rgb = 0xEEEEEE; // Toggles, sliders, focus marks, toasts and progress (white).
    // Buttons: the focused one's fill (white by default; 0 = the interface accent) and the tint of the
    // others (grey frosted glass by default). Captions pick dark or light ink for contrast.
    uint32_t button_rgb = 0;
    enum class ButtonIdle { gray, tinted, dark };
    ButtonIdle button_idle = ButtonIdle::gray;
    // The halo around the focused cover/tile outline: 0 = the outline alone, 1 = the original
    // strength, up to 2. Pulse and the travelling outline are mutually exclusive.
    float glow_level = 1.0f;
    bool glow_pulse = true;
    bool glow_trace = false;
    bool glass_sweep = false; // TV: a band of light passes over the focused tile, as over glass (when it gets the focus, then now and then).
    bool cover_art_glow = false; // TV: blurred colour halo from the focused game's artwork behind its tile.
    // Black dot grid over the background video (hides low-resolution trailers): 0 = off.
    float background_grid = 0.5f;
    // Its pattern: dots (LED), horizontal lines (CRT scanlines) or a mesh around every "pixel".
    enum class GridStyle { dots, lines, mesh };
    GridStyle background_grid_style = GridStyle::dots;
    // flix: landscape "recently played" row, then one row of posters per category.
    // metro: Xbox 360-style pages of tiles, a start page then one page per category.
    // psfive: PS5-style row of the recent games on top of a full-screen background, then Biblioteka.
    // glassy: three floating smoked frosted-glass panels (library list, poster showcase, logo + description/actions).
    // strips: every tile a strip from the top of the screen to its foot, slanted or straight; the focused one wide.
    // showcase (Gablota): one game at a time, its box in 3D on the left and its name huge on the right.
    enum class HomeLayout { shelves, xmb, flix, metro, psfive, snitch, blades, glassy, strips, showcase };
    HomeLayout home_layout = HomeLayout::shelves;
    bool glance = true; // Default home's shortcut-only gaming hub (G / right trigger).
    // The Stores' built-in tabs (src/app/store_hub.cpp): Launchery (install a store client or a front
    // end with one click) and Promocje (free games and discounts), before the store plugins' own.
    bool store_hub = true;
    // Linux, Proton i Wine → GE-Proton: once a day the newest GE-Proton is downloaded when one is in use
    // (games on the automatic version take it at once; pinned ones keep theirs).
    bool compat_auto_update = true;
    // The home screen's Launchery row: the installed launchers of that tab as tiles. Off until the player
    // turns it on (Biblioteka → Ekran główny i kolekcje), like every other row there.
    bool show_launchers = false;
    // Companion (src/app/companion.cpp): an animated anime girl under Glance and her chat
    // (C / left trigger). Answers come from the chosen model provider; offline she speaks
    // canned lines. Keys are stored apart (DPAPI, companion_<provider>_key.dat).
    bool companion = true;
    // The chosen companion: her key, the folder res/companion/<key>/ (companion_characters.hpp).
    // Empty (the default), unknown or a "soon" one: the first that can be chosen, by key
    // alphabetically. Her character (-dere) is her character.txt's, never a setting.
    std::string companion_look;
    // The other companions may visit her chat: once a day one drops in by herself, and the chat's
    // "…" menu calls one. Off: she is always alone.
    bool companion_guests = true;
    // Gamification (src/net/companion_affinity.hpp): her small sympathy bar and level (1–50) in the
    // chat header and on her home nameplate; reset from the chat's "…" menu. On by default.
    bool companion_gamification = true;
    // Who she talks with (src/net/companion_person.hpp): the name or nickname she may call you by
    // (empty: she doesn't know it yet) and your gender (auto: what she learns from the chat), so she
    // says "on"/"ona" - never "the player".
    std::wstring companion_user_name;
    enum class CompanionUserGender { automatic, male, female };
    CompanionUserGender companion_user_gender = CompanionUserGender::automatic;
    // Each companion's costume (src/net/companion_costumes.hpp): its folder, e.g. "costume_10_kimono"
    // (companion_costume_<key>); none: costume_00, her basic outfit.
    std::map<std::string, std::string, std::less<>> companion_costumes;
    bool companion_debug = false; // The chat's diagnostics panel ("…" → Pokaż diagnostykę): where each answer's time went.
    // Who answers for her (companion::Provider, same order): Gemini, Claude or Grok (xAI) with the
    // user's own API key, or an Ollama server. Keys are stored apart (DPAPI) per provider. A saved
    // provider that is gone (Foundry, before 0.9.7) loads as Gemini.
    enum class CompanionProvider { gemini, claude, ollama, xai };
    static constexpr std::array<const char*, 4> companion_provider_keys{"gemini", "claude", "ollama", "xai"};
    CompanionProvider companion_provider = CompanionProvider::gemini; // A free Google AI Studio key is enough.
    std::string companion_model = "gemini-3-8-flash";   // Gemini: our model ID (sent as gemini-3.8-flash).
    std::string companion_xai_model = "grok-4-7";       // xAI: our Grok ID (sent as grok-4.7).
    std::string companion_claude_model = "auto-opus";   // auto-opus / auto-sonnet / auto-haiku: the newest of the family; or an exact ID.
    std::string companion_ollama_model;                 // Empty: the first model the server has.
    std::wstring companion_ollama_host;                 // Empty: OLLAMA_HOST or http://127.0.0.1:11434.
    // Ollama on this computer while a game runs: its memory is the game's. Freed before the start by default.
    enum class CompanionModelInGame { keep, release, reload };
    static constexpr std::array<const char*, 3> companion_model_in_game_keys{"keep", "release", "reload"};
    CompanionModelInGame companion_model_in_game = CompanionModelInGame::release;
    bool companion_brief = true;                        // A model at home gets the short prompt (companion::briefPrompt).
    bool companion_model_info = false;                  // The model's name in her chat header (hidden by default).
    companion::ReplyLength companion_reply_length = companion::ReplyLength::full; // Visible chat reply length; applied on the next request.
    // "Pisze…" as in a messenger: no streamed words or typewriter - the typing dots while she writes,
    // then each message appears whole (its typing time grows with its length).
    bool companion_typing = false;
    // The real weather where she is (Open-Meteo, no key; only her city goes out): on by default.
    bool companion_weather = true;
    // Where they live (companion::cities(), src/net/companion_characters.hpp): one city for all of
    // them (companion_city=<city key>; empty: each her own, character.txt's) and per companion over
    // it (companion_city_<key>=<city key>, or "home" for her own). The city sets her clock, so when
    // she sleeps; her neighbourhood the model makes up.
    std::string companion_city;
    std::map<std::string, std::string, std::less<>> companion_cities;
    // Phone access (src/app/companion_remote.cpp): her chat and Launchfeed in a browser, on this
    // port of every interface; the key goes in the page's address.
    bool companion_remote = false;
    int companion_remote_port = 6969;
    std::string companion_remote_key;
    // Her voice (src/app/companion_voice.cpp, src/net/elevenlabs.hpp): ElevenLabs in the interface's
    // language; in the chat only or also in her home remarks. The key is stored apart (DPAPI).
    enum class CompanionVoice { off, chat, everywhere };
    CompanionVoice companion_voice = CompanionVoice::off;
    std::string companion_voice_model; // An ElevenLabs model ID for all of them; empty: each one's character.txt (else v4 Turbo).
    // A voice picked in Settings for a companion (companion_voice_id_<key>=<voice ID>); none: her character.txt's.
    std::map<std::string, std::string, std::less<>> companion_voice_ids;
    // Her memory (src/net/companion_memory.hpp): recent remarks and suggestions (on), and notes
    // about the player with chat summaries (on by default). Both go to the model in her prompt.
    bool companion_memory = true;
    bool companion_notes = true;
    bool companion_semantic_memory = true; // Local multilingual embedding index; primary memories remain authoritative.
    // Her photos in the chat (src/app/companion_photos.cpp): once per chat, at most one a day, from
    // her own subfolder of a folder (<folder>/<her key>/). Available automatically when configured.
    enum class CompanionPhotos { off, folder };
    CompanionPhotos companion_photos = CompanionPhotos::folder; // Legacy preference; no on/off selector in the UI.
    std::wstring companion_photo_folder;
    std::wstring companion_feed_folder; // Launchfeed root: <character>/1.png + 1.txt; empty disables publication.
    std::wstring companion_import_folder; // Shared root: photos/<character>/ and feed/<character>/.
    void setCompanionImportFolder(const std::wstring& folder) {
        companion_import_folder = folder;
        companion_photo_folder = folder.empty() ? std::wstring{} : (std::filesystem::path(folder) / L"photos").wstring();
        companion_feed_folder = folder.empty() ? std::wstring{} : (std::filesystem::path(folder) / L"feed").wstring();
    }
    bool show_categories = false; // Default home: permanent category list instead of the left drawer.
    bool shelves_posters = false; // Default home: 2:3 game posters instead of square covers.
    bool shelves_steam = false;   // Default home, "Wygląd Steam": posters, and Ostatnie as one row of equal height with a wide first tile. Implies shelves_posters.
    bool shelves_category_all = false; // Default home: a "Wszystkie" tile first on game shelves (as flix_category_all).
    // Default home: the focused game's playtime, last played, release date and platform centred under
    // its logo (raised a little), each under a small capitalised heading; the corner badge moves there.
    int shelves_size = 110; // The default home's tiles (slightly larger compact tiles for cleaner balance).
    static constexpr int most_lift = 24;
    int shelves_lift = 0;                // ...and how much higher their row stands, in percent of the screen.
    bool shelves_logo_center = false;    // The game's logo in the middle instead of on the left.
    bool shelves_hero_facts = true;
    bool mist_top = false;
    bool mist_expand = false;
    bool mist_text = false;
    bool mist_compact = false;
    bool mist_summary = true;
    bool xmb_text = false;
    bool xmb_lower = false;
    bool xmb_compact = false;
    bool xmb_hide_meta = false;
    bool psfive_text = false;
    bool psfive_lower = false;
    bool psfive_compact = false;
    bool psfive_hide_meta = false;

    bool xmb_posters = false;        // XMB: portrait game artwork instead of square covers.
    bool xmb_landscape = false;      // XMB: landscape game tiles instead of square covers or posters.
    bool xmb_recent_icon = false;    // XMB: Ostatnio grane as one clock-icon tile with its games in a column.
    bool xmb_favorites_icon = false; // XMB: Ulubione as a star-icon tile instead of a 2x2 cover preview.
    bool xmb_title_glow = false;     // XMB: subtle PS3-style pulsing glow behind the focused game's title.
    bool xmb_icons_only = false;     // XMB: unfocused top-row tiles translucent, so the focused one stands out (PS3).
    // The tiles' size in a home layout, in percent (steps of five).
    struct TileSize { static constexpr int least = 70, compact = 80, normal = 100, large = 120, most = 130; };
    using XmbSize = TileSize;
    int xmb_size = 110;
    int psfive_size = TileSize::normal;
    bool psfive_clock = true;              // PSfive: the time in the top bar's right corner.
    float psfive_dim = 0.25f;              // PSfive: extra darkening of the background picture, 0..1 (0 = as it was).
    using FlixSize = TileSize; // Flix posters and capsules.
    int flix_size = TileSize::normal;
    // Flix: a "Wszystkie" tile first in every game row (not Recent, PC platforms or Emulation),
    // with a random background of that category; it opens the library of the category.
    bool flix_category_all = false;
    // Search results (Szukaj): 2:3 posters, square covers or 920:430 landscape tiles.
    enum class SearchArt { poster, square, landscape };
    SearchArt search_art = SearchArt::poster;
    enum class SearchLook { list, covers };
    SearchLook search_look = SearchLook::list; // Szukaj: a list with a preview or full-width covers.
    // Tryb TV: the view (library_view::View's saved number) of a console's, a collection's and a
    // publisher's or developer's library until it gets its own (Interfejs → Widoki biblioteki).
    int default_view_console = 0, default_view_collection = 0, default_view_studio = 0, default_view_pc = 0, default_view_all = 0;
    struct GridDefault { int art = 0, columns = 0; bool operator==(const GridDefault&) const = default; };
    std::map<std::string, GridDefault> default_grids; // pc, console, collection, studio, all
    // Metro: the pages beside the focused one stand back at 80% until they take the focus.
    bool metro_3d = true;
    // Metro / Flix: the library's category strip in the middle at the top (LB/RB, Page Up/Down change
    // the category; Metro: in place of its own lower-case tabs).
    bool metro_category_tabs = true, flix_category_tabs = true;
    bool xmb_platform_badge = true;  // XMB: the platform as PSfive's white logo badge instead of its name.
    bool metro_title_corner = false; // Metro: the focused game's name and platform logo bottom left, not on its tile.
    bool psfive_category_tabs = true; // PSfive: the strip in place of its three tabs and "Więcej...".
    enum class TileShape { squircle, rounded, square };
    TileShape tile_shape = TileShape::squircle;
    // Thin frames around dialogs, context menus and the walkthrough bubble/card.
    bool panel_borders = false;
    // Smooth fade-in, zoom and optional curved bow when opening or leaving screens.
    bool screen_transitions = true;
    bool screen_bend = false;
    // Frosted glass of dialogs, menus, drawers and the Settings backdrop: 0 = solid panels, 1 = the
    // strongest blur and the most see-through tint.
    float glass = 0.7f;
    // Tryb TV's CRT filter (Dostosuj wygląd → Inne; src/ui/crt_view.hpp): on, its mask (0 lines only, 1 TV,
    // 2 Trinitron, 3 arcade, 4 VGA) and its sliders, 0..1 each.
    bool crt = false;
    int crt_mask = 3;
    float crt_warp_x = 0.25f, crt_warp_y = 0.33f, crt_mask_level = 0.7f, crt_scanlines = 0.6f, crt_glow = 0.3f, crt_phosphor = 0.0f;
    // Button hints in the bottom-right corner: the pad's buttons after pad input, keys otherwise.
    bool input_hints = true;
    // Their symbols: from the active pad's family, or always one console's.
    enum class HintGlyphs { automatic, xbox, playstation, nintendo };
    HintGlyphs hint_glyphs = HintGlyphs::automatic;
    // Their key caps (and the small ones beside the category strips): light glass, white with dark ink, filled with the
    // buttons' own strong colours, only their coloured outline, or thin shaped outlines as in Pixel Museum.
    enum class HintStyle { glass, white, solid, outline, museum };
    HintStyle hint_style = HintStyle::glass;
    bool box_scans = false; // Big Box: a game's real front, back and spine, downloaded (box_scans.hpp).
    bool hint_colors = false; // Colour the four controller face symbols.
    int hint_size = 0; // The bottom-right hints: 0 normal, 1 larger, 2 the largest.
    bool hints_clean = true; // The bottom-right hints without the glass pill behind them.
    // The starting game's background and picture for a few seconds (src/ui/launch_animation.hpp). Always
    // on and no longer saved or shown in Ustawienia; tests switch it off to launch without it.
    bool launch_animation = true;
    // What stands in the middle of it, and whether the ring and the words under it say how far the start is.
    enum class LaunchCentre { logo, poster, square, medium, name, none };
    LaunchCentre launch_centre = LaunchCentre::logo;
    bool launch_status = true;
    // Steam games start through steam.exe -silent (a Steam started for them stays in the tray) and
    // Steam gets no foreground permission; Launchme hands focus to the game window itself.
    bool steam_silent_launch = true;
    // Steam's small "Uruchamianie…" window (about three seconds, a moment before the game's own) is hidden as it opens
    // (src/platform/steam_launch_window.hpp).
    bool steam_hide_launch_window = true;
    // Xbox account games: Instaluj downloads a GDK title with Launchme's Xodus-based helper into a
    // chosen folder (experimental) instead of handing it to the Xbox app (store/xbox_account.hpp).
    enum class UbisoftMethod { ask, direct, connect };
    UbisoftMethod ubisoft_method = UbisoftMethod::ask;
    bool xbox_own_install = false;
    // While a game started here runs, the window is hidden (no taskbar button, no Alt+Tab) and an
    // icon in the notification area stands in for it; it comes back when the game closes.
    bool hide_while_playing = false;
    bool keep_achievements = true; // Earned ones stay earned when a store forgets them (earned_achievements.hpp).
    // System → Osiągnięcia: a card over the game for what is earned in it (app/achievement_sources.cpp). A source is on
    // where nothing else shows it, off where the store or the emulator has a card of its own.
    bool achievement_cards = true;
    enum class AchievementSound { set, bells, classic, none }; // The chosen sound set's (none in it: the bells), Launchme's own tune (longer for a rare one), res/achievement.mp3, silence.
    AchievementSound achievement_sound = AchievementSound::set;
    enum class AchievementPlace { bottom_right, bottom, bottom_left, top_right, top, top_left };
    AchievementPlace achievement_place = AchievementPlace::bottom_right;
    bool achievement_local = true, achievement_recomp = true, achievement_gog = true, achievement_epic = true, achievement_aurelia = true;
    bool steam_achievement_toasts = false, achievement_xbox = false, achievement_retro = false, achievement_trophies = false;
    bool notifications_dnd = false; // Do Not Disturb during gameplay: archive toasts/achievements quietly.
    // The window's ✕, Alt+F4 and the taskbar hide the launcher in the notification area, whose icon
    // stays while it runs (src/app/tray.cpp); close_to_tray_told: the balloon saying so was shown.
    bool close_to_tray = false;
    bool close_to_tray_told = false;
    // Opcje uruchamiania → Mody (src/library/game_mods.hpp): each mod's preferred method by its slug
    // ("reshade" -> "dxgi.dll", "anr" -> "full"); missing: the mod's first. mod_badges: the mods a game
    // has as badges on its page (Tryb TV and the desktop window).
    std::map<std::string, std::string> mod_methods;
    std::string reshade_key = "home";
    bool mod_badges = true;
    bool plugin_notices = true; // A plugin has something new for a game of the player's (src/plugins/badges.hpp).
    // A Steam game installed by another account remembered on this PC: Steam restarts signed in to
    // that account, then the game starts (src/library/steam_accounts.hpp).
    bool steam_account_switch = true;
    // Installing a Steam game: Launchme's dialog picks the library (with its free space) instead of
    // Steam's install window.
    bool steam_install_dialog = true;
    // Also show uninstalled Steam games listed in collections when SteamOwnedGames does not report them as licensed.
    bool steam_collection_fallback = false;
    // Background low-priority Steam ownership refresh on window focus and every 60 s while Steam runs (settings.ini only).
    bool steam_owned_live_refresh = true;
    // A GOG game started here gets comet (an open GOG Galaxy service) with the linked account:
    // achievements, stats and leaderboards without Galaxy (src/store/gog_comet.hpp).
    bool gog_comet = true;
    // The games of GOG and Epic: their stores' cloud saves synced before and after a game (src/app/cloud_saves.cpp),
    // but for the ones named here (game keys).
    bool store_cloud = false;
    std::set<std::string> store_cloud_skip;
    // Games the player took out of an automatic join of copies (game keys; src/app/versions.cpp). Not in the library's
    // state: older versions refuse a file with a line they do not know.
    std::set<std::string> split_games;
    int download_limit = 0; // MB/s for downloads (src/net/download_limit.hpp); 0 none, 1, 2, 5, 10, 25, 50, 100.
    // The paid games Epic hands out until a day, as games of the library to claim (src/app/giveaways.cpp).
    bool epic_free_games = false;
    // Linux: GOG Galaxy's stand-in service added to a GOG game's Wine/Proton prefix before it starts
    // (src/store/gog_galaxy_service.hpp). On Windows the service is installed once, by hand.
    bool gog_galaxy_service = true;
    // GOG Galaxy's own in-game overlay (friends, chat, invitations) in GOG games, through comet
    // (src/store/gog_comet.hpp); fetched once from GOG when switched on.
    bool gog_overlay = false;
    // Optional out-of-process Steam features; changing the backend takes effect on restart.
    bool aurelia = false;
    bool aurelia_intro_done = false;
    // Games Aurelia manages (installed, launched and removed through it), each chosen; with
    // aurelia_default every Steam game but the ones in aurelia_steam (managed by the Steam client).
    std::unordered_set<std::string> aurelia_standalone;
    bool aurelia_default = false;
    std::unordered_set<std::string> aurelia_steam;
    std::string steam_windows_mode = "wine"; // macOS: how Steam's Windows games run (platform/steam_patch.hpp): "wine" or a patch project's id.
    bool aurelia_stand_in = false;       // aureliaworks: Aurelia stands in for the Steam client (experimental; not on Windows).
    bool aurelia_windows_builds = false; // macOS: Aurelia installs a game's Windows build also when it has a Mac one.
    bool aurelia_cloud = true; // Cloud state and sync of the games Aurelia manages.
    // Games whose saves are not synced before and after standalone play (pulled before, pushed after for the others).
    std::unordered_set<std::string> aurelia_cloud_skip;
    // Standalone sessions Launchme did not see end (closed or crashed while the game ran): their saves
    // go up at its next start, once Aurelia no longer runs the game.
    std::unordered_set<std::string> aurelia_cloud_pending;
    // Videos downloaded from ScreenScraper: <video_folder>\<ES-DE system>\videos\<ROM name>.mp4, the
    // layout of ES-DE's downloaded_media (pointing it there shares them). Empty: <config>\media.
    std::filesystem::path video_folder;
    bool game_videos = true;
    int video_delay = 3;   // Seconds on a game before its video: 1, 3, 5 or 10.
    int video_volume = 2;  // The video's own sound: 0 muted, 1 quiet, 2 normal, 3 loud.
    bool trailer_sound = false;  // Play trailer audio and mute menu music & UI sounds while playing.
    float trailer_volume = 0.6f; // Trailer audio volume (0..1) when trailer_sound is enabled.
    int trailer_space_mb = 250;  // Trailer clips kept at most (100, 250, 500, 1000); the oldest-played go first.
    bool steam_trailers = false; // Steam games: the store trailer (480p) the same way, downloaded once.
    bool game_music = false;     // Focused game soundtrack (YouTube / iTunes); disables game_videos & steam_trailers and always mutes Launchme music.
    float game_music_volume = 0.6f; // Game soundtrack volume (0..1).
    bool game_music_normalize = true; // Brings every soundtrack to one loudness as it loads.
    int game_music_space_mb = 500;  // Game music cache limit in MB (100, 250, 500, 1000, 2000); oldest-played go first.
    // Tłumacz opisy gier (src/app/description_translation.cpp): games' descriptions in translate_language
    // ("pl", "en", "de", "es", "fr", "pt-BR"; empty: the interface's), by DeepL (deepl_api_key.txt) or, with
    // companion_translates while the assistant is on, by her model. Each text once; the player's own stay.
    bool translate_descriptions = false;
    std::string translate_language;
    // Uzupełniaj opisy w tle (src/app/background_identify.cpp): PC games from other stores and the Gacha catalog
    // without a description are identified a few at a time after the start (Steam store, RAWG with a key,
    // SteamGridDB artwork for the Gacha catalog).
    bool identify_in_background = true;
    bool companion_translates = false;
    // Emulated shortcuts: the title ES-DE/ScreenScraper give the ROM instead of the shortcut name.
    bool emulation_names = false;
    // Emulated shortcuts: covers and logos matched by ROM file (ES-DE, ScreenScraper) before SteamGridDB.
    bool emulation_rom_art = true; // 3 s on an emulated game: its ES-DE/ScreenScraper video as the background, music ducked.
    // Emulation console tiles on their platform colour (emulation_platforms.hpp) in every home
    // layout and library view; off: the dark fill of the store tiles.
    bool console_colors = true;
    // Picking a game (Enter, A, Space, double click) in every view, desktop and PSfive included: its
    // details (default), or launch/install. The game menu, the details screen and Play buttons still
    // launch directly.
    enum class AcceptAction { launch, details };
    AcceptAction accept_action = AcceptAction::details;
    // Interface language; system follows the Windows display language (Polish, Portuguese, Spanish or English).
    enum class LanguageChoice { system, pl, en, pt_br, es, de, fr };
    LanguageChoice language = LanguageChoice::system;
    std::unordered_set<std::string> hidden_collections;
    std::vector<std::string> collection_order;
    // Biblioteka → Ekran główny i kolekcje: the home rows' order after Ostatnio grane (row ids; a collection's
    // id marks a place for a collection, collection_order says which one stands there). Empty: the built-in order.
    std::vector<std::string> home_row_order;
    // Wydawcy and Developerzy (src/app/studio_libraries.cpp): the libraries of the publishers and developers
    // with a logo, each row on its own; a studio needs studio_min_games games (1, 2, 3 or 5) to show; hidden
    // ones ("publisher:capcom") and the player's order (the rest: most games first).
    bool show_publishers = true;
    bool show_developers = true;
    // Firmy: one list of both, a studio once however it took part (it replaces the two above, which are then off).
    bool show_companies = false;
    int studio_min_games = 3;
    std::unordered_set<std::string> hidden_studios;
    // Kontrolery -> Gdy połączysz dwa pady: "auto" (a collection named Kanapa or Couch, if there is one), "off" or a
    // category's id; shown on the home screen or as its library.
    std::string two_pads_category = "auto";
    bool two_pads_library = false;
    // Biblioteka → Ekran główny i kolekcje: home rows (category ids: "pc-platforms", "emulation", a collection's id...) kept off
    // the home screen (still tabs of Wszystkie gry), and the tabs left out of Wszystkie gry ("recent"...).
    std::unordered_set<std::string> hidden_home_sections, hidden_library_tabs;
    std::unordered_set<std::string> hidden_sidebar, hidden_band, tile_logos, tile_backgrounds;
    bool home_rows_migrated = false; // hidden_collections (once: home and tabs) carried into hidden_library_tabs.
    std::vector<std::string> studio_order;
    // The desktop sidebar's Platformy and Emulacja in the player's order (dragged): their ids ("source:gog",
    // "console:PS2"); the rest keep the built-in order after them.
    std::vector<std::string> sidebar_order;
    // Ostatnio zaktualizowane (a Steam account with no collections) and Zagraj w to (every library).
    bool show_updated_row = true;
    bool show_discovery_row = true;
    // Native PSfive and Metro tabs: icons for Platformy PC, Emulacja, Wydawcy, Developerzy and Ulubione.
    bool home_tab_icons = false;
    // Flix → Pasek boczny: the icons at the left edge (src/ui/flix_rail.hpp).
    bool flix_rail = false;
    bool quick_resume = false; // Experimental: suspend/resume running games from the game menu.
    // Suspended games' memory in Windows' page file, but for the newest ones within this many GB (0: none of them).
    bool suspended_to_disk = false;
    int suspended_on_exit = 0; // Closing Launchme: 0 asks, 1 leaves them suspended for its next start, 2 resumes them.
    int suspended_ram_gb = 0;
    // Guide/PS opens the launcher menu (hold: power). Off when Game Bar or Steam
    // already own that button on this PC.
    bool guide_menu = true;
    bool guide_home = true; // Guide brings Launchme back from another program while no game runs.
    bool guide_overlay = false; // Experimental: Guide over a foreground game.
    bool overlay_compat = false; // The overlay in a plain layered window, for a PC that shows nothing of the composed one (Windows).
    bool overlay_pauses_game = false; // The game stands still while the overlay is over it (src/platform/game_pause.hpp).
    bool guide_open_widgets = true; // The overlay's shortcut over a game (Guide, the pad pair or the keyboard chord) opens on the widgets.
    // The in-game overlay's shortcuts (Windows): the keyboard chord and the pad button or pair.
    enum class OverlayKey { shift_tab, ctrl_tab, shift_f1, ctrl_shift_o, none };
    enum class OverlayPad { guide, view_menu, sticks };
    OverlayKey overlay_key = OverlayKey::shift_tab;
    OverlayPad overlay_pad = OverlayPad::guide;
    // The Guide overlay's look (Dostosuj wygląd → Nakładka): the circles of the home bar, or a glass game bar with
    // the game's FPS and the display's mode (resolution, refresh rate, HDR, VRR) beside its icons.
    enum class OverlayStyle { circles, glass };
    OverlayStyle overlay_style = OverlayStyle::circles;
    // Kontrolery and Dźwięk on the bar (the home's and the overlay's): a compact menu over the button, the game
    // staying on screen, or the full-screen panels.
    enum class DeviceMenu { compact, full };
    DeviceMenu device_menu = DeviceMenu::compact;
    // The counter over a game (hud_look.hpp): how much of it, or `custom`, what the detailed settings below say.
    enum class HudLevel { off, fps, compact, full, custom };
    enum class HudCorner { top_left, top_right, bottom_left, bottom_right };
    static constexpr uint32_t hud_white = 0xF7F7F7;
    HudLevel hud_level = HudLevel::off;
    HudCorner hud_corner = HudCorner::top_left;
    uint32_t hud_text_rgb = hud_white; // 0: the interface accent.
    int hud_background = 62;           // Percent: how solid the panel under the words is.
    bool game_fps = false, game_fps_low = false; // Read-only widget in the right drawer.
    std::vector<std::string> hud_pins;
    // Ustawienia -> Licznik wydajności and Limit klatek. The limiter loads a library into the game, so it is opt-in.
    bool fps_graph = false;           // Frame-time graph in the FPS widget and on the game's screen.
    bool fps_frametime = false;       // Mean frame time in ms (FT) in the FPS widget and on the game's screen.
    bool fps_frametime_spike = false; // Also show the slowest frame (max ms) from the last second.
    bool fps_limiter = false;
    int fps_limit = 0;                // 0: none; else frames per second.
    bool fps_limit_precise = true;    // Smoother pacing for a little more CPU.
    int fps_limit_mode = 0;           // 0: smooth (frames wait for their slot); 1: adaptive (low latency, as even).
    bool fps_badges = true;           // LIMIT / SMOOTH chips on the pinned widgets while the limiter works.
    bool hud_enabled = true;          // Master switch of the widget on the game's screen: off, nothing is shown there.
    int hud_layout = 0;               // The widget on the game's screen: 0 a list, 1 a strip (one line), 2 a strip across the edge of the screen.
    bool hud_label_colors = false;    // Coloured FPS / CPU / GPU / RAM / VRAM labels instead of grey.
    bool hud_cpu_load = false, hud_gpu_load = false; // How busy they are (%), with or without their temperatures.
    int hud_font = 0;                 // hud_font_names.
    int hud_size = 100;               // Percent: 50..150.
    int cpu_temp_source = 0;          // 0: MSI Afterburner when it runs, else Windows; 1: Windows only.
    std::map<std::string, int> fps_game_limits; // gameKey -> limit; 0: no limit for that game. Absent: the global one. // Widgets kept on the game's screen: "fps", "cpu", "gpu" (Guide over games).
    // Exclusive fullscreen (src/app/fullscreen.cpp): the games it was said of, and the Windows compatibility values
    // Launchme changed for the player, by the program's path, as they were before.
    std::set<std::string> fullscreen_told;
    std::map<std::wstring, std::wstring> fullscreen_layers;
    std::set<std::string> overlay_keeps_focus; // Games seen to minimize themselves when the in-game overlay took the focus.
    std::vector<widgets::Preference> widget_layout; // Stable IDs, including temporarily disabled plugins.
    // Experimental: read the 2026 Steam Controller over HID while Steam is not running.
    bool steam_controller = false;
    bool steam_controller_prompt_dismissed = false;
    // DualSense / DualSense Edge over Bluetooth as a virtual USB pad (src/platform/dualsense_bridge.hpp): the bridge
    // runs while on; its speaker toggle is applied live; the Bluetooth pad's offer is not asked again once dismissed.
    bool dualsense_bt_bridge = false;
    bool dualsense_bt_speaker = false;
    bool dualsense_bt_mic = false;
    bool dualsense_bt_prompt_dismissed = false;
    int dualsense_bt_haptics = 100; // Haptics and rumble strength, percent: 50, 75, 100, 150, 200 or 300.
    // Loopback DSX UDP mod receiver (127.0.0.1:6969): adaptive triggers & LEDs for DSX game mods (USB+, BT+, BT).
    bool dualsense_dsx_udp = true;
    bool dualsense_game_light = false; // Pads left on the automatic colour glow in the focused game's.
    // Per-controller DualSense lightbar colour (normalized MAC/id -> 0x00RRGGBB or dualsense_effects::color_off).
    std::map<std::string, uint32_t> dualsense_colors;
    // Experimental: the focus outline springs on its own, apart from the cover (PS5-like),
    // with an inner glow at list edges; menu highlights overshoot slightly too.
    bool focus_spring = true;
    // An empty band between the focus outline and the picture: none, the outline moved outward by its
    // own width (outside), or the outline on the tile's edge and the picture drawn smaller inside it.
    enum class FocusGap { none, outside, inside };
    FocusGap focus_gap = FocusGap::none;
    // Tiles appearing on a fresh Tryb TV screen (startup, from the desktop window, a new layout):
    // growing one after another from their centres like the PS5 (with a light stagger), the older
    // rise from below, or at once.
    enum class TileEntrance { grow, rise, none };
    TileEntrance tile_entrance = TileEntrance::grow;
    // Screensaver (src/app/screensaver.cpp): cached game artwork / cached music visualizer after an idle period.
    enum class ScreensaverStyle { backgrounds, visualizer };
    bool screensaver = true;
    ScreensaverStyle screensaver_style = ScreensaverStyle::backgrounds;
    int screensaver_minutes = 1; // 1, 3, 5 or 10.
    // Tryb TV: use Q / E in place of PgUp / PgDn for categories, tabs and pages (disables library type-ahead search).
    bool qe_categories = false;
    // DRM-free folders (src/app/drm_free.cpp): rescan after startup and while the launcher idles.
    bool drm_background = true;
    // First-run walkthrough (src/app/tour.cpp) finished or skipped. Only a missing settings.ini
    // (the first start) loads false; files written before the walkthrough existed count as done.
    bool tour_done = true;
    // "Jak zacząć" (the desktop sidebar's card above the companion, src/app/getting_started.cpp): the steps the
    // player has taken (bit per step) and whether the card is hidden. Only a first start shows it; a settings
    // file from before the card hides it, Ustawienia → System brings it back.
    uint32_t start_done = 0;
    bool start_hidden = true;
    // Launchme's own updates (src/app/updates.cpp): look for a newer release on GitHub; a version
    // the user chose to skip gets no notification (Ustawienia → System still offers it).
    bool update_check = true;
    enum class UpdateChannel { automatic, stable, beta } update_channel = UpdateChannel::automatic; // automatic: the running version's own.
    std::wstring update_skipped;
    // Not stored: settings.ini exists but could not be read (locked, damaged). These are the
    // defaults; saveAppSettings() keeps the unreadable file as settings.unreadable.ini first.
    bool load_failed = false;
    // Not stored: no settings.ini yet (the first start).
    bool first_start = false;
    // The first PC store scan of this profile switched on the stores with installed games
    // (only when none was on); afterwards the user's choice in Platformy stands.
    bool pc_sources_detected = false;
    // Tryb TV on several monitors: the display it covered last (\\.\DISPLAY2); empty = primary.
    std::wstring tv_monitor;
    // Preferred startup monitor chosen in Settings -> System (\\.\DISPLAY2 on Windows, SDL display name on Linux); empty = automatic.
    std::wstring startup_monitor;
    // Start with Windows (HKCU Run entry, written by Launcher::applyAutostart), minimized.
    bool autostart = false;
    // System → Wydajność → Tryb niskiego zużycia RAM: artwork decoded at its size on screen, encoded
    // bytes not kept once uploaded, fewer bitmaps kept around the view, the browser window suspended
    // while hidden, and everything given back while a game runs in front of the launcher
    // (src/app/memory.cpp).
    bool low_memory = true;
    // System → Wydajność → Oszczędzaj zasoby za grą: with a game in front of the launcher (full screen
    // on its monitor) it yields: below-normal priority, EcoQoS, 10 Hz, no video (src/app/memory.cpp).
    // Opt-in: without it the launcher only slows down when minimized or in the tray.
    bool background_yield = false;
    // System → Wydajność → Kompresja grafik (BC1): covers, posters and thumbnails kept on the GPU as BC1
    // blocks (an eighth of BGRA), logos as BC3 (a quarter); backgrounds too in the low memory mode.
    // The blocks are kept on disk (textures\), so a picture is compressed once. On by default
    // (stored as texture_compression; the older low_memory_bc1=1 turns it on as well).
    bool texture_compression = true;
    // System → Wydajność → Efekty wysokiej jakości (Windows): real Gaussian shadows under panels, dialogs and
    // posters, a quality blur with a little more colour behind the frosted glass, and soft blurred focus glows
    // instead of stacked outlines. Costs more of the GPU, so off by default.
    bool hq_effects = false;
    // The desktop window's details column: Opis and Informacje folded (their headings fold them; remembered).
    bool desktop_pane_description_folded = false;
    bool desktop_pane_info_folded = false;
    // Media i dane → Źródła grafik: the galleries "Zmień grafikę" may offer (artwork_sources slugs,
    // src/artwork/artwork_sources.hpp) that were switched off; every source is on by default.
    std::unordered_set<std::string> artwork_sources_off;
    // Interfejs → Tapeta (src/app/wallpaper.cpp): a picture or a looping video chosen online or from
    // disk, kept in <config>\wallpapers; none: the launcher's own animated backdrop stays.
    enum class WallpaperKind { none, picture, video };
    WallpaperKind wallpaper = WallpaperKind::none;
    std::filesystem::path wallpaper_file;
    uint32_t wallpaper_id = 0; // Its gallery entry (the check mark in the picker).
    // The ones chosen lately, newest first (Tapeta → Ostatnie); their files stay in <config>\wallpapers.
    struct RecentWallpaper {
        bool video = false;
        uint32_t id = 0;
        std::filesystem::path file;
        std::wstring title;
        bool operator==(const RecentWallpaper&) const = default;
    };
    static constexpr size_t recent_wallpapers_kept = 10;
    std::vector<RecentWallpaper> recent_wallpapers;
    // Where it shows: snitch's backdrop, Settings and the menu screens, Zmień grafikę, and home tiles
    // without a picture of their own (XMB categories, Wszystkie, Glance...).
    bool wallpaper_menus = true, wallpaper_artwork = true, wallpaper_tiles = true;
    bool hide_home_game_background = false;
    bool hide_details_game_background = false;
    // Interfejs → Tło i szkło: spatial upscaler for non-4K backgrounds and wallpapers in Tryb TV
    // (AMD FSR 1.0 EASU + RCAS on Windows, 5-tap Catmull-Rom + CAS on Linux). Temporarily off by default.
    bool wallpaper_upscale = false;
    // Interfejs → Tło i szkło → Tła gier: a picture of another shape than the screen shown whole (its edge fades into
    // the page), cropped to fill the screen, or filling it only when little is lost (artwork_fit.hpp: 21:9 screens);
    // and how clear it is, 0..1 (0.5: the pictures and shades as they are made).
    // Until 1.0.2 a switch saved as artwork_full, until 1.2.0 `automatic` by default and saved as "auto": both are the
    // default now. A chosen `automatic` is saved as "smart".
    enum class ArtworkFit { automatic, whole, fill };
    ArtworkFit artwork_fit = ArtworkFit::fill;
    float artwork_clarity = 0.5f;
    // With `automatic`: how much larger a picture shown whole is drawn, percent (100..150, in tens). A store's wide banner
    // leaves the lower part of the screen to the page; larger, it covers more of it and loses its sides, from the middle out.
    int artwork_zoom = 100;
    // Extra dark vignette over the home backdrop / video (Mist, PSFive, XMB, Snitch).
    enum class BackdropFade { bottom, left, diagonal, both };
    BackdropFade backdrop_fade = BackdropFade::both;
    // Media i dane → Okładki → Tła gier w 4K: keeps up to 3840×2160 in the disk cache and prefers 4K
    // Steam / SteamGridDB heroes over local 1920×620 copies.
    bool backgrounds_4k = false;
    // Interfejs → Start (src/app/boot_video.cpp): a startup video from SteamDeckRepo or disk, kept in
    // <config>\boot_videos; empty: none. boot_video_random picks any stored video on startup.
    std::filesystem::path boot_video_file;
    uint32_t boot_video_id = 0;
    std::wstring boot_video_title;
    bool boot_video_random = false;
    bool boot_video_fill = false; // false: fit whole frame (16:10 intact); true: cover-fill 16:9 screen.
    // Interfejs / Emulacja: play the console's startup video with audio on top when launching an
    // emulated game (src/app/emulation_intro.cpp) instead of Launchme's launch animation.
    bool emulation_launch_intro = true;
    // Interfejs → Start: the CRT bow + vertical light trail when closing (src/ui/exit_renderer.cpp).
    bool exit_animation = true;
    enum class ExitStyle { trail, smear, tv, tiles };
    ExitStyle exit_style = ExitStyle::trail;
    bool boot_logo = true; // Tryb TV starts with launchme's logo and its tune, instead of a video.
    // Mniej ruchu: 0 off; otherwise what it switched off, to bring back (settings_actions.cpp, setLessMotion).
    int less_motion = 0;
    bool quick_bar_fold = true; // Tryb TV's bottom bar: beyond six items the rest under Więcej.
    int tv_text = 0; // Tryb TV's text and buttons: 0 as designed, 1 larger, 2 the largest.
    uint32_t exit_color_rgb = 0x57D1F0; // 0 = interface accent (ui_accent_rgb / desktop_accent_rgb).
    // Tryb TV: Wszystkie, Glance and Towarzyszka (with Dodaj grę) as tiles of the first row in
    // every layout, leading or closing it; layout: each layout's own way (floating widgets).
    enum class HomeTiles { layout, first, last };
    HomeTiles home_tiles = HomeTiles::layout;
    bool add_game_tile = false; // A "+" tile opening Dodaj grę.
    bool stores_tile = false;   // A tile opening Sklepy (the bottom bar may be off).
    // PSfive: Down from Graj / … scrolls to the game's details, screenshots and similar games.
    bool psfive_details = true;
    // PSfive: a sentence or two about the focused game between its logo and Graj / … (as on the PS5).
    bool psfive_summary = true;
    // Szczegóły (Tryb TV and the desktop window): the game's screenshots and similar games below its cards.
    bool details_media = true;
    // The game menu as a large scrollable dialog with an icon beside each option.
    bool menu_dialog = true;
    bool menu_side = false; // The same rows in a panel from the right, as the widgets; wins over menu_dialog.
    // Ustawienia > Biblioteka > Gry emulowane: the ROM folder read by launchme's own parsers
    // (src/library/emulation_scan.hpp; Steam ROM Manager's shortcuts of emulated platforms and its
    // collections are then left out; with no ROM folder found the shortcuts stay), or those shortcuts.
    enum class EmulationSource { roms, steam };
    EmulationSource emulation_source = EmulationSource::roms;
    std::filesystem::path emulation_roms; // Empty: the one ES-DE or EmuDeck names.
    std::vector<std::filesystem::path> emulation_roms_extra; // More ROM folders (other drives), scanned the same way.
    // Ustawienia > Biblioteka > Emulacja (src/library/emulators.hpp): an emulator's program and its
    // arguments set by hand (emulator ID -> empty fields: found on its own, its default), and the
    // emulator a system folder starts with (system -> emulator ID; absent: the first one found).
    struct EmulatorOverride {
        std::filesystem::path program;
        std::wstring arguments;
        bool operator==(const EmulatorOverride&) const = default;
    };
    std::map<std::string, EmulatorOverride> emulator_overrides;
    std::map<std::string, std::string> system_emulator;
    std::map<std::string, std::filesystem::path> system_roms; // System ID -> ROM folder override.
    // Metro: a white page with dark text (the light theme of Windows Phone).
    bool metro_light = false;
    // Snitch: the dock's News/eShop/Album/Controllers discs in colour, as on the real Switch.
    bool snitch_colour_icons = true;
    // The side panel (src/app/side_panel.cpp): everything of the bottom bar in the drawer, with its sections as icons at
    // its edge.
    bool panel_combined = true;
    // Szczegóły gry in the TV mode: a card over the blurred home instead of a whole page.
    bool details_window = false;
    bool settings_icons_top = false; // Ustawienia of Tryb TV: the categories as a row of tiles over the list.
    uint32_t glass_rgb = 0;       // Odcień szkła: a light colour over every glass pane; 0: none.
    float glass_rgb_level = 0.4f; // How much of it.
    enum class BladeShape { classic, arc, straight };
    enum class BladeArt { posters, squares, landscape };
    BladeShape blade_shape = BladeShape::arc;
    BladeArt blades_art = BladeArt::posters;
    bool blades_categories = false; // Blades: the categories as a strip at the top too.
    // Blades: which tiles stand under the games, and on the player's page.
    bool blades_library = true, blades_stores = true, blades_downloads = false, blades_shots = false, blades_glance = true, blades_assistant = true, blades_music = false;
    bool blades_achievements = true, blades_longest = true, blades_gallery = true, blades_phone = true;
    bool strips_slanted = true; // Strips: slanted edges, or straight ones.
    // Gablota: what is behind the box (dark, the box's colour, paper, the player's wallpaper, the game's picture or video)
    // or one plain colour) and its letters (thin and small ones, or heavy).
    enum class ShowcaseGround { night, colour, paper, wallpaper, game, solid };
    enum class ShowcaseColour { box, museum, sand, navy, graphite, accent }; // The plain one.
    enum class ShowcaseLetters { thin, bold };
    ShowcaseGround showcase_ground = ShowcaseGround::colour;
    ShowcaseLetters showcase_letters = ShowcaseLetters::thin;
    ShowcaseColour showcase_colour = ShowcaseColour::museum;
    // The names one under another, or along a line at the foot; in the rows' own order, or by the release date of the games
    // and consoles; the consoles in 3D in place of their logos, once downloaded (src/app/console_pack.cpp).
    enum class ShowcaseOrder { usual, oldest, newest };
    ShowcaseOrder showcase_order = ShowcaseOrder::usual;
    bool showcase_across = false, showcase_consoles = true;
    bool showcase_timeline = false; // A thin line of years beside the names, from the console's own.
    bool album_slanted = true;  // The library's Album: a slanted edge and a leaning poster, or both straight.
    // Glassy: three smoked frosted-glass columns with subtle customisation.
    enum class GlassyTint { dark, neutral, cover };
    float glassy_dim = 0.50f;
    GlassyTint glassy_tint = GlassyTint::dark;
    bool glassy_large_tiles = true;
    bool glassy_title = false;
    bool glassy_list_meta = false;
    bool glassy_visualizer = true;
    bool glassy_video = true;
    bool glassy_clock = true;
    // Screenshot gallery & capture (src/library/screenshots.hpp, src/app/screenshots.cpp):
    // Custom save folder (empty = Pictures/Launchme), Steam gallery scan, TV tile and bottom bar visibility.
    std::filesystem::path screenshots_folder;
    std::vector<std::filesystem::path> screenshots_extra; // More folders the gallery shows (Minecraft's, an emulator's).
    bool screenshots_steam = true;
    bool screenshots_tile = false;          // Opt-in TV home tile (like add_game_tile); bottom bar is on by default.
    bool glance_tile = false;               // Opt-in TV home tile for Glance (when Glance is enabled).
    bool screenshots_bar = true;
    bool shortcuts_direct = false; // Desktop and menu shortcuts start the game itself, not Launchme (game_links.cpp).
    // Bitmask of optional items shown on Tryb TV's bottom quick bar (quick_menu::bar_item).
    uint32_t quick_bar_mask = 0x7Fu;
    // Soundtrack player (src/app/music_player.cpp): independent of AppSettings::game_music.
    bool music_tile = false;                // TV home tile "Muzyka" (configurable in Dostosuj wygląd).
    bool friends_bar = true;                // Bottom bar "Znajomi": who is playing or online in a small panel.
    bool music_bar = true;                  // Bottom bar mini-widget "Muzyka" (synced with quick_bar_mask).
    bool music_mute_on_game = true;         // Pause/mute soundtrack playback while a game is running.
    bool music_resume_tv = false;           // Resume last played soundtrack when starting in TV mode.
    bool music_resume_desktop = false;      // Resume last played soundtrack when starting in Desktop mode.
    float music_player_volume = 0.55f;      // Independent volume of the soundtrack player (0..1).
    bool screenshots_jpeg = false;          // false: lossless PNG, true: JPEG 92%.
    bool clips = false;                     // Keep the last 30 seconds of the game in play in memory (src/app/clips.cpp).
    bool screenshots_outside_games = true;  // Allow taking screenshots when no game is running.
    // Built-in capture shortcuts (when custom_* is non-zero, the recorded custom binding wins).
    enum class ScreenshotKey { alt_f12, f12, ctrl_shift_s, alt_s, print_screen, none };
    enum class ScreenshotPad { guide_rb, guide_rt, view_rb, lb_rb_view, none };
    ScreenshotKey screenshot_key = ScreenshotKey::alt_f12;
    ScreenshotPad screenshot_pad = ScreenshotPad::guide_rb;
    uint32_t screenshot_custom_vk = 0;      // Win32 VK_* code (0 = use screenshot_key preset).
    uint32_t screenshot_custom_mods = 0;    // Win32 MOD_ALT/MOD_CONTROL/MOD_SHIFT/MOD_WIN bitmask.
    uint32_t screenshot_custom_pad = 0;     // PadReading::buttons bitmask (0 = use screenshot_pad preset).
    bool screenshot_custom_pad_lt = false;  // Whether analog L2/LT is part of the custom pad chord.
    // System → Streaming (Sunshine / Apollo): integration toggle, host URL, username, and opted-in games.
    bool show_battery = true, show_wifi = true; // On the home screen of a computer with a battery (src/app/device_status.cpp).
    // What stands at the top of the home: the categories (each layout's own way), the launcher's tabs (Start, Biblioteka,
    // Ustawienia, Więcej: src/app/main_tabs.cpp) or nothing. XMB, Snitch and Glassy have a menu of their own.
    enum class HomeTop { categories, tabs, hidden };
    HomeTop home_top = HomeTop::tabs;
    bool home_inside = false; // A console's or store's tile opens in its own row (src/app/home_inside.cpp).
    bool phone = false;     // launchme in the phone's browser (src/app/phone.cpp).
    bool phone_remote = true, phone_keyboard = true, phone_games = true, phone_friends = true, phone_shots = true; // What a phone may do.
    int phone_live_port = 0; // A mod's page for the phone (src/net/phone_live.hpp); 0: only the known ones.
    int phone_port = 47850;
    bool sunshine_enabled = false;
    std::wstring sunshine_url;
    std::wstring sunshine_user;
    std::set<std::string> sunshine_games; // Game keys with per-game Sunshine / Apollo shortcuts.
    // Integracje i AI → Moonlight: streaming client, host target, defaults, and combined Play/Stream button.
    bool moonlight_button = false;
    std::wstring moonlight_path;
    std::wstring moonlight_host;
    std::wstring moonlight_host_mac;
    int moonlight_width = 0;
    int moonlight_height = 0;
    int moonlight_fps = 60;
    int moonlight_bitrate = 30000;
    int moonlight_codec = 0;         // 0 auto, 1 H.264, 2 HEVC, 3 AV1
    int moonlight_audio = 0;         // 0 stereo, 1 5.1, 2 7.1
    int moonlight_display = 0;       // 0 fullscreen, 1 borderless, 2 window
    bool moonlight_hdr = false;
    bool moonlight_audio_on_host = false;
    bool moonlight_virtual_display = false;
    std::map<std::string, std::string> moonlight_game_overrides; // gameKey -> serialized StreamSettings
    // SDK 6 game companion plugins enabled per game (e.g. Screen Translator): gameKey -> plugin IDs.
    std::map<std::string, std::set<std::string>> plugin_companions;
    // Media i dane → PCGamingWiki: technical facts lookup and badge visibility in game details.
    bool pcgw_enabled = true;
    bool pcgw_badges = true;
    // Media i dane → ProtonDB (Linux): ProtonDB's and Steam Deck's ratings fetched and shown (pane, Szczegóły).
    bool protondb = true;
};

// The name or nickname she may call you by (AppSettings::companion_user_name): trimmed, one line,
// at most 40 characters, without control characters or the marks her texts use (‹ › |).
std::wstring companionUserName(std::wstring_view text);
AppSettings parseAppSettings(std::string_view text);
AppSettings loadAppSettings();
AppSettings loadAppSettings(const std::filesystem::path& file);
bool saveAppSettings(const AppSettings& settings);
std::string settingsText(const AppSettings& settings); // As the file holds them.
bool saveAppSettings(const AppSettings& settings, const std::filesystem::path& file);

std::filesystem::path userConfigDirectory();
// The signed-in person's own files (settings, library state, journal, the assistant's memory): the folder
// above for the owner, <it>/profiles/<id> for anyone else (profiles.hpp). Set once at the start, before any
// worker; changing person starts Launchme's process again.
std::filesystem::path profileDirectory();
void setProfileDirectory(std::filesystem::path folder); // Empty: the owner's.
// Someone else's settings: their own lines in one file, the computer's in the owner's (settings_owner.hpp).
AppSettings loadPersonSettings(const std::filesystem::path& computers_file, const std::filesystem::path& persons_file);
bool savePersonSettings(const AppSettings& settings, const std::filesystem::path& computers_file, const std::filesystem::path& persons_file);
// Environment variables take precedence over files in %LOCALAPPDATA%\Launchme.
// The key files are encrypted for this user (protected_file.hpp); a plain one-line file (written by hand,
// or by 0.7.12 and older) is read and then encrypted in place.
std::wstring userSecret(const wchar_t* environment, const wchar_t* filename);
std::wstring userSecretFile(const std::filesystem::path& file);
// Settings → Library: writes the key file, encrypted; empty input removes it.
bool saveUserSecret(const wchar_t* filename, std::wstring_view value);
bool storedUserSecret(const wchar_t* filename);
