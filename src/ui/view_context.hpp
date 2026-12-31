#pragma once

#include "../library/save_resume.hpp"
#include "../model/game_badge.hpp"
#include "../model/notification.hpp"
#include <string>
#include <unordered_set>
#include "../friends/steam_friends.hpp"
#include "settings_view.hpp"
#include "profiles_view.hpp"
#include "theme_studio.hpp"
#include "context_menu.hpp"
#include "quick_menu.hpp"
#include "flix_rail.hpp"
#include "../model/game_details.hpp"
#include "../plugins/time_comparison.hpp"
#include "artwork_browser.hpp"
#include "device_panel.hpp"
#include "crop_editor.hpp"
#include "library_controls.hpp"
#include "catalog_layout.hpp"
#include "achievements_view.hpp"
#include "gog_install_view.hpp"
#include "recomps_view.hpp"
#include "stream_dialog_view.hpp"
#include "custom_game_view.hpp"
#include "file_browser_view.hpp"
#include "library_manager_view.hpp"
#include "../model/game_session.hpp"
#include "../platform/sensors.hpp"
#include "../platform/media_session.hpp"
#include "../model/devices.hpp"
#include "screensaver.hpp"
#include "identify_view.hpp"
#include "bulk_covers_view.hpp"
#include "dualsense_setup_view.hpp"
#include "plugin_page.hpp"
#include "../model/game_fps.hpp"
#include "../platform/display_mode.hpp"
#include "device_popup.hpp"
#include "drawer_page.hpp"
#include "places.hpp"
#include "hub_layout.hpp"
#include "side_panel.hpp"
#include "finder_view.hpp"
#include "../platform/power.hpp"
#include "friends_layout.hpp"
#include "image_decoder.hpp"
#include "metro_layout.hpp"
#include "onscreen_keyboard.hpp"
#include "downloads_view.hpp"
#include "screenshots_view.hpp"
#include "music_player_view.hpp"
#include "glance_view.hpp"
#include "big_box_view.hpp"
#include "console_model.hpp"
#include "game_manual_view.hpp"
#include "profile_view.hpp"
#include "recap_view.hpp"
#include "notification_center_view.hpp"
#include "update_view.hpp"
#include "aurelia_view.hpp"
#include "friend_chat_view.hpp"
#include "companion_view.hpp"
#include "home_widgets.hpp"
#include "desktop_sheet.hpp"
#include "empty_library.hpp"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

enum class ScreenMode { shelves, library, search, settings, platform_games, store, details, artwork, devices, crop, plugin_page, downloads, glance, companion, screenshots, music };
inline bool gridScreen(ScreenMode screen) {
    return screen == ScreenMode::library || screen == ScreenMode::search || screen == ScreenMode::store;
}

// Right drawer home: clock header and tiles (friends_layout::dashboard). The Steam
// friends list replaces the tiles while `list` is set.
struct DrawerDashboard {
    bool list = false;
    int focus = 0; // Focused friends_layout::dashboard::Tile.
    std::wstring time, date;
    sensors::Reading sensors;
    bool discord_running = false;
    std::wstring discord_line; // Discord inside Launchme: its call or what is unread; empty: it is another program.
    friends_layout::dashboard::Layout layout;
    float scroll = 0, edit_seconds = 0;
    bool editing = false, grabbed = false;
    // The profile tile: the player's name and initials, this week's play time and what it held.
    std::wstring profile_name, profile_initials, profile_value, profile_caption;
    std::array<float, 7> profile_week{}; // Each day's share of the week's longest one (a small chart).
    media_session::State media;          // Multimedia: the system's media session.
    int downloads = 0, downloads_moving = 0; // Pobierania: games in the list, transferring now.
    std::wstring download_title;         // The first transferring (else listed) game.
    std::optional<float> download_fraction;
    std::vector<devices::Controller> controllers; // Kontrolery: the connected pads.
    bool clip_saving = false;            // Klip: being written now.
    places::Tile game;                   // Gra: the one in play, its picture and how long it has been played.
    bool game_tool_asked = false; // The chosen one closes the game and waits for a second press.
    std::vector<std::pair<wchar_t, std::wstring>> game_tools; // Its buttons: the glyph and, for the focused one, what it does.
    int game_tool = -1;                  // The focused one; -1: the tile itself.
    float volume = -1;                   // Dźwięk: the system output 0..1 (-1 unknown).
    bool muted = false;
    std::optional<BatteryStatus> battery; // Zasilanie: none on a desktop computer.
    std::wstring power_value, power_caption, network_value, network_caption;
    bool wifi_on = false, bluetooth_on = false; // Sieć.
    std::optional<int> wifi_signal;
    bool show_uninstalled = false, show_private = false; // The quick switches under the tiles.
};

// First-run walkthrough (src/app/tour.cpp, src/ui/tour_renderer.cpp, geometry in tour_view.hpp).
struct TourView {
    // The panel the step opened: the spotlight follows it as it slides in.
    enum class Target { none, category_menu, category_rail, xmb_row, drawer, quick_bar, menu, area };
    int step = 0, steps = 1;
    float alpha = 1;    // The whole overlay, fading in and out.
    float fade = 1;     // Step content and spotlight after a step change, 0..1.
    float progress = 1; // Fill of the current stepper segment (the quick bar: icons shown so far).
    std::wstring title, tag, body;          // Card: tag is a small label after the title.
    std::wstring bubble_title, bubble_body; // Next to the spotlight.
    Target target = Target::none;
    settings_ui::Rect area{}; // Target::area: tabs, or the blades at a side.
    float drawer = 0;         // Target::drawer: how wide it is.
    bool card_bottom = false; // tour::Layout::bottom.
    int button = -1, hover_button = -1; // tour::Button with keyboard/pad focus (-1: the tiles have it) and under the mouse.
    bool back = false, last = false;    // Back is shown; the last step says "Gotowe".
    // Last step: the layout tiles.
    bool layouts = false;
    int layout_choice = 0, focus_tile = -1, hover_tile = -1, preview_option = -1;
    float preview_seconds = 0;
    std::array<std::wstring, settings_ui::home_layout_count> layout_descriptions; // Indexed like AppSettings::HomeLayout.
    struct Setup { std::wstring title, line; wchar_t icon = 0; bool done = false; };
    std::vector<Setup> setup; // The last step's cards (src/app/first_steps.hpp); focus_tile and hover_tile are theirs then.
};

// Bottom-right button hints (src/app/input_hints.cpp, src/ui/hints_renderer.cpp). The device decides
// the glyphs: keycaps, or the pad family's buttons by position (A = the bottom face button).
enum class HintButton { accept, back, menu, search, drawer, home, shoulders, type, stick_press, stick_left, wifi, battery }; // stick_press: R3, stick_left: L3.
enum class HintDevice { keyboard, xbox, playstation, nintendo };
// wifi, battery: no button but the device's state, drawn first (src/app/device_status.cpp): `level` in percent.
struct InputHint { HintButton button; std::wstring label; std::wstring key; bool disabled = false; int level = 0; bool charging = false; }; // key: a keycap caption other than the default.

// Towarzyszka (src/app/companion.cpp, src/ui/companion_renderer.cpp): her pose and the state
// of the home tile, the bubble and the chat screen as one frame shows them.
struct CompanionView {
    const companion_ui::Feed* feed = nullptr;
    companion::Look look{};
    std::wstring name, persona, key, status;
    avatar::Pose pose;
    bool tile = false;     // Her free-standing home tile is shown (fading in with tile_alpha): default, PSfive.
    bool pill = false;     // Her Flix pill is shown instead (tile_alpha too).
    settings_ui::Rect spot{}; // That tile or pill (home_widgets::spots); Metro and XMB draw her in their own tile.
    float tile_alpha = 1, tile_hover = 0;
    float entrance = 1;    // Her jump out of the tile on start (companion_ui::entranceDrop).
    std::wstring bubble;   // The revealed part of her home line.
    std::vector<companion::GameMention> bubble_mentions;
    float bubble_alpha = 0;
    bool bubble_waiting = false;
    const companion_ui::Chat* chat = nullptr; // ScreenMode::companion.
    const companion_ui::Picker* picker = nullptr;
    std::optional<std::pair<float, float>> link_pointer;
    // An ended conversation: what the field says instead ("… odpoczywa · wróci za 25 min") and
    // whether "Nowa rozmowa" can start one yet. A history one: what the field says.
    std::wstring chat_note;
    bool can_restart = false;
    std::shared_ptr<const std::vector<uint8_t>> photo; // The picture she sent in this chat (Message::photo).
    // Another companion in the chat (CompanionGuest): her look, name and pose; duo 0 away … 1
    // beside the host; leaving: she is running off (else coming in or staying).
    std::optional<companion::Look> guest;
    std::wstring guest_name, guest_persona;
    avatar::Pose guest_pose;
    float duo = 0;
    bool guest_leaving = false;
    std::vector<std::wstring> diagnostics; // "…" → Pokaż diagnostykę: its heading, then one line each.
    // Gamification on: the host's level (1–50) and her sympathy bar towards the next one (0–1).
    bool affinity = false;
    int affinity_level = 1;
    float affinity_progress = 0;
    float affinity_pulse = 0; // 1 → 0 after a level up.
    int streak = 0;           // Days in a row (shown from 2).
    int affinity_card = 0;    // Her card for the player still live (affinity::Card: 0 none, 1 yellow, 2 red).
    float affinity_card_pulse = 0; // 1 → 0 right after it was given.
    // Costume slots (companion_costumes.hpp; 0: her basic outfit): hers and the guest's.
    int costume = 0, guest_costume = 0;
    // Settings → Asystent: every companion's card (companion::characters() order), animated, in her
    // costume; levels 0 unless gamification is on.
    std::vector<avatar::Pose> previews;
    std::vector<int> preview_costumes, preview_levels;
    // "…" → "Umysł i pamięć": nodes on the 3D holographic sphere and telemetry on the right panel.
    struct MindNode {
        enum class Kind { core, context, note, summary, pick, taste, thought, reflection, reading, feeling } kind = Kind::note;
        std::wstring label;    // Beside it on the sphere.
        std::wstring category; // What kind of memory it is (the inspector's badge).
        std::wstring detail;
        std::wstring when;     // How long ago, or where it comes from (the list's right column).
        float x = 0, y = 0, z = 0; // Normalized 3D coordinates (-1..1).
        float weight = 1.0f;
        int parent = 0;
        bool deletable = false;
        bool locked = false;   // Her private matter: closed until she tells the player or he opens it (Odkryj).
        bool masked = false;   // Her hidden thought: drawn masked until the player shows it (Pokaż); `detail` keeps its text.
        bool revealable = false; // A hidden thought: Pokaż/Ukryj (masked or shown in this visit).
        bool excited = false;  // Lit up by Spreading Activation from the player's last message.
        std::optional<companion::Emotion> emotion; // How she felt when this memory was formed.
        std::wstring feeling_label;                // Badge text for her emotion ("Zawstydzona", "Rozbawiona", …).
        std::wstring memory_tier;                  // Badge text for memory tier ("Pamięć krótkotrwała" / "Pamięć długotrwała").
        uint64_t entry_at = 0;
        std::string entry_key;
        std::optional<companion::Feeling> feeling;
        bool matches_filter = true;
    };
    struct MindTelemetry {
        std::wstring bio;
        std::wstring live_thought;      // What is actively on her mind right now (updates live without reopening).
        std::wstring live_thought_kind; // Badge for the live thought ("Teraz myśli", "Ukryta myśl", "Wniosek", …).
        bool live_busy = false;         // True while her model/worker is actively thinking in the background.
        bool live_hidden = false;       // `live_thought` is her hidden thought (<mysl>): Pokaż/Ukryj by a click on the bar.
        bool live_masked = false;       // …and it is masked now.
        std::wstring mood;              // Her mood now, in words (companion_mind.hpp describe).
        std::vector<std::wstring> likes, dislikes;
        int64_t points = 0, next_points = 100;
        int costumes_unlocked = 1, costumes_total = 1;
        int notes_count = 0, summaries_count = 0, picks_count = 0;
        uint32_t avg_latency_ms = 0;
        std::wstring model_name;
    };
    std::vector<MindNode> mind_nodes;
    MindTelemetry mind_telemetry;
};

namespace desktop_ui { struct MetaView; }

struct ViewContext {
    // Desktop mode's library (src/ui/desktop_renderer.cpp) instead of a Tryb TV home; toasts then
    // rise in the bottom-right corner, clear of its top bar.
    const desktop_ui::View* desktop = nullptr;
    // A TV screen shown as a desktop dialog (Ustawienia): its sheet's frame state (desktop_sheet.hpp).
    const desktop_ui::SheetView* desktop_sheet = nullptr;
    const desktop_ui::Menu* desktop_sheet_menu = nullptr; // Szczegóły' "…": the game's menu over the page.
    // Ustawienia docked in the library's place: the sidebar and top bar around it (desktop_ui::View).
    const desktop_ui::View* desktop_chrome = nullptr;
    // Profil docked there: its rectangle in desktop DIPs (Launcher::desktopDock); empty when not.
    float profile_dock_left = 0, profile_dock_top = 0, profile_dock_right = 0, profile_dock_bottom = 0;
    // Urządzenia, kadrowanie or a plugin page inside a desktop sheet: its frame state and title.
    const desktop_ui::SheetView* desktop_embed = nullptr;
    std::wstring desktop_embed_title;
    bool desktop_window = false; // Desktop mode: every screen and dialog in its desktop style.
    desktop_ui::SheetHit desktop_dialog_hover; // The control under the pointer in a desktop dialog.
    bool toast_bottom = false;
    // Tryb TV's pad cursor (src/app/pad_cursor.cpp): on, and the pointer in window pixels; a pad mark beside it.
    bool pad_cursor = false;
    std::optional<std::pair<float, float>> pointer; // The mouse over the window, in layout pixels; none while it is hidden or away.
    float pad_cursor_x = 0, pad_cursor_y = 0;
    // A TV screen inside the desktop window: its window buttons (desktop_ui::stripButton).
    bool window_strip = false, window_max_hover = false, window_maximized = false;
    int window_strip_hover = -1;
    float window_dpi = 1;
    std::vector<InputHint> hints;
    const CompanionView* companion = nullptr;
    HintDevice hint_device = HintDevice::keyboard;
    // Where Glance and Towarzyszka stand on this layout's home (src/ui/home_widgets.hpp).
    home_widgets::Placement home_widgets = home_widgets::Placement::column;
    bool glance_shortcut = false;  // Glance's free-standing tile or Flix pill is shown.
    settings_ui::Rect glance_spot{}; // That tile or pill, at rest.
    float glance_hover = 0;
    float glance_alpha = 1;
    std::wstring glance_key = L"G";
    std::wstring glance_note; // "Za darmo: Sea of Stars", in place of what Glance is.
    const glance_ui::State* glance = nullptr;
    uint64_t glance_now = 0; // Tests: what "2 h ago" counts from.
    const screenshots_ui::State* screenshots = nullptr;
    const music_ui::View* music = nullptr;
    const music_ui::PopupView* music_popup = nullptr;
    music_ui::DesktopBarView music_bar;
    music_ui::NowPlaying panel_music;     // Side panel → Muzyka: live mini-player snapshot.
    std::wstring panel_music_resume;      // Last album title when idle, for one-click resume.
    ImageBytes panel_cover;               // The cover of what plays, or of that album: the picture itself, for either renderer.
    CropFocus panel_cover_focus;
    bool music_playing = false;      // Soundtrack player is currently playing (bar/sidebar/tile indicator).
    int media_cover_slot = -1;       // Renderer music_covers_ slot for dashboard Media tile cover art.
    bool screenshots_bar = true;
    uint32_t quick_bar_mask = quick_menu::bar_item::all;
    const TourView* tour = nullptr;
    const sign_in::View* sign_in = nullptr; // "Kto gra?" (profiles_view.hpp).
    bool guide_overlay = false;
    float guide_opacity = 1;
    // The Guide overlay as the glass game bar (AppSettings::OverlayStyle::glass), with the game's display mode
    // beside the FPS; and Dostosuj wygląd → Nakładka: that overlay over the preview's home, rising (0..1).
    bool overlay_glass = false;
    // Kontrolery / Dźwięk as the compact menu over the bar (device_popup.hpp), and where it stands.
    const device_popup::State* device_popup = nullptr;
    device_popup::Layout device_popup_layout{};
    std::optional<float> device_popup_glide; // Its highlight between the rows (a fractional row).
    bool quick_fps_focus = false; // The glass bar's FPS card has the focus (its options open on A).
    display_mode::Info overlay_display;
    float theme_overlay = 0;
    bool theme_overlay_panel = false; // The side panel is the overlay ("Razem w panelu"), not the bar.
    ImageBytes theme_overlay_picture; // The game behind it.
    bool fps_widget = false, fps_low = false, fps_graph = false;
    bool fps_frametime = false, fps_frametime_spike = false;
    int hud_layout = 0;               // 0: a list, 1: a strip, 2: a strip across the edge of the screen.
    int hud_font = 0;                 // AppSettings::hud_font.
    bool hud_label_colors = false;
    float hud_scale = 1.0f;           // AppSettings::hud_size / 100.
    bool hud_shown = false, hud_cpu_load = false, hud_gpu_load = false, hud_gaps = true; // hud::Look.
    AppSettings::HudCorner hud_corner = AppSettings::HudCorner::top_left;
    uint32_t hud_text_rgb = AppSettings::hud_white; // 0: the interface accent.
    float hud_background = 0.62f;
    std::vector<std::wstring> hud_badges; // "LIMIT 60", "SMOOTH": chips on the widget over the game.
    std::vector<std::string> hud_pins; // Dashboard tiles kept on the game's screen ("fps", "cpu", "gpu").
    game_fps::Reading game_fps;
    const plugin_ui::Page* plugin_page = nullptr;
    const plugin_ui::Page* plugin_drawer = nullptr;
    const drawer_page::State* drawer_page = nullptr; // Zasilanie or Sieć in the drawer, over its widgets.
    std::wstring performance;
    std::wstring launcher_fps; // Shift+F9: compact corner FPS counter.
    int launcher_fps_value = 0;
    ScreenMode screen = ScreenMode::shelves;
    float screen_transition = 1; // 1 = settled; 0..1 = the new screen fades in, rising from 98%.
    bool screen_bend = false;    // Optional classic curved edge bow during screen transitions.
    bool screen_rise = false;    // A game's page: its contents come up from below as they fade in.
    int screen_slide_dir = 0;    // -1 / +1 when stepping between top-bar main tabs.
    // motion_renderer.cpp. fade_serial: another number, and the last frame fades out over this one (a closed window,
    // another screen or category); keep_frame: Windows keeps each frame for that. press_seconds: since the last press.
    uint32_t fade_serial = 0;
    bool motion_enabled = false, keep_frame = false;
    float press_seconds = -1;
    float wallpaper_zoom = 1; // Shared crop: a slow, centred 1% approach in Details, eased back elsewhere.
    std::wstring search_query;
    std::vector<std::wstring> recent_searches; // Shown under the empty search field.
    int recent_search_focus = -1;
    bool clear_history_confirm = false;
    std::wstring library_title;
    const std::vector<settings_ui::Row>* settings_rows = nullptr;
    std::vector<float> settings_toggles; // Per row, 0..1 animated switch position.
    settings_ui::State settings_state;
    std::wstring settings_title;
    std::wstring settings_parent; // A page opened from a page: that page's title (its way back); empty: the category.
    int settings_hover_row = -1, settings_preview_option = -1;
    float enter_hold = 0;    // 0..1 while A / Enter is held on a tile: its frame charging until the menu opens.
    float settings_hold = 0; // 0..1 while A / Enter is held on a home row (Ekran główny i kolekcje): its lift charging.
    int settings_flash_row = -1; // Row flashed 3 times after jumping from Settings search.
    float settings_flash_level = 0;
    int settings_hover_badge = -1; // The row whose badge button (Row::reset) the pointer is over.
    float settings_preview_seconds = 0;
    bool settings_save_failed = false;
    size_t secret_length = 0;
    std::wstring settings_text; // Only Control::text; secrets never reach the renderer.
    size_t settings_text_caret = 0;
    bool secret_selected = false;
    bool secret_cancel = false; // The key/text dialog: Cancel has the focus instead of Save.
    bool secret_browse = false; // The import-path dialog: Browse has the focus.
    std::vector<std::wstring> plugin_menu;
    std::vector<std::string> plugin_menu_glyphs;
    struct PluginWidget {
        std::wstring title, text, icon_text;
        std::string plugin;
        ImageBytes icon;
        std::wstring caption;
        bool idle = false; // Follows the game in play and none is: drawn greyed out.
    };
    std::vector<PluginWidget> plugin_widgets;
    std::wstring store_status;
    std::wstring store_title;
    // Games whose details or artwork are being looked up in the background (gameKey): a small spinner after their name.
    const std::unordered_set<std::string>* identifying = nullptr;
    const GameDetails* game_details = nullptr;
    std::optional<plugins::TimeComparison> detail_comparison;
    std::wstring detail_last_played; // Szczegóły' Czas gry card: "Wczoraj" (empty: never).
    bool detail_text_view = false;   // Szczegóły: the Opis card opened (the whole description over the page).
    float detail_text_scroll = 0;    // Vertical scroll inside Opis modal.
    std::optional<uint64_t> detail_playtime_seconds;
    std::wstring detail_comparison_title;
    int detail_comparison_action = -2;
    const artwork_ui::State* artwork_browser = nullptr;
    const device_ui::State* device_panel = nullptr;
    const crop_ui::State* crop_editor = nullptr;
    const library_ui::State* library_controls = nullptr;
    float library_menu_progress = 0, library_views_progress = 0; // Filter menu, view drawer.
    float library_dropdown_progress = 0;
    library_ui::Panel library_panel = library_ui::Panel::none;    // Drawn while fading out too.
    bool library_list = false;                                    // Library screen in the list view.
    library_view::View library_mode = library_view::View::grid;
    // The TV home's focused game has its own background on the way (or the library is still loading):
    // the wallpaper behind tiles waits instead of showing for the moment it takes (background_renderer.cpp).
    bool home_background_pending = false;
    bool hide_game_background = false;
    library_view::Options library_options;
    float library_search_progress = 0;                            // The library's search field unfolding.
    std::optional<float> library_choice_glide;
    std::optional<float> library_flow; // Półka: Cover Flow's gliding centre (fractional card index); none = the focused card.
    const GameDetails* preview = nullptr;                          // List view: focused game's description.
    bool preview_waiting = false;                                  // ...still on its way (a Steam game's store details).
    struct LibraryRow { std::wstring year, playtime, rating; };
    // The rows in view only, assembled from memory before rendering: library_rows[0] is card library_rows_from's.
    std::vector<LibraryRow> library_rows;
    size_t library_rows_from = 0;
    const LibraryRow* libraryRow(size_t index) const {
        return index >= library_rows_from && index - library_rows_from < library_rows.size() ? &library_rows[index - library_rows_from] : nullptr;
    }
    // Library category tabs (title, games), the shown one and its gliding position.
    struct LibraryTab { std::wstring title; size_t count = 0; std::wstring mark; bool uncounted = false; }; // mark: a studio's logo in place of the title.
    std::vector<LibraryTab> library_tabs;
    std::wstring library_note; // Under the tabs: what the screen is (the board of studio logos).
    // Siatka's "Kolekcje jako kafle" (collection_band): the tiles (name, games, three covers), the focused and
    // pointed ones, the row's sideways slide, the line under them ("Wszystkie gry: 513", the order).
    struct BandTile { std::wstring name, count; std::array<ImageBytes, 4> covers; size_t games = 0; std::wstring logo; wchar_t icon = 0; };
    // Katalog's list (catalog_layout.hpp): what is in it, the shown entry, the focused and the pointer's (-1: none).
    bool catalog_shown = false;
    std::vector<catalog_layout::Entry> catalog;
    int catalog_active = -1, catalog_focus = -1, catalog_hover = -1;
    float catalog_scroll = 0;
    std::optional<float> catalog_glide;
    bool band = false;
    std::vector<BandTile> band_tiles;
    // Guide over a game, Przełącz grę: the running and suspended games rising from its button (the game in
    // front first, nearest the bar), and the chosen row; empty while it is shut.
    struct SwitcherRow { std::wstring name, status; ImageBytes cover; bool current = false, frozen = false; };
    std::vector<SwitcherRow> game_switcher;
    int game_switcher_selected = -1;
    std::optional<float> game_switcher_glide; // The highlight's row, fractional while it springs to the chosen one.
    int band_focus = -1, band_hover = -1;
    float band_slide = 0;
    std::wstring band_summary, band_order;
    int library_tab = 0;
    std::optional<float> library_tab_glide;
    std::vector<LibraryTab> store_tabs; // The Stores page: one tab per store plugin, in place of the page title.
    int store_tab = 0;
    // Metro and Flix home (their "Pasek kategorii" option): the same strip at the top in the middle.
    // home_tab: the shown category's (fractional while gliding) index; home_tabs_focus: Metro's Up from the tiles.
    std::vector<LibraryTab> home_tabs;
    // "Pasek u góry" (main_tabs.hpp): the tabs shown now, the focus (main_tabs::no_focus: elsewhere), the category beside them.
    bool main_top = false, home_categories_off = false;
    std::vector<std::wstring> main_tabs;
    float main_tab = 0, main_tabs_alpha = 1, main_tabs_taken = 0, main_tabs_top = 0;
    int main_tabs_focus = -2, main_more = 0;
    std::optional<float> main_more_column, main_more_row;
    std::wstring main_category;
    bool main_category_back = false, main_category_next = false;
    float home_tab = 0, home_tabs_alpha = 1;
    float home_tabs_taken = 0; // The width of what stands right of the strip (library_tabs::home).
    bool home_tabs_focus = false;
    bool strip_hints = false; // The small LB/RB (PgUp/PgDn) caps beside a category strip (Podpowiedzi przycisków on).
    bool hint_colors = false;
    AppSettings::HintStyle hint_style = AppSettings::HintStyle::glass; // Interfejs → Wygląd podpowiedzi.
    float hint_scale = 1;     // Interfejs → Rozmiar podpowiedzi: the bottom-right hints only.
    bool hints_clean = true;  // Interfejs → Podpowiedzi bez tła: the bottom-right hints without their glass pill.
    bool qe_categories = false; // Interfejs → Tryb TV: Q / E in place of PgUp / PgDn.
    bool grid_back = false; // Library, Search, Store: Back (top left) has the keyboard/pad focus.
    const downloads_ui::State* downloads = nullptr; // ScreenMode::downloads; rows match the cards.
    int downloads_moving = 0; // Games transferring now: a count on the quick bar's Pobierania icon.
    bool logo_pending = false; // Includes the download/cache lookup, before the renderer starts decoding.
    // Quick vertical scrolling: the focused game's initial over a dimmed screen.
    std::wstring scroll_letter;
    float scroll_letter_alpha = 0;
    const recomps_ui::State* emulator_setup = nullptr; // Konfiguracja emulacji, while open.
    const recomps_ui::State* recomp = nullptr; // Recompy's screen of one game, while open.
    const gog_install_ui::State* gog_install = nullptr;
    const big_box::State* big_box = nullptr; // How Big Box's box is turned.
    const manual_ui::State* manual = nullptr; // Instrukcja, while open or fading out.
    const recap_ui::State* recap = nullptr;     // Podsumowanie, over the profile.
    const profile_ui::State* profile = nullptr; // Profil, while open or fading out.
    const notifications_ui::State* notification_center = nullptr;
    float notifications_progress = 0; // Centrum powiadomień.
    int notifications_unread = 0;
    bool notifications_dnd = false;
    aurelia_ui::State* aurelia = nullptr; // The renderer records its measured note and visible rows.
    bool theme_scene = false; // The home screen is drawn into the studio's preview (not the desktop window).
    const theme_ui::State* theme_studio = nullptr; // Dostosuj wygląd, over everything but the walkthrough.
    update_ui::WhatsNew* whats_new = nullptr; // Co nowego after an update; the renderer records the text's height.
    const desktop_ui::MetaView* tv_meta = nullptr; // Tryb TV: Edytuj metadane (the desktop dialog, on the TV canvas).
    const custom_game_ui::State* custom_editor = nullptr; // Settings → Library add/edit panel.
    ImageBytes custom_poster; // Its poster beside the fields (custom_game_ui::State::poster says why there is none).
    std::array<ImageBytes, 7> props_art; // Unified Game Properties → Grafika: cover, poster, landscape, hero, logo, disc, box scan previews.
    ImageBytes meta_poster;   // Edytuj metadane: the game's poster (else its cover) beside the fields.
    bool meta_shown = false;  // Edytuj metadane is drawn (open or fading away), in Tryb TV or the window.
    float meta_motion = 1, editor_motion = 1; // Edytuj metadane's and Dodaj / Edytuj grę's entrance and exit, 0..1.
    float aurelia_motion = 1;                 // Aurelia's pages (Tryb TV): the same.
    const file_browser::State* file_browser = nullptr;    // The launcher's file picker, over everything.
    const settings_ui::ColorEditor* color_editor = nullptr; // Settings: "Inny…" colour.
    const library_manager_ui::State* library_manager = nullptr;
    bool detail_favorite = false;
    float detail_favorite_pulse = 0; // 1 → 0 after toggling favourite.
    bool detail_more = true;
    int detail_favorite_action = -2, detail_collections_action = -2;
    int detail_collection_count = 0;
    int detail_versions_action = -2;
    int detail_stream_action = -2; // Combined Moonlight button beside Graj / Instaluj.
    const stream_dialog_ui::State* stream_dialog = nullptr;
    std::vector<stream_dialog_ui::RowInfo> stream_dialog_rows;
    int detail_versions_count = 0; // The game's copies (Zmień wersję): the count in its circle.
    bool details_loading = false;
    bool detail_description_card = true, detail_facts_card = true; // Szczegóły: the cards that have something to say (detailsActions).
    const identify_ui::State* identify = nullptr;
    const bulk_covers_ui::State* bulk_covers = nullptr;
    const dualsense_setup_ui::State* dualsense_setup = nullptr; // Obsługa DualSense przez Bluetooth.
    std::wstring rating_label;
    int detail_rating = -2, detail_identify = -2;
    int detail_action = 0;
    int detail_hover = -3; // Pointer hover target on Szczegóły (-3 none).
    int detail_achievements = -2;                            // Details action of the achievements row; -2 = none.
    const achievements_ui::State* achievements = nullptr;    // Szczegóły → Osiągnięcia, over the details.
    std::wstring primary_action;
    bool primary_enabled = true;
    float grid_scroll = 0;
    float band_scroll = 0; // Siatka's collection tiles: the games' scroll as their tiles show it (eased).
    // Games with every achievement unlocked (their keys): a gold edge on their tiles and posters.
    std::wstring category;
    bool main_row = true;
    float menu_progress = 0;
    float launch_progress = 0;
    float launch_animation_seconds = -1; // -1 inactive; a brief zoom of the launched game's cover.
    float launch_animation_ending = -1;  // Seconds into its fade-out; -1 while it stays.
    std::wstring launch_animation_title;
    std::wstring launch_platform;                                   // What its disc or cartridge looks like.
    AppSettings::LaunchCentre launch_centre = AppSettings::LaunchCentre::logo;
    bool launch_status = true;
    size_t launch_artwork_index = static_cast<size_t>(-1);
    int menu_selected = 0;
    std::vector<std::wstring> menu_plugins;
    bool menu_suspend = false; // Context menu shows "Wstrzymaj" (experimental quick resume).
    bool menu_session = false; // Running or suspended: "Zamknij grę" replaces "Ponów grafiki".
    bool menu_detail_options = false, menu_folder = false, menu_exclude = false;
    bool menu_hide = false, menu_hidden = false, menu_private = false; // Details options: "Ukryj" / "Pokaż", "Jako prywatna".
    bool menu_remove = false; // "Usuń z biblioteki" (red, last).
    bool menu_uninstall = false, menu_launch = false; // "Odinstaluj" (red, last) / Details' "Opcje uruchamiania".
    bool menu_compat = false; // Details' "Proton / Wine" (Linux).
    bool menu_extras = false;    // "Dodatki gry…" (Launcher::extrasAvailable).
    bool menu_shortcuts = false; // Details' "Skróty" (the game can have shortcuts).
    bool menu_metadata = false; // Details' "Edytuj metadane".
    bool menu_aurelia = false;
    std::wstring menu_steam_account; // Details' "…": the account a Steam game starts from; empty: no choice.
    // Flix → Pasek boczny (src/ui/flix_rail.hpp): its icons, the focused and hovered one (-1: none), the
    // row in view's own (-1: another row), and how much of it shows.
    std::vector<flix_rail::Item> flix_rail;
    int flix_rail_focus = -1, flix_rail_hover = -1, flix_rail_active = -1;
    std::optional<float> flix_rail_glide; // The white disc's place, a fractional icon (springs to flix_rail_focus).
    float flix_rail_alpha = 1;
    const std::vector<desktop_ui::MenuItem>* tile_menu = nullptr;
    std::wstring tile_title, collection_logo;
    std::unordered_map<size_t, std::wstring> collection_logos;
    std::unordered_map<std::string, wchar_t> collection_icons; // A plugin's list (Game::source_id): its icon over the covers.
    bool moving_tile = false;
    context_menu::Rows menu_rows{};  // The menu's rows as Launcher::menuRows builds them (every flag, the studio's too).
    std::wstring aurelia_cloud;
    // Szczegóły: the cloud icon after "…" (Aurelia-managed games), its state and its action's index.
    std::optional<aurelia::CloudState> detail_cloud;
    int detail_cloud_action = -2;
    // The details page's game: its mods found in its folder (Opcje uruchamiania → Mody), a badge each on a
    // line of their own under the facts; empty: none, not scanned yet, or the badges are off.
    std::vector<GameBadge> mod_badges;
    struct PluginPill { std::wstring text; wchar_t icon = 0; float width = 0; float expand = 1.0f; };
    std::vector<PluginPill> plugin_pills; // Among the page's buttons (details_layout::pill_action): opens the plugin's choice.
    std::wstring mod_tip, mod_tip_title; // The line under the buttons: recommended mods, or what a plugin has for the game.
    std::vector<GameBadge> tech_badges; // PCGamingWiki + Anti-Cheat chips drawn at the top of Information.
    int detail_close_action = -2; // "Zamknij grę" beside Wróć while the game runs; -2 = none.
    bool menu_beside = false;  // The game menu opens beside the card (XMB, Flix, list view).
    std::optional<settings_ui::Rect> menu_anchor;
    // With Quick Resume off, failed recoveries still show their frozen state.
    const std::map<std::string, GameSession>* sessions = nullptr;
    bool sessions_frozen_only = false;
    // On-screen keyboard (pad X): its state while shown or sliding out, and its field's text.
    const osk::State* keyboard = nullptr;
    float keyboard_progress = 0;
    std::wstring keyboard_text;
    std::vector<std::wstring> keyboard_suggestions; // Launch options / DLL autocomplete pills over the OSK.
    bool keyboard_pad = false; // The keys show the pad button that does the same (X erases, Y a space, Start done).
    size_t keyboard_caret = 0; // Insertion point within keyboard_text.
    size_t search_caret = 0;   // Insertion point within search_query.
    size_t desktop_text_begin = 0, desktop_text_end = 0; // The desktop window's focused field: its selected range.
    int exit_prompt = -1; // Selected exit_prompt::Choice; -1 = closed.
    // Another question in the same prompt (moving videos); empty: the exit question.
    std::wstring prompt_question;
    std::array<std::wstring, 3> prompt_labels;
    std::array<std::wstring, 2> save_dates; // Conflict: the cloud and local dates on their respective buttons.
    bool prompt_danger = false; // Its first answer destroys something (Usuń kolekcję): drawn red.
    uint8_t prompt_danger_mask = 0; // Optional per-button danger bitmask (bit i = answer i is destructive).
    std::wstring prompt_body;   // What the answer changes, under the question (the desktop window's dialog).
    float exit_progress = -1; // -1 inactive, 0..1 one-shot fade to black.
    AppSettings::ExitStyle exit_style = AppSettings::ExitStyle::trail;
    std::vector<InputHint> launch_hints; // The ways out of the starting game's picture.
    float boot_logo_seconds = -1; // The logo's start animation; < 0: none.
    size_t frozen_games = 0;
    int power_menu = -1; // Selected row of power_labels; -1 = closed.
    float power_entrance = 1; // 0..1 since it opened: it rises from below as it fades in.
    std::vector<std::wstring> power_labels;
    std::vector<bool> power_gaps, power_danger; // power_menu::gaps / danger of each row.
    std::vector<wchar_t> power_icons;           // power_menu::icon of each row.
    // The layer's header when it is not Zasilanie (the widget's options): title, subtitle, icon; empty / 0: Zasilanie's.
    std::wstring power_title, power_subtitle;
    // The widget options' rows: a switch on the right (-1: none, 0 off, 1 on) or a value with arrows; scrolled (rows hidden above / below).
    std::vector<int> power_switches;
    std::vector<std::wstring> power_values;
    bool power_wide = false, power_more_above = false, power_more_below = false;
    wchar_t power_header_icon = 0;
    // Default home (AppSettings::shelves_hero_facts): the focused game's facts centred under its logo
    // (capitalised heading, value); the platform's mark is drawn for hero_platform. Empty: off.
    struct HeroFact { std::wstring heading, value; };
    std::vector<HeroFact> hero_facts;
    std::wstring hero_platform;
    // Kinowy (side and column scrolling): the focused game's extra facts beside its year and genres,
    // each empty when its view option is off or unknown.
    std::wstring cinematic_platform, cinematic_played, cinematic_playtime;
    // The TV home without games (empty_library.hpp): why, and the focused / hovered button (-1 none).
    empty_library::Reason empty_reason = empty_library::Reason::empty;
    bool library_filtered = false; // An empty library because of its filters: the button that clears them.
    int empty_focus = 0, empty_hover = -1;
    bool empty_actions = false; // The buttons take input (no menu, bar or drawer over them).
    size_t psfive_visible_tabs = 3; // PSfive: the tabs in the bar before "Więcej..." (more with the icons on).
    float psfive_dim = 0; // PSfive: extra darkening of the background (AppSettings::psfive_dim).
    // XMB home: cards = [xmb_top tiles..., focused column games...].
    bool xmb = false, xmb_posters = false, xmb_landscape = false, xmb_title_glow = false;
    bool xmb_icons_only = false; // Unfocused top-row tiles translucent (PS3).
    bool mist_top = false, title_text = false, hide_meta = false;
    float mist_bottom = 0;
    std::wstring mist_summary; // Short store description shown under the Mist logo/stats.
    bool shelf_posters = false; // Default layout: the shown shelf's cards are 2:3 posters (GameCard::aspect).
    float xmb_scale = 1;
    size_t xmb_top = 0;
    size_t xmb_column = 0;
    int xmb_row = -1;
    float shelf_top = 0;      // The default home: the top of the focused tile at rest; 0 elsewhere.
    bool logo_center = false; // ...and its logo in the middle (AppSettings::shelves_logo_center).
    std::wstring pick_reason; // Zagraj w to: why the focused game is in the row.
    std::wstring xmb_caption, xmb_subcaption;
    // Personalizacja → XMB → Platforma jako logo: the platform as PSfive's white badge instead of its name.
    int xmb_progress = -1;
    std::vector<std::wstring> flix_facts;
    std::wstring flix_summary;
    bool flix_resume = false;
    bool xmb_platform_badge = false;
    bool metro_title_corner = false; // Metro: the focused game's name and platform bottom left, not on its tile.
    std::wstring xmb_subcaption_platform; // The subcaption is this platform's name (the badge's).
    // Flix home: rows of cards (the first is landscape), the focused row.
    struct FlixRow {
        std::wstring title;
        size_t begin = 0, count = 0;
        bool landscape = false;
    };
    bool flix = false;
    std::vector<FlixRow> flix_rows;
    size_t flix_row = 0;
    float flix_scale = 1; // flix_layout::sizeScale of the tile size setting.
    // The unfolded tile (flix_layout::unfold_rest): its card, how far it has opened, its primary
    // action's label and whether it plays, its facts (rating, year, playtime) and genres.
    size_t flix_unfold_index = static_cast<size_t>(-1);
    float flix_unfold = 0;
    std::wstring flix_unfold_action;
    bool flix_unfold_play = true;
    bool flix_unfold_details = false; // Enter/A opens the details: their ring is the filled (primary) one.
    std::wstring flix_unfold_rating;
    std::vector<std::wstring> flix_unfold_facts;
    std::wstring flix_unfold_genres;
    // Metro home: one entry per card (its role and caption), the tab of every page and the eased
    // page position the tab strip follows.
    struct MetroTile {
        metro_layout::Role role = metro_layout::Role::game;
        std::wstring caption, sub;
        size_t page = 0; // Its page: tiles of the other pages are dimmed, the current one stands out.
    };
    bool metro = false;
    std::vector<MetroTile> metro_tiles;
    std::vector<std::wstring> metro_tabs;
    std::vector<wchar_t> metro_tab_glyphs; // Ikony zamiast nazw: a tab's icon (0: its name), as psfive_tab_glyphs.
    float metro_tab = 0;
    size_t metro_page = 0;
    bool metro_tabs_focus = false; // The tab strip has the focus (Up from the top row of tiles).
    // PSfive home (src/ui/psfive_renderer.cpp): one row of tiles over the focused game's
    // background; psfive_action is the focused button under it (-1: the tiles have the focus).
    bool psfive = false;
    bool snitch = false;
    bool glassy = false;
    struct Glassy {
        std::wstring category_title;
        std::wstring category_logo; // Platform / console name when browsing a platform or emulation collection.
        size_t category_count = 0;
        bool has_prev_category = false, has_next_category = false;
        int top_focus = -1, top_hover = -1;
        int action_focus = -1, action_hover = -1;
        int row_hover = -1;
        int chip_hover = -1; // 0 glance, 1 companion
        float scroll = 0, desc_scroll = 0;
        float dim = 0.45f;
        int tint = 0; // AppSettings::GlassyTint
        bool large_tiles = false;
        bool show_title = false;
        bool show_list_meta = false;
        bool visualizer_enabled = true;
        bool video_in_card = true;
        bool clock_shown = true;
        std::wstring clock;
        bool glance_chip = false, companion_chip = false;
        std::wstring companion_name;
        std::wstring title, subtitle;
        std::wstring platform, status;
        std::wstring stat_playtime, stat_last_played, stat_rating, stat_achievements;
        bool progress_shown = false;
        std::wstring progress_left, progress_right;
        float progress_fraction = 0;
        std::wstring description;
        bool description_loading = false;
        std::vector<std::pair<std::wstring, std::wstring>> facts;
        struct RowMeta {
            std::wstring sub;
            bool installed = true, running = false, frozen = false, installing = false;
            float progress = 0;
        };
        std::map<size_t, RowMeta> rows;
        std::optional<float> row_glide;
        std::optional<float> top_glide;
        int tip_item = -1;
        float tip_y = 0, tip_alpha = 0;
        float action_glide_left = 0, action_glide_top = 0, action_glide_right = 0, action_glide_bottom = 0;
        bool action_glide_valid = false;
        std::array<float, 20> spectrum{};
        float visualizer_alpha = 0;
    };
    std::optional<Glassy> glassy_view;
    std::wstring snitch_clock;
    int snitch_battery = -1; // Unknown/no battery: no fabricated percentage.
    bool snitch_charging = false;
    int psfive_action = -1;
    PluginPill psfive_pill; // Beside "…": what a plugin says of the game; width 0: nothing.
    float psfive_scale = 1;      // psfive_layout::sizeScale of the tile size setting.
    int psfive_top = -1;         // The focused top bar icon (psfive_layout::TopItem); -1 none.
    std::vector<std::wstring> psfive_tabs; // Three categories, then optional "Więcej...".
    std::vector<wchar_t> psfive_tab_glyphs; // Ikony zamiast nazw: Platformy PC, Emulacja, Wydawcy, Developerzy, Ulubione (0: the name).
    int psfive_tab = -1;                   // The shown category's tab (overflow uses "Więcej...").
    int psfive_tab_focus = -1;
    float psfive_top_opacity = 0.66f; // Whole navigation row: active 100%, inactive 66%.
    float psfive_hub = 0;    // 0..1: the focus on "Graj" / "…" (psfive_layout::hub_lift): the logo and buttons up, the details peeking.
    float psfive_corner = 0; // 0..1, quicker: the cover and its name at the corner, the row and the top bar away.
    float psfive_raise = 0; // The logo and buttons over their place (hub and details), pixels.
    float psfive_intro = 1; // The start-up intro (psfive_layout::intro): the top bar, logo and buttons fading in.
    std::optional<float> psfive_menu_glide; // Fractional category index; scroll uses category_scroll.
    bool psfive_clock_shown = true;
    bool psfive_summary_shown = false; // Krótki opis: the logo stands higher, the summary under it (empty: not known yet).
    std::wstring psfive_summary;
    std::wstring library_summary; // Scena's Krótki opis (Launcher::gameSummary; empty: off or not read yet).
    // Integracje i AI → Gdzie skończyłeś: mission/location & stats replacing the description when present.
    const save_resume::Entry* save_resume = nullptr;
    bool album_slanted = true;    // Album's seam and poster: slanted or straight.
    bool strips = false, strips_slanted = true; // The Strips home (strips_renderer.cpp), and the focused tile's line of facts.
    std::wstring strips_facts;
    // Gablota (showcase_renderer.cpp): what is behind the box, thin or heavy letters, where the names have glided to, the
    // focused button, its words and the facts under the name.
    bool showcase = false, showcase_thin = true;
    AppSettings::ShowcaseGround showcase_ground = AppSettings::ShowcaseGround::colour;
    AppSettings::ShowcaseColour showcase_colour = AppSettings::ShowcaseColour::museum;
    bool showcase_across = false;                                  // The names along a line at the foot,
    std::vector<std::pair<size_t, std::wstring>> showcase_dates;   // the dates under those near the focus.
    bool showcase_timeline = false;                                // or on a thin line of years beside them;
    std::wstring showcase_origin, showcase_origin_date;            // that line begins with the row's console,
    bool showcase_origin_last = false;                             // or ends with it (the newest first).
    console_model::Exhibit showcase_console;                       // The tile's console in 3D in place of its logo,
    bool showcase_console_due = false;                             // or on its way: neither is drawn.
    float showcase_glide = 0;
    bool showcase_hold = false; // Laid across, with a pad: A held opens the menu, said beside "…".
    int showcase_focus = 0;
    std::wstring showcase_action, showcase_facts;
    const finder::State* finder = nullptr; // Szukaj (finder_renderer.cpp); borrowed for the frame.
    bool details_modal = false;            // Szczegóły w oknie: the card over the home,
    float details_modal_progress = 0;      // 0..1 of the way in.
    // The Blades home (hub_renderer.cpp): the open page, its places' tiles under the row of games, and the other blades.
    bool hub = false;
    hub_layout::Layout hub_page;
    blade_layout::Shape blade_shape = blade_layout::Shape::classic;
    bool hub_tabs = false; // The categories' strip stands in the title's place.
    std::vector<places::Tile> places;
    int place_focus = -1; // -1: the focus is in the row.
    struct Blade { std::wstring title; wchar_t icon = 0; float x = 0; bool left = false; }; // x: its edge's straight part, now.
    std::vector<Blade> blades; // In the order they are drawn: the further from the page, the later.
    std::wstring blade_title;
    bool blade_back = false, blade_next = false; // LB and RB lead somewhere.
    std::wstring home_clock;
    float hints_inset = 0; // Blades: the button hints stand before the blades at the right.
    int stage_dim = 0;            // Scena's Przyciemnij tło (percent, one setting for every Scena).
    std::wstring psfive_clock;   // The time in the top bar (drawer_clock::time).
    std::wstring psfive_caption; // Beside a focused "Wszystkie gry" / "Wszystkie" tile: games (and category).
    // PSfive → Szczegóły pod rzędem (psfive_details_renderer.cpp): the sheet under the row.
    struct PsfiveDetails {
        float progress = 0, scroll = 0; // The sheet's rise and the sections' offset (psfive_details_layout.hpp).
        int section = 0;                // 0 information, 1 screenshots, 2 similar games.
        size_t shot = 0, similar = 0;   // The focused screenshot and similar game.
        size_t shots = 0;               // Screenshots known (their pictures in the renderer's slots).
        bool loading = false, viewer = false; // Still asking; a screenshot shown full screen.
        std::wstring description;
        std::vector<std::pair<std::wstring, std::wstring>> facts; // Label, value.
        uint32_t achievements_unlocked = 0, achievements_total = 0;
        std::vector<std::wstring> similar_names;
        // The focus frame gliding between screenshots and similar games (absolute rectangle).
        bool focus_glide = false;
        float shots_scroll = 0, similar_scroll = 0; // The strips' slide (psfive_details_layout.hpp).
        std::vector<int> cards;        // The activity cards (psfive_details::Card), in order.
        size_t card = 0;               // The focused one.
        std::wstring playtime, last_played; // Czas gry: the hours, "Wczoraj".
        std::optional<plugins::TimeComparison> comparison; // The details plugin's (HowLongToBeat) time against the main story.
        std::optional<uint64_t> played_seconds;            // The time it compares.
        bool text_view = false;        // The whole description over the screen (Opis opened).
        int card_modal = 0;            // 0 none, 1 description, 2 playtime, 3 facts (unified glass modal over PSfive).
        float modal_scroll = 0;        // Vertical scroll inside the open card modal.
        std::wstring platform, status; // Extra context for the Informacje glass modal.
        float similar_up = 0; // 0..1: the similar games moved up into the screenshots' place (none to show).
        float focus_left = 0, focus_top = 0, focus_right = 0, focus_bottom = 0;
        float focus_radius = 20.0f;    // Morphed corner radius as focus glides between cards, shots, and similar covers.
        int hover_section = -1;        // Pointer hover over PSfive details (0 cards, 1 shots, 2 similar; -1 none).
        int hover_index = -1;
    };
    std::optional<PsfiveDetails> psfive_details;
    std::optional<PsfiveDetails> detail_modal; // Szczegóły: unified frosted-glass modal for Opis / Czas gry / Informacje.
    // Szczegóły → Zrzuty ekranu i podobne gry (details_media_renderer.cpp): the strips under the cards
    // (pictures in the renderer's psfive slots); the page's scroll in Tryb TV; a screenshot full screen.
    struct DetailsMedia {
        float scroll = 0, shots_scroll = 0, similar_scroll = 0;
        size_t shots = 0, shot = 0;
        bool loading = false, viewer = false;
        std::vector<std::wstring> similar_names;
    };
    std::optional<DetailsMedia> details_media;
    // Metro's light theme (Opcje układu → Jasny motyw).
    bool metro_light = false;
    bool snitch_colour_icons = false; // Snitch: a few dock discs in colour.
    ImageBytes snitch_avatar;         // Snitch: the Steam account's picture in the profile shortcut (empty: the silhouette).
    float snitch_profile_progress = 0; // 0..1, eased: the shortcut gains the focus (a lift and the dock's travelling ring).
    // The game menu as the large dialog with icons (the setting "Menu gry").
    bool menu_dialog = false;
    bool menu_side = false; // The dialog's rows in a panel from the right.
    const Notification* notification = nullptr; // Borrowed for the duration of paint().
    const VolumeNotice* volume_notice = nullptr;
    float volume_level = -1; // Unknown until the first system audio reading.
    bool volume_muted = false;
    const FriendsResult* friends = nullptr;
    std::vector<std::wstring> friends_tabs; // "Wszyscy" and the networks; empty with Steam alone.
    int friends_tab = 0;
    bool friends_tabs_focus = false;
    float friends_progress = 0;
    // The drawer as the side panel (side_panel.hpp): its rail of sections, the shortcuts over the widgets, and over
    // a game the running games as cards beside it.
    struct SidePanel {
        std::vector<side_panel::Item> items;
        int current = 0;
        bool rail_focus = false, rail_left = false;
        std::optional<side_panel::Rect> glide; // The mark of the open section on its way, from the rail's left edge.
        std::vector<places::Tile> shortcuts;
        int shortcut_focus = -1;
        float section_fade = 1.0f;
    };
    std::optional<SidePanel> side_panel;
    bool panel_away = false;    // The focus is on the rail, a shortcut or a card: nothing in the contents shows it.
    struct RecentApp { std::wstring name, status; ImageBytes frame, cover; bool current = false, frozen = false; std::wstring memory; };
    std::vector<RecentApp> recent_apps;
    float recent_app = 0;       // The chosen card, fractional while it glides.
    float recent_fade = 1.0f;   // Smooth fade in/out when switching between Gra and other sections.
    bool recent_app_focus = false; // On the list, not in the panel.
    float recent_app_hold = 0;     // 0..1 while the press on it is held.
    bool recent_app_asked = false; // Held long enough: the next press closes the game.
#ifdef LAUNCHME_UI_TEST
    ImageBytes scene_for_test; // Stands in for the game under the panel.
#endif
    // The desktop window's Znajomi page: the list and the conversation in the library's place
    // (desktop-viewport units), instead of the drawer.
    bool friends_docked = false;
    bool friends_chat_here = false; // Aurelia: the conversation opens in Launchme (else the Steam client).
    float friends_dock_left = 0, friends_dock_top = 0, friends_dock_right = 0, friends_dock_bottom = 0;
    int friends_scroll = 0;
    size_t friends_cursor = 0;
    bool friends_loading = false;
    friend_chat::State* friend_chat = nullptr; // The drawer's conversation; the renderer measures its log.
    DrawerDashboard dashboard;
    const std::vector<std::wstring>* categories = nullptr;
    bool category_rail = false, category_rail_focus = false;
    size_t active_category = 0;
    float category_menu_progress = 0;
    int category_cursor = 0;
    float category_highlight_y = 0;
    float category_scroll = 0;
    float quick_progress = 0;
    int quick_selected = 0;
    // Focus motion (src/app/focus_motion.cpp). Unset = draw at the target (no tick yet).
    std::optional<float> quick_circle_x; // Quick bar focus circle centre, gliding between icons.
    float quick_ring_time = 0; // Seconds driving the light travelling around the focus ring.
    // Rail pill (a category or Back), row highlight in list pixels and list scroll. rows = false:
    // the category changed since the last tick, the row and scroll are drawn at their targets.
    struct SettingsMotion { float pill_top = 0, pill_bottom = 0, rail_focus = 1, row = 0, scroll = 0; bool rows = true; float height = settings_ui::Layout::row_height, top_scroll = 0; };
    std::optional<SettingsMotion> settings_motion;
    // Settings choice picker: its row (also while it fades out after closing), the source tile, the
    // highlighted choice, how far it is shown (0..1, it rises while fading in) and the highlight's
    // gliding fractional position.
    int settings_picker_row = -1, settings_picker_tile = 0, settings_picker_choice = 0;
    float settings_picker_fade = 1;
    std::optional<float> settings_choice_glide;
    std::optional<float> menu_glide, picker_glide; // Context menu / power menu or exit prompt: fractional row.
    struct GlideBox { float left = 0, top = 0, right = 0, bottom = 0; };
    std::optional<GlideBox> device_glide; // Devices screen focus frame: Back, a row, the slider or mute button.
    std::optional<GlideBox> drawer_glide; // Drawer focus: a tile, a friend or Back; x relative to the drawer.
    std::optional<GlideBox> library_row_glide, library_action_glide;
    std::optional<GlideBox> psfive_action_glide; // PSfive: the focus frame between "Graj" and "…".
    std::optional<GlideBox> details_glide; // Szczegóły: the white pill (a lighter card on the cards) gliding to the focus.
    float details_focus_radius = 20.0f;    // Morphed corner radius for details_glide across buttons, cards, shots and similar covers.
    std::optional<GlideBox> library_bar_glide; // Library top bar: the white pill between Back, the filters and the magnifier.
    std::optional<GlideBox> downloads_glide; // Pobierania: Back or a row.
    std::optional<GlideBox> manager_glide; // Kolekcje / Wersje dialog: the highlight gliding between Back, the field and the rows.
    std::optional<GlideBox> editor_glide;  // Dodaj grę / Opcje uruchamiania (Tryb TV): the focus between the tabs, fields, options and buttons.
    std::optional<GlideBox> meta_glide;    // Edytuj metadane (Tryb TV) and its list: the focus between the fields, rows and buttons.
    std::optional<GlideBox> artwork_cell_glide; // Zmień grafikę (Tryb TV): the focused picture's outline.
    std::optional<GlideBox> band_glide; // Siatka's collection tiles: the focused tile's ring.
    std::optional<GlideBox> aurelia_glide; // Aurelia's pages (Tryb TV): the focus between Back, the rows, the field and the answers.
    std::optional<GlideBox> artwork_glide; // Zmień grafikę: the white pill between the rail's entries and buttons.
    std::optional<float> artwork_scroll_glide; // Zmień grafikę: smooth gallery scroll.
    int artwork_hover_cell = -1; // Zmień grafikę: gallery cell under the pointer (-1 none).
    int crop_hover = -2;         // Kadrowanie: -1 back, 0 auto/center, 1 save (-2 none).
    int downloads_hover = -2;    // Pobierania: -1 back, >=0 row (-2 none).
    std::optional<float> downloads_scroll_glide; // Pobierania: smooth vertical scroll.
    std::optional<custom_game_ui::Item> custom_editor_hover; // Właściwości gry (TV): control under the pointer.
    std::optional<GlideBox> achievements_glide; // Osiągnięcia: Back or the focused achievement row.
    std::optional<float> achievements_scroll_glide; // Osiągnięcia: smooth vertical list scroll.
    std::optional<GlideBox> psfive_tab_glide; // PSfive top bar: gliding glass pill across tabs.
    std::optional<float> psfive_top_glide;    // PSfive top bar: gliding white circle between Search and Settings.
    std::optional<GlideBox> category_rail_glide; // Category rail: gliding white pill between categories.
    std::optional<float> friends_scroll_glide;
    bool friends_back = false;           // Friends list: Back has the keyboard/pad focus.
    // Experimental spring outline (focus_spring): its own rectangle, before the launch zoom, drawn
    // instead of the focused card's edge. glow: inner glow on the side of a hit list edge
    // (glow_direction ±1 left/right, ±2 up/down).
    struct FocusRing { float x = 0, y = 0, width = 0, height = 0, glow = 0; int glow_direction = 0; };
    std::optional<FocusRing> focus_ring;
    bool focus_spring = true; // The setting itself, for the screens that keep a ring of their own (Szukaj).
    // Set while the screensaver runs: it covers everything (src/ui/screensaver_renderer.cpp).
    const screensaver::View* screensaver = nullptr;
    // Startup video / emulation console intro: 1 while playing, fading to 0 at its end (or 0 -> 1 during 3 s lead-in).
    float boot_video_alpha = 0;
    bool boot_video_fill = false;
    std::array<float, 3> boot_video_color{0.0f, 0.0f, 0.0f};
    size_t artwork_motion_index = SIZE_MAX;
    uint32_t artwork_preview_id = 0; // Active video preview asset in the artwork / boot video picker.
    bool trailer_fullscreen = false;
    bool trailer_fullscreen_loading = false;
    std::wstring trailer_fullscreen_title;
};
