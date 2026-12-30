#pragma once
#include "settings_view.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

// Add/edit panel of a user-added game (Settings → Library). One focus moves through
// the text fields, their "Wybierz…" buttons and the bottom buttons; geometry is shared
// by the renderer, pointer hit testing and the tests.
// A user-added game's panel shows its poster beside the fields (matched by the typed name) with
// "Zidentyfikuj grę" under it.
// The same panel edits how another game starts ("Opcje uruchamiania…" in the game's menu): a
// DRM-free game's file, options and working directory, a Steam game's launch options only.
// Linux, a Windows game (State::compat): also its WINEDLLOVERRIDES and its Wine/Proton launch options
// as Steam writes them (VAR=value wrapper %command% arguments), with "Proton / Wine…" to its page.
// Under the fields of "Uruchamianie" (State::options): the game's emulator and its Steam account (choices,
// ‹ ›), Aurelia instead of the Steam client, the logs and HDR (switches); under the title what starts the
// game (State::managed): Steam, Aurelia, an emulator, the game's own file or another store's client.
// Every user-added game (a new one too: its scripts are saved with it) and every game's launch options
// (State::tabs()) have two tabs: "Uruchamianie" (the above) and "Skrypty", its
// commands before the launch, after the start and after the exit, each with "Testuj"
// (src/platform/launch_scripts.hpp).
// Windows, a game with a folder (or an emulated game, its emulator's): a third tab, "Mody" (Launcher's
// game_mods*.cpp): its folder with "Zmień…", then one row per mod (ReShade, RenoDX, OptiScaler, DLSS,
// DLSS 5, ANR FG; an emulator ReShade alone): its state, the method (‹ › / Left-Right), install or update,
// and remove. They act at once; Zapisz / Anuluj keep their meaning for the other tabs.
// "Proton i zmienne" (macOS: "Wine i zmienne"; Launcher's game_variables.cpp), a page behind Uruchamianie: the
// Proton version, the launch options as text and a switch or a list per variable, all writing that text.
// Its rows and the mods are one scrolling column (State::flow): headings and rows of one height.
// "Co ta gra ma inaczej" (Launcher's game_changes.cpp), another page behind Uruchamianie: a row per thing set for this
// game alone, each with "Cofnij" back to the general settings; the whole set copied onto another game.
namespace custom_game_ui {
// pick_file / pick_folder: a new game's two pills above the fields ("Wskaż plik", "Wskaż folder"); they
// take the file row's "Wybierz…" place.
// option: one of the options under the fields (State::options, the focused one State::option); option_more:
// its "…" (the Aurelia row's: Zarządzaj · Aurelia).
// tab_launch, tab_scripts: the tabs above the fields; before…exited: the scripts' fields, test_*: their "Testuj".
enum class Item { name, file, file_browse, arguments, directory, directory_browse, dll, wine, wine_page, platform, identify, remove, cancel, save,
                  pick_file, pick_folder, pick_installer, option, option_more, option_reset, limit_ring,
                  tab_general, tab_artwork, tab_launch, tab_scripts, tab_mods, tab_extras,
                  before, test_before, started, test_started, exited, test_exited,
                  mods_folder, mod_method, mod_action, mod_remove,
                  nfc_bind, nfc_unbind, nfc_suspend,
                  meta_title, meta_desc, meta_dev, meta_pub, meta_release, meta_genres, meta_playtime, meta_identify, meta_restore,
                  art_cover, art_poster, art_landscape, art_hero, art_logo, art_disc, art_scan, art_crop_cover, art_crop_hero, art_retry,
                  extra_row,
                  tab_music, music_current, music_forget, music_query, music_search, music_row, music_use,
                  chip, page_link, page_back,
                  tab_variables, var_tool, var_card, mods_open,
                  tab_changes, change_undo, changes_copy, changes_paste,
                  suggestion };
// limit_ring: a circle of the frame limit's row, for the window's clicks (the focus stays on its option, State::ring).
// chip (State::chip): a common launch option switched on or off in the options' text. page_link (State::link): a page of its own
// behind the tab's (Link); page_back: from there back to the tab.
// The Muzyka tab: music_current, the track the game has (listen to it), music_forget its "Usuń"; music_query, YouTube's search or a pasted
// link, music_search its "Szukaj"; music_row, a result (State::music_row: listen to it), music_use its "Użyj".
inline bool musicItem(Item item) {
    return item == Item::music_current || item == Item::music_forget || item == Item::music_query || item == Item::music_search || item == Item::music_row || item == Item::music_use;
}
// var_tool: the Proton version's list; var_card: a variable (State::var_row). mods_open: the mods' folder in the system's file window.
// mod_method, mod_action, mod_remove: the focused mod row's (State::mod_row) method, its install/update button and "Usuń".
inline bool modItem(Item item) { return item == Item::mod_method || item == Item::mod_action || item == Item::mod_remove; }
inline bool nfcItem(Item item) { return item == Item::nfc_bind || item == Item::nfc_unbind || item == Item::nfc_suspend; }
inline bool artSlotItem(Item item) {
    return item == Item::art_cover || item == Item::art_poster || item == Item::art_landscape ||
           item == Item::art_hero || item == Item::art_logo || item == Item::art_disc || item == Item::art_scan;
}
inline bool artActionItem(Item item) { return item == Item::art_crop_cover || item == Item::art_crop_hero || item == Item::art_retry; }
inline bool artItem(Item item) { return artSlotItem(item) || artActionItem(item); }
inline bool tabItem(Item item) {
    return item == Item::tab_general || item == Item::tab_artwork || item == Item::tab_launch ||
           item == Item::tab_scripts || item == Item::tab_mods || item == Item::tab_extras || item == Item::tab_music || item == Item::tab_variables ||
           item == Item::tab_changes;
}
// platform_field: an emulated game's console (Left/Right or Enter pick another; never typed). With it the
// file is the ROM, the options an emulator command of its own and the working directory has no use.
// before_field…exited_field: the "Skrypty" tab's (launch_scripts::Phase order).
// meta_*_field: the "Ogólne" tab's metadata fields (same persistence as Edytuj metadane).
// music_query_field: the Muzyka tab's search (or a pasted YouTube link); never saved.
enum Field { name_field, file_field, arguments_field, directory_field, dll_field, wine_field, platform_field,
             before_field, started_field, exited_field,
             meta_title_field, meta_desc_field, meta_dev_field, meta_pub_field, meta_release_field, meta_genres_field, meta_playtime_field,
             music_query_field,
             field_count };
inline bool scriptField(int index) { return index >= before_field && index <= exited_field; }
inline bool metaField(int index) { return index >= meta_title_field && index <= meta_playtime_field; }
enum class Tab { general, artwork, launch, scripts, mods, extras, music, variables, changes };
inline constexpr int max_tabs = 9;
// Gra, Media, Uruchamianie, Mody (where there are any for the game), Pliki i dodatki. Each shows its first page; its others
// open from a row there (Link): Muzyka from Media; "Proton i zmienne", "Dla zaawansowanych" (Tab::scripts) and "Co ta gra ma inaczej" from Uruchamianie.
enum class Group { game, media, launch, mods, files };
inline Group groupOf(Tab tab) {
    return tab == Tab::general ? Group::game : tab == Tab::artwork || tab == Tab::music ? Group::media :
           tab == Tab::launch || tab == Tab::scripts || tab == Tab::variables || tab == Tab::changes ? Group::launch : tab == Tab::mods ? Group::mods : Group::files;
}
enum class Link { collections, music, screenshots, versions, variables, advanced, changes };
// Launch options many games know; switched in the options' text. The same `one_of` (not 0): one takes the other's place.
struct Chip { const wchar_t* label; const wchar_t* option; int one_of; };
inline constexpr std::array<Chip, 6> chips{{{trKey(L"Bez intra"), L"-skipintro", 0}, {trKey(L"W oknie"), L"-windowed", 1}, {trKey(L"Bez ramki"), L"-borderless", 1},
                                           {L"DirectX 11", L"-dx11", 2}, {L"DirectX 12", L"-dx12", 2}, {L"Vulkan", L"-vulkan", 2}}};
// Where `option` stands in the text as a word of its own; npos: not there.
inline size_t findOption(const std::wstring& text, std::wstring_view option) {
    for (size_t at = text.find(option); at != std::wstring::npos; at = text.find(option, at + 1)) {
        const auto end = at + option.size();
        if ((!at || text[at - 1] == L' ') && (end == text.size() || text[end] == L' ')) return at;
    }
    return std::wstring::npos;
}
inline std::wstring withoutOption(std::wstring text, std::wstring_view option) {
    if (const auto at = findOption(text, option); at != std::wstring::npos) {
        text.erase(at, option.size());
        if (at < text.size() && text[at] == L' ') text.erase(at, 1);
        else if (at && text[at - 1] == L' ') text.erase(at - 1, 1);
    }
    return text;
}
inline std::wstring switchChip(std::wstring text, size_t which) {
    const auto& chip = chips[which];
    if (findOption(text, chip.option) != std::wstring::npos) return withoutOption(std::move(text), chip.option);
    if (chip.one_of) for (const auto& other : chips) if (other.one_of == chip.one_of) text = withoutOption(std::move(text), other.option);
    while (!text.empty() && text.back() == L' ') text.pop_back();
    return text + (text.empty() ? L"" : L" ") + chip.option;
}
// One of YouTube's results on the Muzyka tab.
struct MusicRow {
    std::string id;
    std::wstring title, detail; // detail: its channel and length.
};
inline constexpr int music_results = 6; // Rows the tab keeps for results (the panel's size stays).
// One row on the "Zapisy i skróty" tab: Ludusavi backup/restore, Aurelia Cloud, or a system/Steam shortcut toggle.
struct ExtraRow {
    enum class Kind { save_backup, save_restore, save_ludusavi, save_center, aurelia_cloud, shortcut_desktop, shortcut_menu, shortcut_steam, shortcut_sunshine } kind = Kind::save_backup;
    std::wstring label;
    std::wstring status;
    std::wstring action; // Button caption for action rows; empty for toggle rows.
    bool toggle = false;
    bool on = false;
    bool enabled = true;
};
// What the saves' rows do, as buttons of one card (State::saves_title, saves_status).
inline bool savesRow(ExtraRow::Kind kind) { return kind <= ExtraRow::Kind::aurelia_cloud; }
// A section's heading, in rows; the empty band over it sets the group apart (the first one on a page has none).
inline constexpr float heading_high = 0.55f, group_gap = 0.45f;
// Pliki i dodatki: a card per row under headings. A card's place counts through all sections; the saves' rows are one card.
struct Section { const wchar_t* title; int count; };
// The top of card `index`, in rows; `headed`: the first of its section, right under the heading.
struct Place { float top = 0; bool headed = false; };
inline Place placeOf(const std::vector<Section>& sections, int index) {
    float top = 0;
    for (size_t i = 0; i < sections.size(); ++i) {
        top += heading_high + (i ? group_gap : 0.0f);
        if (index < sections[i].count) return {top + static_cast<float>(index), index == 0};
        index -= sections[i].count;
        top += static_cast<float>(sections[i].count);
    }
    return {top, false};
}
// One mod's row on the Mody tab, as the launcher describes it.
enum class ModGroup { none, recommended, graphics, scaling, emulator };
struct ModRow {
    std::string id;                    // Which one it is, wherever its row stands ("mod:reshade", "group:2").
    ModGroup group = ModGroup::none;   // A group's header: opens and closes it.
    ModGroup section = ModGroup::none; // A mod's group, also while it stands under "Aktywne".
    int install_index = -1;
    bool recommended = false;
    bool fetch_patches = false; // The emulator's list of patches, not on this computer yet.
    int profile_index = -1;
    std::wstring url;
    std::wstring name;    // "ReShade"
    std::wstring status;  // "Zainstalowany przez Launchme · 6.8.0 · dxgi.dll", "Nie zainstalowano"…
    std::wstring method;  // The chosen method's label.
    std::wstring action;  // "Zainstaluj", "Aktualizuj", "Zastąp", "Zainstaluj mimo to"
    bool methods = false;   // More than one method to pick from.
    bool removable = false; // Launchme's own install: "Usuń".
    bool available = true;  // Greyed when it cannot go into this game (no DLSS, 32-bit…).
    bool installed = false;
    bool confirm_remove = false; // "Usuń" pressed once.
    // A game's own mods (not an emulator's): the heading over the row, its icon, what it does and, short, where it stands.
    wchar_t icon = 0;
    std::wstring heading, detail, state;
    bool current = false; // The newest version by the method chosen: nothing to install.
};
// "Proton i zmienne": one variable (launch_variables::Card) as it stands in the launch options.
struct VarRow {
    std::wstring heading;  // Over the row; empty: the section goes on.
    std::wstring title, detail;
    std::wstring variable; // "PROTON_ENABLE_WAYLAND"
    std::wstring value;    // A list's value, or a value of the user's own beside the switch.
    wchar_t icon = 0;
    bool on = false;
    bool list = false;     // A opens its values; else a switch.
    bool known = true;     // The chosen Proton knows it (else greyed; still can be switched off).
};
// "Co ta gra ma inaczej": one thing set for this game alone, or just put back (`undone`: its button returns it).
struct ChangeRow {
    std::wstring heading; // Over the row; empty: the section goes on.
    std::wstring title, value, general; // What it is, what this game has, what the others have.
    wchar_t icon = 0;
    bool undone = false;
};
// The scrolling column's lines: headings and rows, by where each stands. Both windows, each with its own heights.
struct FlowLine { bool heading = false; int row = 0; float top = 0, bottom = 0; };
struct FlowSizes { float row, gap, heading, group; }; // group: the empty band over a heading that is not the first.
inline constexpr FlowSizes tv_flow{58, 8, 36, 26}, desktop_flow{50, 6, 32, 20};
inline constexpr float desktop_page = 486; // The desktop window's pages with a column: their height, and of it the column's own part.
// An option under the launch tab's fields, a row each: a choice opens a list of its values (Left/Right step
// it), a switch flips. emulator: an emulated game's own emulator (Launcher's game_emulator.cpp);
// steam_account: the remembered account it starts from; fps_limit: per-game frame rate cap;
// aurelia: managed by Aurelia instead of the Steam client, with "…" (Zarządzaj · Aurelia);
// log, hdr, aurelia_log (Aurelia's own log), lossless (Lossless Scaling started with it): its switches;
// lossless_get: that it is not installed, and its page in the store;
// lossless_frames, lossless_scaling, lossless_auto: what that program does with the game (its own settings).
struct Option {
    enum class Kind { display_platform, emulator, steam_account, epic_account, fps_limit, gpu_profile, gpu_profile_after, aurelia, launch, plugin_companion, log, hdr, lossless, lossless_get, lossless_frames, lossless_scaling, lossless_auto, aurelia_log, dualsense, folder, game_file, rom_file, detected_file } kind = Kind::log;
    std::wstring label;
    std::wstring value; // A choice's current value or a read-only absolute path.
    bool on = false;    // A switch's state.
    bool more = false;  // "…" at the row's end.
    std::wstring blocked;    // fps_limit: why it cannot work for this game here (greyed); empty: it can.
    int limit = -1, own = 0; // fps_limit: the cap (-1 like the global one, 0 none), the own value its last circle keeps (0: none yet).
    std::string plugin_id;   // plugin_companion: owning plugin ID (SDK 6).
    bool editable = false;   // game_file: user can pick a different executable for this store game.
    bool overridden = false; // game_file: custom executable override is active (option_more resets to default).
    bool location() const { return kind == Kind::folder || kind == Kind::game_file || kind == Kind::rom_file || kind == Kind::detected_file; }
    bool choice() const { return kind == Kind::display_platform || kind == Kind::emulator || kind == Kind::steam_account || kind == Kind::epic_account || kind == Kind::gpu_profile ||
                                 kind == Kind::gpu_profile_after || kind == Kind::lossless_frames || kind == Kind::lossless_scaling; }
};
// The frame limit's row: "Jak globalny", then circles: none (∞), the usual ones and one's own value.
inline constexpr std::array<int, 4> limit_presets{0, 30, 40, 60};
inline constexpr int limit_rings = 2 + static_cast<int>(limit_presets.size()), own_ring = limit_rings - 1, min_limit = 10, max_limit = 1000;
inline int ringOf(int limit) {
    if (limit < 0) return 0;
    const auto at = std::find(limit_presets.begin(), limit_presets.end(), limit);
    return at == limit_presets.end() ? own_ring : 1 + static_cast<int>(at - limit_presets.begin());
}
// Circle `which` of a row ending at `right`, its middle at `y`: circles `size` across, the pill before them `pill` wide,
// the last one `own` wide while a value is typed into it (as a circle: `size`).
inline settings_ui::Rect limitRing(int which, float right, float y, float size, float gap, float pill, float own) {
    if (which == own_ring) return {right - own, y - size * 0.5f, right, y + size * 0.5f};
    const float end = right - own - gap - static_cast<float>(own_ring - 1 - which) * (size + gap);
    if (which) return {end - size, y - size * 0.5f, end, y + size * 0.5f};
    return {end - gap - pill, y - size * 0.4f, end - gap, y + size * 0.4f};
}
// An option's picture.
inline wchar_t optionIcon(Option::Kind kind) {
    switch (kind) {
    case Option::Kind::emulator: return 0xE7F4;
    case Option::Kind::epic_account:
    case Option::Kind::steam_account: return 0xE77B;
    case Option::Kind::fps_limit: return 0xEC4A;
    case Option::Kind::gpu_profile: case Option::Kind::gpu_profile_after: return 0xE950;
    case Option::Kind::aurelia: return 0xE753;
    case Option::Kind::launch: case Option::Kind::plugin_companion: return 0xEA86;
    case Option::Kind::folder: return 0xE838;
    case Option::Kind::game_file: case Option::Kind::rom_file: case Option::Kind::detected_file: return 0xE8B7;
    case Option::Kind::hdr: return 0xE706;
    case Option::Kind::lossless: case Option::Kind::lossless_get: case Option::Kind::lossless_scaling: return 0xE740;
    case Option::Kind::lossless_frames: return 0xE8B1;
    case Option::Kind::lossless_auto: return 0xE768;
    case Option::Kind::dualsense: return 0xE7FC;
    default: return 0xE8FD; // The logs.
    }
}
inline wchar_t fieldIcon(int index) {
    switch (index) {
    case file_field: return 0xE8B7;
    case arguments_field: return 0xE756;
    case directory_field: return 0xE838;
    case dll_field: return 0xEA86;
    case wine_field: return 0xE90F;
    case platform_field: return 0xE7F4;
    case before_field: return 0xE823;
    case started_field: return 0xE768;
    default: return 0xE71A; // After the game.
    }
}
// Uruchamianie and "Dla zaawansowanych" of a game that is there already: their things from the top, in rows of one height (1).
// The launch options stand in one card with the ready ones, the frame limit wants a higher row, the rest is a row each.
// Both windows draw this list, each in its own units.
struct PageLine {
    enum class Kind { field, heading, option, link } kind = Kind::field;
    int index = 0;             // The field, the option (State::options), the link; a heading: 0 the picture's, 1 the links'.
    float top = 0, high = 1;   // A heading: with the band over it, its text at the bottom.
};
inline constexpr float chips_high = 1.85f, limit_high = 1.5f;

// The page an option stands on (every kind has one: tests/custom_games_ui_cases.hpp goes through them).
inline Tab pageOf(Option::Kind kind) {
    switch (kind) {
    case Option::Kind::display_platform: return Tab::general;
    case Option::Kind::plugin_companion: return Tab::extras;
    case Option::Kind::log: case Option::Kind::aurelia_log: return Tab::scripts;
    default: return Tab::launch;
    }
}
// A list opened from a choice (Item::option, its index) or a mod's method (Item::mod_method, its row):
// its values, the chosen one ticked, the focused one lit. Non-zero entries in `dividers` draw a spacer.
struct Dropdown {
    bool open = false;
    Item owner = Item::option;
    int index = 0;
    std::vector<std::wstring> items;
    std::vector<uint8_t> dividers;
    int chosen = 0, focus = 0, scroll = 0;
    bool isDivider(int i) const { return i >= 0 && static_cast<size_t>(i) < dividers.size() && dividers[static_cast<size_t>(i)] != 0; }
};
// other: a game of another store or a ROM folder's, whose client or emulator takes no options here.
enum class Target { custom, drm_free, steam, other };
// The poster beside the fields: nothing to look for (no name), being looked for, shown, none found.
enum class Poster { none, loading, shown, missing };

inline int field(Item item);

struct State {
    bool open = false;
    std::string id; // Empty while adding a game.
    Target target = Target::custom;
    std::string key;    // drm_free: its catalog entry ID; steam: the game's gameKey.
    std::wstring title; // The edited game's name (launch options).
    std::array<std::wstring, field_count> fields;
    Item focus = Item::name;
    size_t caret = 0;            // In the focused text field.
    bool selected = false;       // Ctrl+A: the next edit replaces the whole field.
    bool field_editing = false;  // TV mode: Enter enters edit mode (solid thick border, caret, typing); arrows navigate otherwise.
    bool fieldEditable() const { const int index = custom_game_ui::field(focus); return index >= 0 && index != platform_field; }
    std::wstring twice; // Adding: a file the library has already, said once; the next save adds it all the same.
    bool confirm_remove = false; // "Usuń z biblioteki" pressed once; the second press removes.
    std::wstring error;
    // A user-added game: the ID a new game is saved under (so Zidentyfikuj grę can key it before
    // it is saved), the name the game's stored artwork belongs to (matched for or identified as),
    // whether a new game was identified (Anuluj drops what that stored), and its poster's state.
    std::string pending_id;
    std::wstring art_name;
    bool identified_new = false;
    Poster poster = Poster::none;
    Item identify_from = Item::name; // Left from "Zidentyfikuj grę" goes back where Right came from.
    // Linux, a Windows game: its Wine/Proton fields (dll_field, wine_field), its key and what they held
    // when the panel opened (saved only when changed).
    bool compat = false;
    std::string game_key;
    std::wstring dll_opened, wine_opened;
    // Opcje uruchamiania's options of the game (its switches in LibraryState::launch_flags by flags_key):
    // not for a new game, which has no key yet. managed: what starts it, under the title.
    bool flags = false;
    std::string flags_key;
    std::vector<Option> options; // Of every page (pageOf); `option` counts them all.
    int option = 0;
    int ring = 0;            // The frame limit's circle in focus (limitRing).
    bool limit_open = false; // One's own value being set: a panel under the row in Tryb TV, a field in the circle in the window.
    int limit_value = 0, limit_hz = 0;
    bool limit_typing = false; // Digits typed so far: the next one goes after them.
    int chip = 0, link = 0;
    std::wstring collections; // The game's collections, for their row.
    std::wstring managed;
    bool switchOn(Option::Kind kind) const {
        for (const auto& item : options) if (item.kind == kind) return item.on;
        return false;
    }
    // The tabs: a game with a key (an edited one or another's launch options), and a new user-added game
    // (its scripts saved under the key it gets).
    Tab tab = Tab::launch;
    std::wstring note; // A script test's outcome under the fields (ui.error wins).
    bool note_failed = false;
    bool testing = false; // A test runs: "Testuj" waits for it.
    // The Mody tab: offered (a Windows game with a folder), its rows, the focused one, where they go.
    bool mods_offered = false;
    std::vector<ModRow> mod_rows;
    unsigned mod_open = 0; // The groups opened, a bit for each.
    bool modOpen(ModGroup group) const { return (mod_open >> static_cast<unsigned>(group)) & 1u; }
    void openMods(ModGroup group, bool open) { const auto bit = 1u << static_cast<unsigned>(group); mod_open = open ? mod_open | bit : mod_open & ~bit; }
    int mod_row = 0;
    std::wstring mod_folder;  // The program's folder ("" while unknown).
    std::wstring mod_target;  // "Emulator: PCSX2" for an emulated game; empty for a game.
    bool mod_busy = false;    // An install or removal runs (the note says what).
    std::wstring mod_warning; // The game's anti-cheat, over the list.
    // "Proton i zmienne": offered (a Windows game where Wine or Proton runs it), its words for this system, the version
    // chosen, what is wrong or awaited, the rows and the one focused.
    bool vars_offered = false;
    bool vars_steam = false; // Steam keeps this game's options: saved there once, when the panel closes.
    bool vars_ready = false; // They are here (Steam's are read by a worker).
    std::wstring vars_title, vars_about, vars_label, vars_hint, vars_tool, vars_tool_title, vars_tool_note;
    std::vector<VarRow> var_rows;
    int var_row = 0;
    std::vector<std::string> detected_dlls; // Lowercase DLL base names found in the game's folder.
    // Context-aware autocomplete for wine_field and dll_field (physical keyboard popup + OSK strip).
    struct Suggestion {
        std::wstring insert, label, detail, tag;
        bool is_variable = false;
        bool add_space = true;
        int caret_back = 0;
    };
    std::vector<Suggestion> suggestions;
    int suggestion = 0;
    int suggestion_field = -1;
    bool suggestion_picked = false;
    bool suggestions_dismissed = false;
    float flow_scroll = 0; // The column's, in its window's own units.
    // "Co ta gra ma inaczej": its rows, how many still differ, the game whose settings were copied ("" none).
    bool changes_offered = false;
    bool saved = false; // Closing with what changed saved: its button says so.
    bool sets_offered = false; // Wersje (launch_sets.hpp).
    std::wstring sets_text;
    std::vector<ChangeRow> change_rows;
    int change_row = 0, changes_count = 0;
    std::wstring changes_from;
    // The NFC / Zapisy i skróty tab: saves (Ludusavi, Aurelia Cloud), system/Steam shortcuts, and NFC tags.
    bool nfc_offered = false;
    std::wstring nfc_reader;   // Connected PC/SC reader name; empty when none.
    std::wstring nfc_uid;      // Bound tag UID ("04:A2:..."); empty when unbound.
    bool nfc_pairing = false;  // Waiting for a card tap to bind to this game.
    bool nfc_suspend = false;  // Suspend running game when its tag is removed (requires Quick Resume).
    bool nfc_quick_resume = false;
    // Unified Game Properties: Ogólne (metadata), Grafika (4-slot artwork hub), Zapisy i skróty (extra_rows).
    bool general_offered = false;
    std::array<std::wstring, 7> meta_shown; // Original metadata values when opened (to save only modified fields).
    std::wstring meta_identity;
    std::wstring meta_playtime_note;
    bool meta_identify_offered = false;
    bool meta_identified = false;
    bool meta_overridden = false;
    bool meta_confirm_restore = false;
    bool artwork_offered = false;
    std::vector<ExtraRow> extra_rows;
    int extra_row = 0;
    std::wstring saves_title, saves_status; // The saves' card: whose copies, when the last one was made.
    // Muzyka (game_music_tab.cpp): the game's track (its title, where it is from), YouTube's results, the one
    // focused, the one playing ("@current": the game's own) or being fetched, the search running.
    bool music_offered = false;
    std::wstring music_title, music_origin;
    bool music_has = false;           // The game has a track (Odsłuchaj, Bez muzyki).
    bool music_silenced = false;      // "Bez muzyki" was chosen for it ("Automatycznie" undoes it).
    std::vector<MusicRow> music_rows;
    int music_row = 0;
    std::string music_playing, music_loading, music_picked;
    bool music_searching = false;
    bool music_confirm_forget = false;
    bool dirty = false;           // Text fields edited since open/save.
    bool confirm_discard = false; // Esc / Cancel pressed once while dirty.
    bool tabs() const { return flags || (target == Target::custom && !editing()); }
    // Size all tabs against the same state, without copying the game and its lists.
    bool general() const { return general(tab); }
    bool general(Tab page) const { return tabs() && general_offered && page == Tab::general; }
    bool artwork() const { return artwork(tab); }
    bool artwork(Tab page) const { return tabs() && artwork_offered && page == Tab::artwork; }
    bool scripts() const { return scripts(tab); }
    bool scripts(Tab page) const { return tabs() && page == Tab::scripts; }
    bool mods() const { return mods(tab); }
    bool mods(Tab page) const { return tabs() && mods_offered && page == Tab::mods; }
    bool variables() const { return variables(tab); }
    bool variables(Tab page) const { return tabs() && vars_offered && page == Tab::variables; }
    bool changes() const { return changes(tab); }
    bool changes(Tab page) const { return tabs() && changes_offered && page == Tab::changes; }
    // The page's scrolling column, not scrolled; empty on the other pages.
    std::vector<FlowLine> flow(const FlowSizes& sizes) const {
        std::vector<FlowLine> lines;
        float top = 0;
        const auto add = [&](const std::wstring& heading, int row) {
            if (!heading.empty()) { if (!lines.empty()) top += sizes.group; lines.push_back({true, row, top, top + sizes.heading}); top += sizes.heading; }
            lines.push_back({false, row, top, top + sizes.row});
            top += sizes.row + sizes.gap;
        };
        if (variables()) for (int row = 0; row < static_cast<int>(var_rows.size()); ++row) add(var_rows[static_cast<size_t>(row)].heading, row);
        if (mods()) for (int row = 0; row < modCount(); ++row) add(mod_rows[static_cast<size_t>(row)].heading, row);
        if (changes()) for (int row = 0; row < static_cast<int>(change_rows.size()); ++row) add(change_rows[static_cast<size_t>(row)].heading, row);
        return lines;
    }
    const std::wstring& flowHeading(int row) const {
        const auto at = static_cast<size_t>(row);
        return variables() ? var_rows[at].heading : changes() ? change_rows[at].heading : mod_rows[at].heading;
    }
    int flowRow() const { return variables() ? var_row : changes() ? change_row : mod_row; }
    // Where the column scrolls to for the focused row (its heading too) to be seen whole in `view`.
    float flowShowing(const FlowSizes& sizes, float view, bool focused) const {
        return flowShowing(flow(sizes), sizes, view, focused);
    }
    float flowShowing(const std::vector<FlowLine>& lines, const FlowSizes& sizes, float view, bool focused) const {
        if (lines.empty()) return 0;
        const float end = std::max(0.0f, lines.back().bottom - view);
        float scroll = std::clamp(flow_scroll, 0.0f, end);
        if (!focused) return scroll;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].heading || lines[i].row != flowRow()) continue;
            const float top = i && lines[i - 1].heading ? lines[i - 1].top : lines[i].top;
            scroll = std::clamp(scroll, std::min(std::max(0.0f, lines[i].bottom + sizes.gap - view), top), top);
        }
        return std::min(scroll, end);
    }
    bool onFlow() const { return focus == Item::var_card || focus == Item::change_undo || modItem(focus); }
    float desktopFlowView() const { return desktop_page - 8 - (variables() ? 126.0f : mods() && !mod_warning.empty() ? 100.0f : 66.0f); }
    bool extras() const { return extras(tab); }
    bool extras(Tab page) const { return tabs() && (nfc_offered || !extra_rows.empty() || optionCount(Tab::extras) > 0) && page == Tab::extras; }
    bool music() const { return music(tab); }
    bool music(Tab page) const { return tabs() && music_offered && page == Tab::music; }
    int musicCount() const { return music() ? std::min(static_cast<int>(music_rows.size()), music_results) : 0; }
    // The card games start with: only with a reader connected, or a card already bound to the game.
    bool nfc() const { return nfc(tab); }
    bool nfc(Tab page) const { return extras(page) && nfc_offered && (!nfc_reader.empty() || !nfc_uid.empty()); }
    int nfcCount() const { return nfcCount(tab); }
    int nfcCount(Tab page) const { return !nfc(page) ? 0 : nfc_uid.empty() ? 1 : 2; } // What lifting the card does: once there is one.
    // Nothing to give up: a game's properties without a field changed (the rest is saved at once).
    bool instantTab() const { return flags && !dirty; }
    bool offered(Tab which) const {
        switch (which) {
        case Tab::general: return general_offered;
        case Tab::artwork: return artwork_offered;
        case Tab::mods: return mods_offered;
        case Tab::extras: return nfc_offered || !extra_rows.empty() || optionCount(Tab::extras) > 0;
        case Tab::music: return music_offered;
        case Tab::variables: return vars_offered;
        case Tab::changes: return changes_offered;
        default: return true;
        }
    }
    int pages(std::array<Tab, max_tabs>& out) const { // Every page there is.
        if (!tabs()) return 0;
        int n = 0;
        for (const auto page : {Tab::general, Tab::artwork, Tab::music, Tab::launch, Tab::variables, Tab::scripts, Tab::changes, Tab::mods, Tab::extras})
            if (offered(page)) out[static_cast<size_t>(n++)] = page;
        return n;
    }
    // A tab's first page. A new game has two pages and both are tabs.
    Tab mainOf(Tab which) const {
        if (!flags) return which;
        switch (groupOf(which)) {
        case Group::game: return Tab::general;
        case Group::media: return artwork_offered ? Tab::artwork : Tab::music;
        case Group::launch: return Tab::launch;
        default: return which; // Mody, Pliki i dodatki.
        }
    }
    bool subpage() const { return tabs() && tab != mainOf(tab); }
    // The tabs, each as the page it shows: the open tab's current one, the others' first.
    int tabOrder(std::array<Tab, max_tabs>& out) const {
        std::array<Tab, max_tabs> all{};
        const int count = pages(all);
        int n = 0;
        for (int i = 0; i < count; ++i) {
            const auto page = all[static_cast<size_t>(i)];
            if (mainOf(page) == page) out[static_cast<size_t>(n++)] = flags && groupOf(page) == groupOf(tab) ? tab : page;
        }
        return n;
    }
    int tabCount() const { std::array<Tab, max_tabs> order{}; return tabOrder(order); }
    std::vector<Link> links() const { return links(tab); }
    std::vector<Link> links(Tab page) const {
        if (!flags || !tabs()) return {};
        std::vector<Link> result;
        if (general(page)) result.push_back(Link::collections);
        if (artwork(page)) { if (music_offered) result.push_back(Link::music); result.push_back(Link::screenshots); }
        if (page == Tab::launch) { if (sets_offered) result.push_back(Link::versions); if (vars_offered) result.push_back(Link::variables); result.push_back(Link::advanced); if (changes_offered) result.push_back(Link::changes); }
        return result;
    }
    std::vector<Section> sections() const { return sections(tab); }
    std::vector<Section> sections(Tab page) const {
        std::vector<Section> result;
        if (!extras(page)) return result;
        const auto add = [&](const wchar_t* title, int count) { if (count) result.push_back({title, count}); };
        const int saves = savesCount();
        add(tr(L"Zapisy"), saves ? 1 : 0); // One card, its rows are the buttons there.
        add(tr(L"Skróty"), extraCount(page) - saves);
        add(tr(L"Karta NFC"), nfcCount(page));
        add(tr(L"Dodatki"), optionCount(page));
        return result;
    }
    int savesCount() const { // They come first.
        int saves = 0;
        for (const auto& row : extra_rows) saves += savesRow(row.kind);
        return saves;
    }
    // Its cards and headings, in rows.
    float sectionLines(Tab page) const {
        const auto list = sections(page);
        int cards = 0;
        for (const auto& section : list) cards += section.count;
        return placeOf(list, cards).top;
    }
    // The page's own column (Uruchamianie, Dla zaawansowanych, Pliki i dodatki), in rows; 0 on the others.
    float pageUnits() const { return pageUnits(tab); }
    float pageUnits(Tab page) const { return lined(page) ? lineUnits(pageLines(page)) : extras(page) ? sectionLines(page) : 0.0f; }
    // Where the focus stands in it, in rows, with the heading right over it; nothing of it: bottom 0.
    struct Span { float top = 0, bottom = 0; };
    Span focusSpan() const;
    // The desktop window's: its rows are `desktop_line` high, and what does not fit its page scrolls.
    static constexpr float desktop_line = 58;
    float desktopPageOver() const { return std::max(0.0f, pageUnits() * desktop_line - 8 - desktop_page); }
    float desktopPageShowing() const {
        const auto span = focusSpan();
        if (span.bottom <= 0) return std::clamp(flow_scroll, 0.0f, desktopPageOver());
        const float top = span.top * desktop_line, low = std::min(top, std::max(0.0f, span.bottom * desktop_line - desktop_page));
        return std::min(desktopPageOver(), std::clamp(flow_scroll, low, top));
    }
    static Item tabItemOf(Tab which) {
        switch (which) {
        case Tab::general: return Item::tab_general;
        case Tab::artwork: return Item::tab_artwork;
        case Tab::launch: return Item::tab_launch;
        case Tab::scripts: return Item::tab_scripts;
        case Tab::mods: return Item::tab_mods;
        case Tab::extras: return Item::tab_extras;
        case Tab::music: return Item::tab_music;
        case Tab::variables: return Item::tab_variables;
        case Tab::changes: return Item::tab_changes;
        }
        return Item::tab_launch;
    }
    // An option on the page shown; how many there are.
    bool optionOn(int index) const { return optionOn(index, tab); }
    bool optionOn(int index, Tab page) const {
        return flags && index >= 0 && index < static_cast<int>(options.size()) && pageOf(options[static_cast<size_t>(index)].kind) == page;
    }
    int optionCount() const { return optionCount(tab); }
    int optionCount(Tab page) const {
        int count = 0;
        for (int index = 0; index < static_cast<int>(options.size()); ++index) count += optionOn(index, page);
        return count;
    }
    // Uruchamianie: where "Obraz i wydajność" starts among its non-location options (a heading before it); -1: none of them.
    int pictureFrom() const { return pictureFrom(tab); }
    int pictureFrom(Tab page) const {
        if (page != Tab::launch) return -1;
        int place = 0;
        for (int index = 0; index < static_cast<int>(options.size()); ++index) {
            if (!optionOn(index, page) || options[static_cast<size_t>(index)].location()) continue;
            const auto kind = options[static_cast<size_t>(index)].kind;
            if (kind == Option::Kind::fps_limit || kind == Option::Kind::gpu_profile || kind == Option::Kind::hdr) return place;
            ++place;
        }
        return -1;
    }
    bool lined() const { return lined(tab); }
    bool lined(Tab page) const { return flags && (page == Tab::launch || page == Tab::scripts); }
    std::vector<PageLine> pageLines() const { return pageLines(tab); }
    std::vector<PageLine> pageLines(Tab page) const {
        std::vector<PageLine> lines;
        if (!lined(page)) return lines;
        using Line = PageLine::Kind;
        float top = 0;
        const auto wide = [&](Line kind, int index, float high) { lines.push_back({kind, index, top, high}); top += high; };
        const auto heading = [&](int index) { wide(Line::heading, index, heading_high + (lines.empty() ? 0.0f : group_gap)); };
        // Game folder and executable sit at the very top of Uruchamianie.
        for (int index = 0; index < static_cast<int>(options.size()); ++index)
            if (optionOn(index, page) && options[static_cast<size_t>(index)].location()) wide(Line::option, index, 1.0f);
        for (int index = 0; index < field_count; ++index) if (shows(index, page)) wide(Line::field, index, index == arguments_field && chipsShown(page) ? chips_high : 1);
        const int picture = pictureFrom(page);
        int place = 0;
        for (int index = 0; index < static_cast<int>(options.size()); ++index) {
            if (!optionOn(index, page) || options[static_cast<size_t>(index)].location()) continue;
            if (place++ == picture) heading(0);
            wide(Line::option, index, options[static_cast<size_t>(index)].kind == Option::Kind::fps_limit ? limit_high : 1.0f);
        }
        if (const int count = static_cast<int>(links(page).size())) {
            if (picture >= 0) heading(1);
            for (int index = 0; index < count; ++index) wide(Line::link, index, 1);
        }
        return lines;
    }
    static float lineUnits(const std::vector<PageLine>& lines) {
        float units = 0;
        for (const auto& line : lines) units = std::max(units, line.top + line.high);
        return units;
    }
    // The frame limit's row on the page shown (-1: none); whether the focus stands on it.
    int limitRow() const {
        for (int index = 0; index < static_cast<int>(options.size()); ++index)
            if (optionOn(index) && options[static_cast<size_t>(index)].kind == Option::Kind::fps_limit) return index;
        return -1;
    }
    bool onLimit() const { return focus == Item::option && option >= 0 && option == limitRow(); }
    bool chipsShown() const { return chipsShown(tab); }
    bool chipsShown(Tab page) const { return flags && page == Tab::launch && shows(arguments_field, page) && !emulated(); }
    bool chipOn(int index) const { return findOption(fields[arguments_field], chips[static_cast<size_t>(index)].option) != std::wstring::npos; }
    int extraCount() const { return extraCount(tab); }
    int extraCount(Tab page) const { return extras(page) ? static_cast<int>(extra_rows.size()) : 0; }
    Dropdown dropdown;
    bool editing() const { return !id.empty(); }
    bool launchOptions() const { return target != Target::custom; }
    // The desktop window: a new game has the file row's "Wybierz" like an edited one, and "Dodaj folder jako bibliotekę" at the bottom.
    bool desktop = false;
    // Tryb TV: "Wskaż plik" / "Wskaż folder" (the launch tab's).
    bool pills() const { return pills(tab); }
    bool pills(Tab page) const { return target == Target::custom && !editing() && !desktop && page == Tab::launch; }
    int modCount() const { return static_cast<int>(mod_rows.size()); }
    bool folderButton() const { return target == Target::custom && !editing() && desktop && tab == Tab::launch; }
    // The file row's "Wybierz…" (a game being edited; a new one has the pills).
    bool browses(int index) const { return index == wine_field ? !vars_steam : index != file_field || !pills(); }
    bool posterShown() const { return target == Target::custom && !general_offered; }
    bool posterVisible() const { return posterShown() && tab == Tab::launch; }
    const std::string& gameId() const { return editing() ? id : pending_id; }
    bool emulated() const { return target == Target::custom && !fields[platform_field].empty(); }
    bool shows(int index) const { return shows(index, tab); }
    bool shows(int index, Tab page) const {
        if (metaField(index)) return general(page);
        if (index == music_query_field) return music(page);
        if (scriptField(index)) return scripts(page);
        // Dla zaawansowanych: the working directory and the game's own DLLs, above the scripts.
        if (index == directory_field) return scripts(page) && !emulated() && (target == Target::custom || target == Target::drm_free);
        if (index == dll_field) return compat && scripts(page);
        if (index == wine_field) return vars_offered ? variables(page) : compat && page == Tab::launch;
        if (page != Tab::launch) return false;
        if (index == name_field && general_offered) return false; // Edited game's title lives on Gra.
        if (index == platform_field) return emulated();
        if (target == Target::other) return false;
        return target == Target::custom || (target == Target::drm_free ? index != name_field : index == arguments_field);
    }
    unsigned hidden() const { // Bit per field the panel leaves out.
        unsigned mask = 0;
        for (int index = 0; index < field_count; ++index) if (!shows(index)) mask |= 1u << index;
        return mask;
    }
};

// Both windows' words and icons (custom_game_renderer.cpp).
struct LinkText { wchar_t icon; std::wstring title, detail, action; };
std::wstring tabLabel(const State& ui, Tab tab);
wchar_t tabIcon(const State& ui, Tab tab);
std::wstring pageTitle(const State& ui); // "Muzyka", "Mody", "Dla zaawansowanych"; empty on a tab's first page.
LinkText linkText(const State& ui, Link link);

// An emulated game's file is its ROM and its options an emulator command of its own.
inline const wchar_t* emulatedLabel(const State& state, int index, const wchar_t* label) {
    if (!state.emulated()) return label;
    if (index == file_field) return tr(L"Plik ROM lub obraz płyty");
    if (index == arguments_field) return tr(L"Polecenie emulatora");
    return label;
}
inline const wchar_t* emulatedHint(const State& state, int index) {
    if (!state.emulated()) return nullptr;
    if (index == arguments_field) return tr(L"Puste: emulator systemu. Np. \"C:\\Emu\\pcsx2.exe\" %ROM%");
    if (index == platform_field) return tr(L"Strzałki lub Enter: inna platforma");
    return nullptr;
}

// What a script's empty field suggests.
inline const wchar_t* scriptHint(int index) {
#ifdef _WIN32
    if (index == before_field) return tr(L"Np. C:\\Narzędzia\\przed.bat -cicho albo Start-Process notepad");
    if (index == started_field) return tr(L"Np. Start-Process \"C:\\Narzędzia\\trener.exe\"");
    return tr(L"Np. C:\\Narzędzia\\po.vbs albo Stop-Process -Name trener");
#else
    if (index == before_field) return tr(L"Np. ~/skrypty/przed.sh --cicho");
    if (index == started_field) return tr(L"Np. notify-send \"Gra wystartowała\"");
    return tr(L"Np. ~/skrypty/po.sh; pkill trener");
#endif
}

// Text field behind an item, -1 for buttons.
inline int field(Item item) {
    switch (item) {
    case Item::name: return name_field;
    case Item::file: return file_field;
    case Item::arguments: return arguments_field;
    case Item::directory: return directory_field;
    case Item::dll: return dll_field;
    case Item::wine: return wine_field;
    case Item::platform: return platform_field;
    case Item::before: return before_field;
    case Item::started: return started_field;
    case Item::exited: return exited_field;
    case Item::meta_title: return meta_title_field;
    case Item::meta_desc: return meta_desc_field;
    case Item::meta_dev: return meta_dev_field;
    case Item::meta_pub: return meta_pub_field;
    case Item::meta_release: return meta_release_field;
    case Item::meta_genres: return meta_genres_field;
    case Item::meta_playtime: return meta_playtime_field;
    case Item::music_query: return music_query_field;
    default: return -1;
    }
}
// Rows 0..field_count-1 hold the fields, then buttons and specialised tabs.
inline constexpr int buttons_row = field_count, identify_row = field_count + 1, tabs_row = field_count + 2, mods_row = field_count + 3,
                     nfc_row = field_count + 4, meta_actions_row = field_count + 5, art_row = field_count + 6, extras_row = field_count + 7,
                     music_rows_row = field_count + 8, vars_row = field_count + 9, changes_row = field_count + 10;
inline int row(Item item) {
    switch (item) {
    case Item::name: return 0;
    case Item::file: case Item::file_browse: return 1;
    case Item::arguments: return 2;
    case Item::directory: case Item::directory_browse: return 3;
    case Item::dll: return 4;
    case Item::wine: case Item::wine_page: return 5;
    case Item::platform: return 6;
    case Item::before: case Item::test_before: return before_field;
    case Item::started: case Item::test_started: return started_field;
    case Item::exited: case Item::test_exited: return exited_field;
    case Item::meta_title: return meta_title_field;
    case Item::meta_desc: return meta_desc_field;
    case Item::meta_dev: return meta_dev_field;
    case Item::meta_pub: return meta_pub_field;
    case Item::meta_release: return meta_release_field;
    case Item::meta_genres: return meta_genres_field;
    case Item::meta_playtime: return meta_playtime_field;
    case Item::music_query: case Item::music_search: return music_query_field;
    case Item::music_current: case Item::music_forget: case Item::music_row: case Item::music_use: return music_rows_row;
    case Item::meta_identify: case Item::meta_restore: return meta_actions_row;
    case Item::art_cover: case Item::art_poster: case Item::art_landscape: case Item::art_hero: case Item::art_logo: case Item::art_disc: case Item::art_scan:
    case Item::art_crop_cover: case Item::art_crop_hero: case Item::art_retry: return art_row;
    case Item::extra_row: return extras_row;
    case Item::identify: return identify_row;
    case Item::tab_general: case Item::tab_artwork: case Item::tab_launch: case Item::tab_scripts: case Item::tab_mods: case Item::tab_extras:
    case Item::tab_music: case Item::tab_variables: case Item::tab_changes: return tabs_row;
    case Item::var_tool: case Item::var_card: return vars_row;
    case Item::change_undo: case Item::changes_copy: case Item::changes_paste: return changes_row;
    case Item::mods_open: case Item::mods_folder: case Item::mod_method: case Item::mod_action: case Item::mod_remove: return mods_row;
    case Item::nfc_bind: case Item::nfc_unbind: case Item::nfc_suspend: return nfc_row;
    case Item::chip: return arguments_field;
    default: return buttons_row;
    }
}
inline State::Span State::focusSpan() const {
    if (lined()) {
        using Line = PageLine::Kind;
        const int at = focus == Item::chip ? static_cast<int>(arguments_field) : row(focus);
        const bool choice = focus == Item::option || focus == Item::option_more || focus == Item::option_reset || focus == Item::limit_ring;
        if (at >= field_count && !choice && focus != Item::page_link) return {};
        const auto kind = focus == Item::page_link ? Line::link : choice ? Line::option : Line::field;
        const int index = kind == Line::link ? link : kind == Line::option ? option : at;
        const auto lines = pageLines();
        for (size_t i = 0; i < lines.size(); ++i)
            if (lines[i].kind == kind && lines[i].index == index)
                return {i && lines[i - 1].kind == Line::heading ? lines[i - 1].top + lines[i - 1].high - heading_high : lines[i].top, lines[i].top + lines[i].high};
        return {};
    }
    if (!extras()) return {};
    int place = 0;
    const int saves = savesCount(), cards = extraCount() - saves + (saves ? 1 : 0);
    if (focus == Item::extra_row) place = extra_row < saves ? 0 : extra_row - saves + (saves ? 1 : 0);
    else if (focus == Item::nfc_bind || focus == Item::nfc_unbind || focus == Item::nfc_suspend) place = cards + (focus == Item::nfc_suspend);
    else if (focus == Item::option) {
        place = cards + nfcCount();
        for (int index = 0; index < option; ++index) place += optionOn(index);
    } else return {};
    const auto at = placeOf(sections(), place);
    return {at.top - (at.headed ? heading_high : 0.0f), at.top + 1};
}
inline bool browseRow(int index) { return index == file_field || index == directory_field || index == wine_field || scriptField(index) || index == music_query_field; }
// The button beside a row's field.
inline Item browseItem(int index) {
    switch (index) {
    case file_field: return Item::file_browse;
    case wine_field: return Item::wine_page;
    case before_field: return Item::test_before;
    case started_field: return Item::test_started;
    case exited_field: return Item::test_exited;
    case music_query_field: return Item::music_search;
    default: return Item::directory_browse;
    }
}
// A row's field item.
inline Item fieldItem(int index) {
    constexpr Item items[field_count] = {Item::name, Item::file, Item::arguments, Item::directory, Item::dll, Item::wine, Item::platform,
                                         Item::before, Item::started, Item::exited,
                                         Item::meta_title, Item::meta_desc, Item::meta_dev, Item::meta_pub, Item::meta_release, Item::meta_genres, Item::meta_playtime,
                                         Item::music_query};
    return items[index];
}
inline bool testItem(Item item) { return item == Item::test_before || item == Item::test_started || item == Item::test_exited; }

// Grafika's slots (Row 0: Kwadrat, Plakat, Kafel poziomy; Row 1: Tło, Logo, Płyta, Skan):
// each is as wide as its kind of picture asks, what is left of the row is shared. `label`: the strip under the picture.
inline settings_ui::Rect artSlotRect(int which, float left, float top, float width, float height, float gap, float pad, float label) {
    constexpr float row0[3] = {1.0f, 2.0f / 3.0f, 460.0f / 215.0f};
    constexpr float row1[4] = {2.4f, 1.7f, 1.0f, 0.75f};
    const int row = which < 3 ? 0 : 1;
    const int count = row == 0 ? 3 : 4;
    const int col = row == 0 ? which : which - 3;
    const float* row_ratios = row == 0 ? row0 : row1;
    float sum = 0;
    for (int c = 0; c < count; ++c) sum += row_ratios[c];
    const float room = width - static_cast<float>(count - 1) * gap - static_cast<float>(2 * count) * pad;
    const float picture = std::min(height - pad - label, room / sum), spare = (room - picture * sum) / static_cast<float>(count);
    const auto wide = [&](int column) { return 2 * pad + picture * row_ratios[column] + spare; };
    for (int column = 0; column < col; ++column) left += wide(column) + gap;
    top += static_cast<float>(row) * (height + gap);
    return {left, top, left + wide(col), top + height};
}

// Tryb TV's panel: a band with the game's picture, its cover, title and what starts it, the four tabs in it, the page
// under them, the buttons at the bottom. Most pages are a card per row over the width; Gra is a grid of captioned
// cards, Media the pictures over two links. A new game has a plain heading, two
// tabs and its poster on the right. The desktop window draws itself; its keys walk this same layout (spots).
struct Layout {
    float width, height;
    unsigned hidden = 0;   // State::hidden(): left-out fields; the others close up.
    bool poster = false;   // State::posterVisible(): the poster column on the right.
    bool pills = false;    // State::pills(): "Wskaż plik" / "Wskaż folder", the first row.
    bool tabs = false;
    bool band = false;     // The picture's band (a game that is there already).
    int tab_count = 0;
    std::array<Tab, max_tabs> tab_order{};
    bool general = false;
    bool meta_identify = false, meta_overridden = false;
    bool artwork = false;
    bool mods = false;     // State::mods(): the Mody page is shown.
    bool extras = false;   // State::extras(): the Pliki i dodatki page is shown.
    int extra_count = 0;
    bool nfc = false;      // State::nfc(): the NFC cards on Pliki i dodatki are shown.
    bool nfc_bound = false, nfc_pairing = false;
    bool music = false;    // State::music(): the Muzyka page is shown.
    int music_count = 0;
    bool music_has = false, music_forget = false;
    bool instant = false, subpage = false, editing = false, chips_shown = false, folder_button = false;
    int mod_count = 0;
    std::vector<bool> mod_headers, mod_methods, mod_actions;
    bool mod_emulator = false, mod_warning = false;
    bool variables = false; // State::variables(): "Proton i zmienne" is shown.
    bool vars_steam = false;
    bool changes = false;   // State::changes(): "Co ta gra ma inaczej" is shown.
    bool changes_any = false, changes_paste = false;
    std::vector<FlowLine> flow_lines;
    std::vector<size_t> flow_indices; // Row to line, skipping the optional group headings.
    float page_units = 0;        // State::pageUnits(): those pages and Pliki i dodatki.
    std::vector<PageLine> lines; // State::pageLines(): Uruchamianie, "Dla zaawansowanych".
    int saves = 0;               // State::savesCount(): the buttons of the saves' card.
    float flow_scroll = 0;
    bool flat = false; // The whole column under the page's fixed rows, the buttons after its end: how the arrows and Tab walk it.
    std::vector<int> options;          // The page's own, as their places in State::options.
    std::vector<Link> link_list;
    std::vector<Section> section_list; // Pliki i dodatki.
    std::vector<bool> removable, more, opt_editable, opt_overridden; // Per mod row: its "Usuń"; per option: "…"/Otwórz, editable, overridden.
    int rows = 0;          // The tallest page's rows: the panel keeps its size across the pages.
    float step = 76;       // A row and the gap under it, smaller when the tallest page would not fit.
    float page_step = 76;  // This page's own: a page with fewer rows has room for higher ones.
    std::array<float, max_tabs> tab_widths{};
    Dropdown dropdown;
    int limit_row = -1;
    static constexpr float pad = 44, gap = 10, row_gap = 10, band_height = 212, plain_height = 164, tab_height = 48,
                           cover_width = 108, cover_height = 144,
                           poster_width = 200, poster_gap = 24, button_width = 170, tabbed_label_width = 270, value_width = 360,
                           method_width = 260, remove_width = 110, saves_button = 176, more_width = 46, bottom_space = 104, hints_space = 60, drop_row = 50;
    static constexpr int drop_visible = 7, grid_rows = 6, picture_rows = 8, flow_rows = 8;
    static int rowsOf(const State& s, Tab page, float units) {
        if (s.general(page)) return grid_rows + 1;
        if (s.artwork(page)) return picture_rows;
        if (s.mods(page) || s.variables(page) || s.changes(page)) return flow_rows;
        if (s.lined(page) || s.extras(page)) return std::min(flow_rows, static_cast<int>(std::ceil(units)));
        if (s.music(page)) return 2 + music_results;
        int count = s.pills(page) ? 1 : 0;
        for (int index = 0; index < field_count; ++index) count += s.shows(index, page);
        return count + s.chipsShown(page) + s.optionCount(page) + static_cast<int>(s.links(page).size()) + (s.pictureFrom(page) >= 0); // Two headings, half a row each.
    }
    static Layout of(const State& state, float width, float height) {
        Layout layout{width, height, state.hidden(), state.posterVisible(), state.pills(), state.tabs()};
        layout.band = state.flags;
        layout.tab_count = state.tabOrder(layout.tab_order);
        layout.general = state.general();
        layout.meta_identify = state.meta_identify_offered;
        layout.meta_overridden = state.meta_overridden;
        layout.artwork = state.artwork();
        layout.mods = state.mods();
        layout.extras = state.extras();
        layout.extra_count = state.extraCount();
        layout.nfc = state.nfc();
        layout.nfc_bound = !state.nfc_uid.empty();
        layout.nfc_pairing = state.nfc_pairing;
        layout.music = state.music();
        layout.music_count = state.musicCount();
        layout.music_has = state.music_has;
        layout.music_forget = state.music_has || state.music_silenced;
        layout.variables = state.variables();
        layout.vars_steam = state.vars_steam;
        layout.changes = state.changes();
        layout.changes_any = state.changes_count > 0;
        layout.changes_paste = !state.changes_from.empty();
        layout.lines = state.pageLines();
        layout.saves = state.extras() ? state.savesCount() : 0;
        layout.mod_emulator = !state.mod_target.empty();
        layout.mod_warning = !state.mod_warning.empty();
        layout.flow_lines = state.flow(tv_flow);
        layout.flow_indices.reserve(layout.flow_lines.size());
        for (size_t i = 0; i < layout.flow_lines.size(); ++i)
            if (!layout.flow_lines[i].heading) layout.flow_indices.push_back(i);
        layout.instant = state.instantTab();
        layout.subpage = state.subpage();
        layout.editing = state.editing();
        layout.chips_shown = state.chipsShown();
        layout.folder_button = state.folderButton();
        layout.mod_count = state.modCount();
        layout.link_list = state.links();
        layout.section_list = state.sections();
        for (int index = 0; index < static_cast<int>(state.options.size()); ++index) if (state.optionOn(index)) layout.options.push_back(index);
        if (layout.mods) for (const auto& row : state.mod_rows) {
            layout.removable.push_back(row.removable);
            layout.mod_headers.push_back(row.group != ModGroup::none);
            layout.mod_methods.push_back(row.methods);
            layout.mod_actions.push_back(!row.action.empty());
        }
        for (const auto& option : state.options) {
            layout.more.push_back(option.more);
            layout.opt_editable.push_back(option.editable);
            layout.opt_overridden.push_back(option.overridden);
        }
        if (state.dropdown.open) layout.dropdown = state.dropdown;
        layout.limit_row = state.limitRow();
        const float units = layout.page_units = state.pageUnits();
        const int own = rowsOf(state, state.tab, units);
        layout.rows = own;
        std::array<Tab, max_tabs> all{};
        for (int i = 0, count = state.pages(all); i < count; ++i) {
            const auto page = all[static_cast<size_t>(i)];
            if (page == state.tab) continue;
            layout.rows = std::max(layout.rows, rowsOf(state, page, state.pageUnits(page)));
        }
        const float room = height - 20 - hints_space - layout.bodyOffset() - bottom_space;
        if (layout.rows > 0) layout.step = std::clamp((room + row_gap) / static_cast<float>(layout.rows), 50.0f, 76.0f);
        layout.page_step = own > 0 ? std::clamp((layout.bodyHeight() + row_gap) / static_cast<float>(own), layout.step, 76.0f) : layout.step;
        if (layout.flows()) layout.page_step = layout.page_units > 0 ? 78.0f : 72.0f; // Its column takes what is left.

        for (int i = 0; i < layout.tab_count; ++i) // By its name, in any language.
            layout.tab_widths[static_cast<size_t>(i)] = std::clamp(84.0f + 10.4f * static_cast<float>(tabLabel(state, layout.tab_order[static_cast<size_t>(i)]).size()), 124.0f, 290.0f);
        layout.flow_scroll = std::clamp(state.flow_scroll, 0.0f, layout.flowOver());
        return layout;
    }
    // The column between the page's fixed rows and the buttons; what is out of it is neither drawn nor clicked.
    bool flows() const { return page_units > 0 || variables || mods || changes; }
    bool scrolls(Item item) const {
        if (extras) return item == Item::option || item == Item::extra_row || item == Item::nfc_bind || item == Item::nfc_unbind || item == Item::nfc_suspend;
        if (lines.empty()) return item == Item::var_card || item == Item::change_undo || modItem(item);
        return row(item) < field_count || item == Item::option || item == Item::option_more || item == Item::option_reset || item == Item::page_link;
    }
    settings_ui::Rect flowView() const {
        const float top = page_units > 0 ? bodyTop() : card(variables ? 2 : 1).top + (mods && mod_warning ? 44.0f : 0.0f);
        return {bodyLeft(), top, rowsRight(), panel().bottom - bottom_space};
    }
    float flowOver() const { // How far it reaches past its view.
        if (page_units <= 0 && flow_lines.empty()) return 0;
        const auto view = flowView();
        const float content = page_units <= 0 ? flow_lines.back().bottom : page_units * page_step - 8;
        return std::max(0.0f, content - (view.bottom - view.top));
    }
    settings_ui::Rect flowLine(const FlowLine& line) const {
        const float top = flowView().top - (flat ? 0.0f : flow_scroll);
        return {bodyLeft(), top + line.top, rowsRight(), top + line.bottom};
    }
    settings_ui::Rect flowRect(int row) const {
        if (row < 0 || static_cast<size_t>(row) >= flow_indices.size()) return {};
        return flowLine(flow_lines[flow_indices[static_cast<size_t>(row)]]);
    }
    settings_ui::Rect warningRow() const { const auto r = card(1); return {r.left, r.top, r.right, r.top + 36}; }
    settings_ui::Rect varTool() const { return control(card(0), 0, value_width); }
    settings_ui::Rect changesCopy() const { return control(card(0), 0, 210); }
    settings_ui::Rect changesPaste() const { return control(card(0), changes_any ? 220.0f : 0.0f, 300); }
    settings_ui::Rect changeUndo(int row) const { return control(flowRect(row), 0, button_width); }
    int changeAt(float x, float y) const {
        if (changes && flowView().contains(x, y)) for (const auto& line : flow_lines) if (!line.heading && flowLine(line).contains(x, y)) return line.row;
        return -1;
    }
    settings_ui::Rect varControl(int row) const { return control(flowRect(row), 0, 240); }
    int varAt(float x, float y) const {
        if (variables && flowView().contains(x, y)) for (const auto& line : flow_lines) if (!line.heading && flowLine(line).contains(x, y)) return line.row;
        return -1;
    }
    float bodyOffset() const { return band ? band_height : tabs ? plain_height : 128.0f; }
    float rowHeight() const { return page_step - row_gap; }
    float bodyHeight() const {
        const float own = rows > 0 ? static_cast<float>(rows) * step - row_gap : 0.0f;
        return std::max(own, poster ? poster_width * 1.5f + 16 + 52 : 0.0f);
    }
    settings_ui::Rect panel() const {
        const float w = std::min(tabs ? 1360.0f : 1240.0f, width - 100), h = std::min(height - 20 - hints_space, bodyOffset() + bodyHeight() + bottom_space);
        const float top = std::min((height - h) * 0.5f, height - hints_space - h); // The hints lie under it, never over its buttons.
        return {(width - w) * 0.5f, top, (width + w) * 0.5f, top + h};
    }
    bool shown(int index) const { return !(hidden & (1u << index)); }
    bool browses(int index) const { return browseRow(index) && (index == wine_field ? !vars_steam : index != file_field || !pills); }
    int slot(int index) const { // A field's row among the shown ones (after the pills; the chips under the options).
        if (music && index == music_query_field) return 1; // Under the game's track.
        if (variables && index == wine_field) return 1;    // Under the Proton version.
        int result = (pills ? 1 : 0) + (chips_shown && index > arguments_field ? 1 : 0);
        for (int i = 0; i < index; ++i) result += shown(i);
        return result;
    }
    float bodyTop() const { return panel().top + bodyOffset(); }
    float bodyLeft() const { return panel().left + pad; }
    float rowsRight() const { return panel().right - pad - (poster ? poster_width + poster_gap : 0.0f); }
    float activeLabelWidth() const { return lines.empty() ? tabbed_label_width : 280.0f; }
    float labelInset() const { return lines.empty() ? 24.0f : 68.0f; } // After its icon.
    // A thing of a page drawn in lines (State::pageLines).
    settings_ui::Rect lineRect(PageLine::Kind kind, int index) const {
        for (const auto& line : lines) if (line.kind == kind && line.index == index) return lineRect(line);
        return {};
    }
    settings_ui::Rect lineRect(const PageLine& line) const {
        const float left = bodyLeft(), right = rowsRight(), top = bodyTop() + line.top * page_step - (flat ? 0.0f : flow_scroll);
        const float low = top + line.high * page_step - (line.kind == PageLine::Kind::heading ? 2.0f : 8.0f);
        return {left, line.kind == PageLine::Kind::heading ? low - heading_high * page_step : top, right, low};
    }
    // Reveal the whole card, including a field's chips or an option's secondary button.
    float pageShowing(const State& state) const {
        const auto span = state.focusSpan();
        if (page_units <= 0 || span.bottom <= 0) return flow_scroll;
        const auto view = flowView();
        const float top = span.top * page_step, low = std::min(top, std::max(0.0f, span.bottom * page_step - (view.bottom - view.top)));
        return std::min(flowOver(), std::clamp(flow_scroll, low, top));
    }
    settings_ui::Rect bandBox() const { const auto p = panel(); return {p.left, p.top, p.right, p.top + band_height}; }
    settings_ui::Rect headerCover() const { // 2:3 in the band.
        const auto p = panel();
        return {p.left + pad, p.top + 36, p.left + pad + cover_width, p.top + 36 + cover_height};
    }
    float headerLeft() const { return band ? headerCover().right + 26 : bodyLeft(); }
    // Row `index` of the shown page: its card.
    settings_ui::Rect card(int index) const {
        const float top = bodyTop() + static_cast<float>(index) * page_step;
        return {bodyLeft(), top, rowsRight(), top + rowHeight()};
    }
    // Card `index` of Pliki i dodatki, section by section.
    settings_ui::Rect extraCard(int index) const {
        const float top = bodyTop() + placeOf(section_list, index).top * page_step - (flat ? 0.0f : flow_scroll);
        return {bodyLeft(), top, rowsRight(), top + page_step - 8};
    }
    settings_ui::Rect sectionHeading(int index) const {
        int first = 0;
        for (int i = 0; i < index; ++i) first += section_list[static_cast<size_t>(i)].count;
        const float bottom = extraCard(first).top - 2;
        return {bodyLeft(), bottom - heading_high * page_step + 2, rowsRight(), bottom};
    }
    // Gra's grid: `rows` of six from `row`; column 0 the left part, 1 the right one, 2 and 3 its halves.
    settings_ui::Rect cell(int column, int row, int rows_high = 1) const {
        const float left = bodyLeft(), right = rowsRight(), split = left + (right - left) * 0.56f;
        const float unit = (bodyHeight() + 12) / static_cast<float>(grid_rows), top = bodyTop() + unit * static_cast<float>(row);
        const float bottom = top + unit * static_cast<float>(rows_high) - 12, middle = (split + 14 + right) * 0.5f;
        if (column == 0) return {left, top, split, bottom};
        return {column == 3 ? middle + 6 : split + 14, top, column == 2 ? middle - 6 : right, bottom};
    }
    settings_ui::Rect metaCard(int index) const {
        switch (index) {
        case meta_title_field: return cell(0, 0);
        case meta_desc_field: return cell(0, 1, 4);
        case meta_dev_field: return cell(2, 0);
        case meta_pub_field: return cell(3, 0);
        case meta_release_field: return cell(2, 1);
        case meta_playtime_field: return cell(3, 1);
        default: return cell(1, 2); // Its genres.
        }
    }
    // A control inside a card, `right` from its end: as high as fits, centred.
    settings_ui::Rect control(settings_ui::Rect row, float right, float w) const {
        const float h = std::min(46.0f, row.bottom - row.top - 12), y = (row.top + row.bottom - h) * 0.5f;
        return {row.right - 12 - right - w, y, row.right - 12 - right, y + h};
    }
    settings_ui::Rect tab(int which) const {
        float left = headerLeft() - (band ? 4.0f : 0.0f);
        for (int i = 0; i < which; ++i) left += tab_widths[static_cast<size_t>(i)] + 6;
        const float bottom = bodyTop() - 32;
        return {left, bottom - tab_height, left + tab_widths[static_cast<size_t>(which)], bottom};
    }
    // The pills side by side in the first row: 0 "Wskaż plik", 1 "Wskaż folder", 2 "Uruchom instalator".
    settings_ui::Rect pill(int which) const {
        const auto row = card(0); const float w = (row.right - row.left - gap * 2.0f) / 3.0f, left = row.left + static_cast<float>(which) * (w + gap);
        return {left, row.top, left + w, row.bottom};
    }
    // A field's card, its label on the left, the field and its button ("Wybierz…", "Testuj") on the right.
    settings_ui::Rect fieldRow(int index) const { return metaField(index) ? metaCard(index) : lines.empty() ? card(slot(index)) : lineRect(PageLine::Kind::field, index); }
    // The part of its card the field stands in: the launch options have the ready ones under them there.
    settings_ui::Rect fieldPart(int index) const {
        auto row = fieldRow(index);
        if (index == arguments_field && chips_shown && !lines.empty()) row.bottom = row.top + (row.bottom - row.top) * 0.54f;
        return row;
    }
    settings_ui::Rect label(int index) const { const auto row = fieldPart(index); return {row.left + labelInset(), row.top, row.left + activeLabelWidth(), row.bottom}; }
    settings_ui::Rect input(int index) const {
        const auto row = fieldPart(index);
        if (metaField(index)) return row; // Its caption is inside.
        const auto r = control(row, browses(index) ? button_width + gap : 0.0f, 0);
        return {row.left + activeLabelWidth() + 12, r.top, r.right, r.bottom};
    }
    settings_ui::Rect browse(int index) const { return control(fieldPart(index), 0, button_width); }
    settings_ui::Rect chipsRow() const { // Under the field, in its card.
        const auto row = fieldRow(arguments_field);
        return {row.left + activeLabelWidth() + 12, row.top + (row.bottom - row.top) * 0.54f, row.right - 12, row.bottom - 10};
    }
    settings_ui::Rect chip(int index) const { // Each by its name, in any language.
        const auto row = chipsRow();
        const auto wide = [&](size_t i) { return 46.0f + 9.4f * static_cast<float>(std::wstring_view(tr(chips[i].label)).size()); };
        float sum = 0;
        for (size_t i = 0; i < chips.size(); ++i) sum += wide(i);
        const float scale = std::min(1.0f, (row.right - row.left - 8.0f * static_cast<float>(chips.size() - 1)) / sum);
        float left = row.left;
        for (size_t i = 0; i < static_cast<size_t>(index); ++i) left += wide(i) * scale + 8;
        return {left, row.top, left + wide(static_cast<size_t>(index)) * scale, row.bottom};
    }
    // An option's card; a choice's value (it opens the list) and the "…" at its end. `index`: in State::options.
    settings_ui::Rect option(int index) const {
        const auto at = std::find(options.begin(), options.end(), index);
        if (at == options.end()) return {};
        const int place = static_cast<int>(at - options.begin());
        if (general) return cell(1, 4 + place);
        if (extras) return extraCard(extraCards() + (nfc ? (nfc_bound ? 2 : 1) : 0) + place);
        return lines.empty() ? card(slot(field_count) + place) : lineRect(PageLine::Kind::option, index);
    }
    settings_ui::Rect optionReset(int index) const { return control(option(index), 0, more_width); }
    settings_ui::Rect optionMore(int index) const {
        if (static_cast<size_t>(index) < opt_editable.size() && opt_editable[static_cast<size_t>(index)]) {
            const float right = static_cast<size_t>(index) < opt_overridden.size() && opt_overridden[static_cast<size_t>(index)] ? more_width + gap : 0.0f;
            return control(option(index), right, 130.0f);
        }
        return control(option(index), 0, more_width);
    }
    settings_ui::Rect optionValue(int index) const { return control(option(index), 0, general ? 280.0f : value_width); }
    // The frame limit's circles in its row, and the panel under it that sets one's own value: a step back, the number, a step on.
    settings_ui::Rect ring(int which) const {
        const auto row = option(limit_row);
        const float size = std::min(68.0f, row.bottom - row.top - 18);
        return limitRing(which, row.right - 18, (row.top + row.bottom) * 0.5f, size, 12, 180, size);
    }
    int ringAt(float x, float y) const {
        if (!lines.empty() && !flowView().contains(x, y)) return -1;
        if (limit_row >= 0) for (int which = 0; which < limit_rings; ++which) if (ring(which).contains(x, y)) return which;
        return -1;
    }
    settings_ui::Rect limitBox() const {
        const auto row = option(limit_row);
        constexpr float w = 540, h = 268;
        const float top = row.bottom + 14 + h > height - 16 ? row.top - 14 - h : row.bottom + 14;
        return {row.right - w, top, row.right, top + h};
    }
    int limitStepAt(float x) const { const auto box = limitBox(); return x < box.left + 180 ? -1 : x > box.right - 180 ? 1 : 0; }
    int optionAt(float x, float y) const {
        for (const int index : options) if (option(index).contains(x, y)) return index;
        return -1;
    }
    // A page of its own behind the tab's: Gra's collections, Media's music and screenshots, "Dla zaawansowanych", Mody.
    settings_ui::Rect link(int index) const {
        if (general) return cell(1, 3);
        if (artwork) {
            const float w = (rowsRight() - bodyLeft() - 14) * 0.5f, left = bodyLeft() + static_cast<float>(index) * (w + 14), bottom = bodyTop() + bodyHeight();
            return {left, bottom - 76, left + w, bottom};
        }
        return lineRect(PageLine::Kind::link, index);
    }
    int linkAt(float x, float y) const {
        for (int index = 0; index < static_cast<int>(link_list.size()); ++index) if (link(index).contains(x, y)) return index;
        return -1;
    }
    int chipAt(float x, float y) const {
        if (chips_shown) for (int index = 0; index < static_cast<int>(chips.size()); ++index) if (chip(index).contains(x, y)) return index;
        return -1;
    }
    // The poster (2:3) at the top of its column, "Zidentyfikuj grę" under it.
    settings_ui::Rect posterBox() const {
        const auto p = panel(); const float top = bodyTop();
        return {p.right - pad - poster_width, top, p.right - pad, top + poster_width * 1.5f};
    }
    settings_ui::Rect identify() const {
        const auto box = posterBox();
        return {box.left, box.bottom + 16, box.right, box.bottom + 16 + 52};
    }
    settings_ui::Rect error() const { // Between the buttons.
        const auto left = editing || subpage ? button(Item::remove).right + 20 : bodyLeft(), right = button(instant ? Item::save : Item::cancel).left - 20;
        const auto r = button(Item::save);
        return {left, r.top, right, r.bottom};
    }
    // The Mody page: the folder's card (its path and "Zmień…"), then a card per mod: its name and state on
    // the left; its method (a list), "Usuń" for Launchme's own, and install at the row's end.
    settings_ui::Rect modsFolderRow() const { return card(0); }
    settings_ui::Rect modsFolderButton() const { return control(card(0), 0, button_width); }
    settings_ui::Rect modsOpenButton() const { return control(card(0), button_width + gap, button_width + 20); } // A game's; an emulator's folder only opens.
    settings_ui::Rect modRow(int row) const { return flowRect(row); }
    settings_ui::Rect modAction(int row) const { return control(modRow(row), 0, button_width); }
    settings_ui::Rect modRemove(int row) const { // At the row's end where there is nothing to install.
        return control(modRow(row), static_cast<size_t>(row) < mod_actions.size() && !mod_actions[static_cast<size_t>(row)] ? 0.0f : button_width + gap, remove_width);
    }
    settings_ui::Rect modMethod(int row) const { // As far as the buttons the row has.
        const auto at = static_cast<size_t>(row);
        const bool acts = at >= mod_actions.size() || mod_actions[at], removes = at >= removable.size() || removable[at];
        const float after = (acts ? button_width + gap : 0.0f) + (removes ? remove_width + gap : 0.0f), most = remove_width + button_width + 2 * gap + method_width;
        return control(modRow(row), after, acts ? most - after : method_width);
    }
    settings_ui::Rect modName(int row) const { const auto r = modRow(row); return {r.left + 24, r.top, modMethod(row).left - gap, r.bottom}; }
    int modAt(float x, float y) const {
        if (!mods || !flowView().contains(x, y)) return -1;
        for (int row = 0; row < mod_count; ++row) if (modRow(row).contains(x, y)) return row;
        return -1;
    }
    // Gra: "Zidentyfikuj grę…" and "Przywróć automatyczne" under the description.
    settings_ui::Rect metaActionsRow() const { return cell(0, 5); }
    settings_ui::Rect metaIdentifyButton() const {
        const auto r = metaActionsRow(); const float y = (r.top + r.bottom) * 0.5f;
        return {r.left, y - 24, r.left + 270, y + 24};
    }
    settings_ui::Rect metaRestoreButton() const {
        auto r = metaIdentifyButton();
        if (meta_identify) { r.left = r.right + 12; r.right = r.left + 280; }
        return r;
    }
    // Media: 6 artwork preview slots in a 3×2 grid (Kwadrat, Plakat, Kafel poziomy / Tło, Logo, Płyta), 3 buttons, the links.
    settings_ui::Rect artSlot(int which) const {
        constexpr float between = 12.0f;
        const float h = std::clamp((bodyHeight() - 48.0f - 76.0f - 3 * between) * 0.5f, 118.0f, 230.0f);
        return artSlotRect(which, bodyLeft(), bodyTop(), rowsRight() - bodyLeft(), h, between, 8, 34);
    }
    settings_ui::Rect artAction(int which) const {
        const float w = (rowsRight() - bodyLeft() - 2 * 14.0f) / 3.0f, left = bodyLeft() + static_cast<float>(which) * (w + 14.0f);
        const float top = artSlot(3).bottom + 12.0f;
        return {left, top, left + w, top + 48.0f};
    }
    // Zapisy i dodatki: its extra_rows (saves, shortcuts), NFC cards, then companion add-ons at the bottom.
    int extraPlace() const { return 0; }
    int extraCards() const { return extra_count - saves + (saves ? 1 : 0); } // The saves' rows are one card.
    settings_ui::Rect extraRow(int index) const { return extraCard(extraPlace() + (index < saves ? 0 : index - saves + (saves ? 1 : 0))); }
    settings_ui::Rect extraAction(int index) const { // The saves' buttons from the left: a copy, back from it, all of them, the cloud.
        if (index >= saves) return control(extraRow(index), 0, button_width);
        return control(extraRow(index), static_cast<float>(saves - 1 - index) * (saves_button + gap), saves_button);
    }
    int extraAt(float x, float y) const {
        if (!extras || !flowView().contains(x, y)) return -1;
        for (int row = 0; row < extra_count; ++row) if ((row < saves ? extraAction(row) : extraRow(row)).contains(x, y)) return row;
        return -1;
    }
    settings_ui::Rect nfcCardRow() const { return extraCard(extraPlace() + extraCards()); }
    settings_ui::Rect nfcBindButton() const { return control(nfcCardRow(), 0, button_width - 20); }
    settings_ui::Rect nfcUnbindButton() const { return control(nfcCardRow(), button_width - 20 + gap, remove_width - 14); }
    settings_ui::Rect nfcSuspendRow() const { return extraCard(extraPlace() + extraCards() + 1); }
    // Muzyka: the game's track (Odsłuchaj, Usuń), the search with "Szukaj", then a card per result (Użyj).
    settings_ui::Rect musicCurrentRow() const { return card(0); }
    settings_ui::Rect musicPlay() const { return control(card(0), music_forget ? button_width + gap : 0.0f, button_width); }
    settings_ui::Rect musicForget() const { return control(card(0), 0, button_width); }
    settings_ui::Rect musicRow(int index) const { return card(2 + index); }
    settings_ui::Rect musicUse(int index) const { return control(musicRow(index), 0, button_width); }
    int musicAt(float x, float y) const {
        if (!music) return -1;
        for (int row = 0; row < music_count; ++row) if (musicRow(row).contains(x, y)) return row;
        return -1;
    }
    int tabIndex(Item item) const {
        for (int i = 0; i < tab_count; ++i) if (State::tabItemOf(tab_order[static_cast<size_t>(i)]) == item) return i;
        return -1;
    }
    settings_ui::Rect button(Item item) const {
        const auto p = panel(); const float bottom = p.bottom - 26 + (flat ? flowOver() : 0.0f), top = bottom - 50;
        if (item == Item::pick_folder) return {bodyLeft(), top, bodyLeft() + button_width + 90, bottom};      // The desktop window's.
        if (item == Item::pick_installer) return {bodyLeft() + button_width + 100, top, bodyLeft() + 2 * button_width + 140, bottom};
        if (item == Item::remove || item == Item::page_back) return {bodyLeft(), top, bodyLeft() + button_width + 70, bottom}; // "Usuń z biblioteki" is longer.
        const float right = item == Item::save ? p.right - pad : p.right - pad - button_width - gap;
        return {right - button_width, top, right, bottom};
    }
    // The list a choice or a method opens: under its control (above when it would not fit), as wide as it.
    settings_ui::Rect dropdownAnchor() const {
        return dropdown.owner == Item::mod_method ? modMethod(dropdown.index) : dropdown.owner == Item::var_tool ? varTool() :
               dropdown.owner == Item::var_card ? varControl(dropdown.index) : optionValue(dropdown.index);
    }
    int dropdownFirst() const {
        const int count = static_cast<int>(dropdown.items.size());
        return std::clamp(dropdown.focus - drop_visible / 2, 0, std::max(0, count - drop_visible));
    }
    settings_ui::Rect dropdownBox() const {
        const auto anchor = dropdownAnchor();
        const int visible = std::min(drop_visible, static_cast<int>(dropdown.items.size()));
        const float h = static_cast<float>(visible) * drop_row + 12, w = std::max(anchor.right - anchor.left, 360.0f);
        float top = anchor.bottom + 6;
        if (top + h > height - 16) top = anchor.top - 6 - h;
        return {anchor.right - w, top, anchor.right, top + h};
    }
    settings_ui::Rect dropdownRow(int item) const {
        const auto box = dropdownBox(); const float top = box.top + 6 + static_cast<float>(item - dropdownFirst()) * drop_row;
        return {box.left + 6, top, box.right - 6, top + drop_row};
    }
    int dropdownAt(float x, float y) const {
        const int count = static_cast<int>(dropdown.items.size()), first = dropdownFirst();
        for (int item = first; item < std::min(count, first + drop_visible); ++item)
            if (!dropdown.isDivider(item) && dropdownRow(item).contains(x, y)) return item;
        return -1;
    }
    // Autocomplete popup under wine_field / dll_field (above if it would leave the screen).
    settings_ui::Rect suggestBox(int field_index, int count) const {
        const auto anchor = input(field_index);
        const int visible = std::min(6, std::max(0, count));
        const float h = static_cast<float>(visible) * 44.0f + 32.0f;
        const float w = std::max(anchor.right - anchor.left, 560.0f);
        const float left = std::max(panel().left + pad, std::min(anchor.left, panel().right - pad - w));
        float top = anchor.bottom + 6.0f;
        if (top + h > height - 16.0f) top = anchor.top - 6.0f - h;
        return {left, top, left + w, top + h};
    }
    settings_ui::Rect suggestRow(int field_index, int count, int item) const {
        const auto box = suggestBox(field_index, count);
        const float top = box.top + 6.0f + static_cast<float>(item) * 44.0f;
        return {box.left + 6.0f, top, box.right - 6.0f, top + 42.0f};
    }
    int suggestAt(int field_index, int count, float x, float y) const {
        const int visible = std::min(6, std::max(0, count));
        for (int i = 0; i < visible; ++i)
            if (suggestRow(field_index, count, i).contains(x, y)) return i;
        return -1;
    }
    // Everything the focus can stand on, in reading order (Tab's too): the item, which of its rows, its place.
    struct Spot { Item item; int sub; settings_ui::Rect r; };
    std::vector<Spot> spots() const {
        std::vector<Spot> list;
        const auto add = [&](Item item, settings_ui::Rect r, int sub = 0) { list.push_back({item, sub, r}); };
        for (int i = 0; i < tab_count; ++i) add(State::tabItemOf(tab_order[static_cast<size_t>(i)]), tab(i));
        if (pills) { add(Item::pick_file, pill(0)); add(Item::pick_folder, pill(1)); add(Item::pick_installer, pill(2)); }
        if (music) {
            if (music_has) add(Item::music_current, musicPlay());
            if (music_forget) add(Item::music_forget, musicForget());
        }
        if (variables) add(Item::var_tool, varTool());
        if (!lines.empty()) {
            for (const auto& line : lines) {
                if (line.kind == PageLine::Kind::field) {
                    const int index = line.index;
                    add(fieldItem(index), input(index));
                    if (browses(index)) add(browseItem(index), browse(index));
                    if (index == arguments_field && chips_shown) for (int i = 0; i < static_cast<int>(chips.size()); ++i) add(Item::chip, chip(i), i);
                } else if (line.kind == PageLine::Kind::option) {
                    const int index = line.index;
                    add(Item::option, option(index), index);
                    if (more[static_cast<size_t>(index)]) add(Item::option_more, optionMore(index), index);
                    if (opt_overridden[static_cast<size_t>(index)]) add(Item::option_reset, optionReset(index), index);
                } else if (line.kind == PageLine::Kind::link) {
                    add(Item::page_link, link(line.index), line.index);
                }
            }
        } else {
            for (int index = 0; index < field_count; ++index) {
                if (!shown(index)) continue;
                add(fieldItem(index), input(index));
                if (browses(index)) add(browseItem(index), browse(index));
                if (index == arguments_field && chips_shown) for (int i = 0; i < static_cast<int>(chips.size()); ++i) add(Item::chip, chip(i), i);
            }
            if (general) {
                if (meta_identify) add(Item::meta_identify, metaIdentifyButton());
                if (meta_overridden) add(Item::meta_restore, metaRestoreButton());
            }
            if (artwork) {
                constexpr Item slots[7] = {Item::art_cover, Item::art_poster, Item::art_landscape, Item::art_hero, Item::art_logo, Item::art_disc, Item::art_scan};
                constexpr Item actions[3] = {Item::art_crop_cover, Item::art_crop_hero, Item::art_retry};
                for (int i = 0; i < 7; ++i) add(slots[i], artSlot(i));
                for (int i = 0; i < 3; ++i) add(actions[i], artAction(i));
            }
            const bool links_first = general || extras; // Their place on the page; elsewhere they close it.
            const auto addLinks = [&] { for (int i = 0; i < static_cast<int>(link_list.size()); ++i) add(Item::page_link, link(i), i); };
            if (links_first) addLinks();
            if (extras) {
                for (int row = 0; row < extra_count; ++row) add(Item::extra_row, row < saves ? extraAction(row) : extraRow(row), row);
                if (nfc) {
                    if (nfc_bound && !nfc_pairing) add(Item::nfc_unbind, nfcUnbindButton());
                    add(Item::nfc_bind, nfcBindButton());
                    if (nfc_bound) add(Item::nfc_suspend, nfcSuspendRow());
                }
            }
            for (const int index : options) {
                add(Item::option, option(index), index);
                if (more[static_cast<size_t>(index)]) add(Item::option_more, optionMore(index), index);
            }
            if (!links_first) addLinks();
        }
        if (variables) for (const auto& line : flow_lines) if (!line.heading) add(Item::var_card, flowLine(line), line.row);
        if (changes) {
            if (changes_paste) add(Item::changes_paste, changesPaste());
            if (changes_any) add(Item::changes_copy, changesCopy());
            for (const auto& line : flow_lines) if (!line.heading) add(Item::change_undo, changeUndo(line.row), line.row);
        }
        if (mods) {
            if (!mod_emulator) add(Item::mods_open, modsOpenButton());
            add(Item::mods_folder, modsFolderButton());
            for (int row = 0; row < mod_count; ++row) {
                if (mod_methods[static_cast<size_t>(row)]) add(Item::mod_method, modMethod(row), row);
                if (removable[static_cast<size_t>(row)]) add(Item::mod_remove, modRemove(row), row);
                if (mod_actions[static_cast<size_t>(row)]) add(Item::mod_action, modAction(row), row);
            }
        }
        if (music) for (int row = 0; row < music_count; ++row) {
            const auto use = musicUse(row);
            auto r = musicRow(row);
            r.right = use.left - 8;
            add(Item::music_row, r, row);
            add(Item::music_use, use, row);
        }
        if (poster) add(Item::identify, identify());
        if (folder_button) { add(Item::pick_folder, button(Item::pick_folder)); add(Item::pick_installer, button(Item::pick_installer)); }
        if (subpage) add(Item::page_back, button(Item::page_back));
        else if (editing) add(Item::remove, button(Item::remove));
        if (!instant) add(Item::cancel, button(Item::cancel));
        add(Item::save, button(Item::save));
        return list;
    }
    // Which row of its kind the focus is on.
    static int subOf(const State& s, Item item) {
        return item == Item::option || item == Item::option_more || item == Item::option_reset ? s.option : item == Item::extra_row ? s.extra_row : modItem(item) ? s.mod_row : item == Item::var_card ? s.var_row : item == Item::change_undo ? s.change_row :
               item == Item::music_row || item == Item::music_use ? s.music_row : item == Item::chip ? s.chip : item == Item::page_link ? s.link : 0;
    }
    std::optional<Item> hit(float x, float y) const {
        auto all = spots();
        if (flows()) { // Of the scrolling column only what shows.
            const auto view = flowView();
            std::erase_if(all, [&](const auto& spot) { return scrolls(spot.item) && !view.contains(x, y); });
        }
        // A button inside a row before the row; a row's own card anywhere on it.
        for (const auto& spot : all)
            if (spot.item != Item::option && spot.item != Item::extra_row && spot.item != Item::music_row && field(spot.item) < 0 && spot.r.contains(x, y)) return spot.item;
        for (const auto& spot : all) if (spot.r.contains(x, y)) return spot.item;
        if (mods && flowView().contains(x, y)) for (int row = 0; row < mod_count; ++row) if (mod_headers[static_cast<size_t>(row)] && modRow(row).contains(x, y)) return Item::mod_action;
        if (!lines.empty() && !flowView().contains(x, y)) return std::nullopt;
        for (int index = 0; index < field_count; ++index) if (shown(index) && fieldRow(index).contains(x, y)) return fieldItem(index);
        if (poster && posterBox().contains(x, y)) return Item::identify;
        return std::nullopt;
    }
    // The focused item's place (the focus outline springs to it in Tryb TV); none while it is not drawn.
    std::optional<settings_ui::Rect> focusRect(const State& state) const {
        if (state.dropdown.open) return dropdownRow(state.dropdown.focus);
        if (state.onLimit()) return ring(state.limit_open ? own_ring : state.ring);
        const int sub = subOf(state, state.focus);
        for (const auto& spot : spots()) if (spot.item == state.focus && spot.sub == sub) return spot.r;
        return std::nullopt;
    }
};
} // namespace custom_game_ui
