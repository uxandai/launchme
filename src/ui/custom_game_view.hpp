#pragma once
#include "settings_view.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <array>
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
namespace custom_game_ui {
// pick_file / pick_folder: a new game's two pills above the fields ("Wskaż plik", "Wskaż folder"); they
// take the file row's "Wybierz…" place.
// option: one of the options under the fields (State::options, the focused one State::option); option_more:
// its "…" (the Aurelia row's: Zarządzaj · Aurelia).
// tab_launch, tab_scripts: the tabs above the fields; before…exited: the scripts' fields, test_*: their "Testuj".
enum class Item { name, file, file_browse, arguments, directory, directory_browse, dll, wine, wine_page, platform, identify, remove, cancel, save,
                  pick_file, pick_folder, pick_installer, option, option_more,
                  tab_general, tab_artwork, tab_launch, tab_scripts, tab_mods, tab_extras,
                  before, test_before, started, test_started, exited, test_exited,
                  mods_folder, mod_method, mod_action, mod_remove,
                  nfc_bind, nfc_unbind, nfc_suspend,
                  meta_title, meta_desc, meta_dev, meta_pub, meta_release, meta_genres, meta_playtime, meta_identify, meta_restore,
                  art_cover, art_poster, art_landscape, art_hero, art_logo, art_disc, art_crop_cover, art_crop_hero, art_retry,
                  extra_row,
                  tab_music, music_current, music_forget, music_query, music_search, music_row, music_use };
// The Muzyka tab: music_current, the track the game has (listen to it), music_forget its "Usuń"; music_query, YouTube's search or a pasted
// link, music_search its "Szukaj"; music_row, a result (State::music_row: listen to it), music_use its "Użyj".
inline bool musicItem(Item item) {
    return item == Item::music_current || item == Item::music_forget || item == Item::music_query || item == Item::music_search || item == Item::music_row || item == Item::music_use;
}
// mod_method, mod_action, mod_remove: the focused mod row's (State::mod_row) method, its install/update button and "Usuń".
inline bool modItem(Item item) { return item == Item::mod_method || item == Item::mod_action || item == Item::mod_remove; }
inline bool nfcItem(Item item) { return item == Item::nfc_bind || item == Item::nfc_unbind || item == Item::nfc_suspend; }
inline bool artSlotItem(Item item) {
    return item == Item::art_cover || item == Item::art_poster || item == Item::art_landscape ||
           item == Item::art_hero || item == Item::art_logo || item == Item::art_disc;
}
inline bool artActionItem(Item item) { return item == Item::art_crop_cover || item == Item::art_crop_hero || item == Item::art_retry; }
inline bool artItem(Item item) { return artSlotItem(item) || artActionItem(item); }
inline bool tabItem(Item item) {
    return item == Item::tab_general || item == Item::tab_artwork || item == Item::tab_launch ||
           item == Item::tab_scripts || item == Item::tab_mods || item == Item::tab_extras || item == Item::tab_music;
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
enum class Tab { general, artwork, launch, scripts, mods, extras, music };
inline constexpr int max_tabs = 7;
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
// One mod's row on the Mody tab, as the launcher describes it.
enum class ModGroup { none, graphics, scaling, emulator };
struct ModRow {
    ModGroup group = ModGroup::none;
    int install_index = -1;
    bool recommended = false, next_page = false;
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
};
// An option under the launch tab's fields, a row each: a choice opens a list of its values (Left/Right step
// it), a switch flips. emulator: an emulated game's own emulator (Launcher's game_emulator.cpp);
// steam_account: the remembered account it starts from; fps_limit: per-game frame rate cap;
// aurelia: managed by Aurelia instead of the Steam client, with "…" (Zarządzaj · Aurelia);
// log, hdr, aurelia_log (Aurelia's own log): its switches.
struct Option {
    enum class Kind { display_platform, emulator, steam_account, fps_limit, gpu_profile, gpu_profile_after, aurelia, launch, log, hdr, aurelia_log, dualsense, folder, game_file, rom_file, detected_file } kind = Kind::log;
    std::wstring label;
    std::wstring value; // A choice's current value or a read-only absolute path.
    bool on = false;    // A switch's state.
    bool more = false;  // "…" at the row's end.
    bool location() const { return kind == Kind::folder || kind == Kind::game_file || kind == Kind::rom_file || kind == Kind::detected_file; }
    bool choice() const { return kind == Kind::display_platform || kind == Kind::emulator || kind == Kind::steam_account || kind == Kind::fps_limit || kind == Kind::gpu_profile ||
                                 kind == Kind::gpu_profile_after; }
};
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
    std::vector<Option> options;
    int option = 0;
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
    ModGroup mod_group = ModGroup::graphics;
    int mod_row = 0;
    std::wstring mod_folder;  // The program's folder ("" while unknown).
    std::wstring mod_target;  // "Emulator: PCSX2" for an emulated game; empty for a game.
    bool mod_busy = false;    // An install or removal runs (the note says what).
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
    bool general() const { return tabs() && general_offered && tab == Tab::general; }
    bool artwork() const { return tabs() && artwork_offered && tab == Tab::artwork; }
    bool scripts() const { return tabs() && tab == Tab::scripts; }
    bool mods() const { return tabs() && mods_offered && tab == Tab::mods; }
    bool extras() const { return tabs() && (nfc_offered || !extra_rows.empty()) && tab == Tab::extras; }
    bool music() const { return tabs() && music_offered && tab == Tab::music; }
    int musicCount() const { return music() ? std::min(static_cast<int>(music_rows.size()), music_results) : 0; }
    bool nfc() const { return extras() && nfc_offered; }
    bool instantTab() const { return artwork() || mods() || extras() || music() || (tab == Tab::launch && target == Target::other && !compat); }
    int tabOrder(std::array<Tab, max_tabs>& out) const {
        if (!tabs()) return 0;
        int n = 0;
        if (general_offered) out[static_cast<size_t>(n++)] = Tab::general;
        if (artwork_offered) out[static_cast<size_t>(n++)] = Tab::artwork;
        out[static_cast<size_t>(n++)] = Tab::launch;
        out[static_cast<size_t>(n++)] = Tab::scripts;
        if (mods_offered) out[static_cast<size_t>(n++)] = Tab::mods;
        if (nfc_offered || !extra_rows.empty()) out[static_cast<size_t>(n++)] = Tab::extras;
        if (music_offered) out[static_cast<size_t>(n++)] = Tab::music;
        return n;
    }
    int tabCount() const { std::array<Tab, max_tabs> order{}; return tabOrder(order); }
    Item tabItemOf(Tab which) const {
        switch (which) {
        case Tab::general: return Item::tab_general;
        case Tab::artwork: return Item::tab_artwork;
        case Tab::launch: return Item::tab_launch;
        case Tab::scripts: return Item::tab_scripts;
        case Tab::mods: return Item::tab_mods;
        case Tab::extras: return Item::tab_extras;
        case Tab::music: return Item::tab_music;
        }
        return Item::tab_launch;
    }
    int optionCount() const { return flags && tab == Tab::launch ? static_cast<int>(options.size()) : 0; }
    int extraCount() const { return extras() ? static_cast<int>(extra_rows.size()) : 0; }
    Dropdown dropdown;
    bool editing() const { return !id.empty(); }
    bool launchOptions() const { return target != Target::custom; }
    // The desktop window: a new game has the file row's "Wybierz" like an edited one, and "Dodaj folder jako bibliotekę" at the bottom.
    bool desktop = false;
    // Tryb TV: "Wskaż plik" / "Wskaż folder" (the launch tab's).
    bool pills() const { return target == Target::custom && !editing() && !desktop && tab == Tab::launch; }
    int modCount() const { return static_cast<int>(mod_rows.size()); }
    bool folderButton() const { return target == Target::custom && !editing() && desktop && tab == Tab::launch; }
    // The file row's "Wybierz…" (a game being edited; a new one has the pills).
    bool browses(int index) const { return index != file_field || !pills(); }
    bool posterShown() const { return target == Target::custom && !general_offered; }
    bool posterVisible() const { return posterShown() && tab == Tab::launch; }
    const std::string& gameId() const { return editing() ? id : pending_id; }
    bool emulated() const { return target == Target::custom && !fields[platform_field].empty(); }
    bool shows(int index) const {
        if (metaField(index)) return general();
        if (index == music_query_field) return music();
        if (scriptField(index)) return scripts();
        if (tab != Tab::launch) return false;
        if (index == name_field && general_offered) return false; // Edited game's title lives on Ogólne.
        if (index == dll_field || index == wine_field) return compat;
        if (index == platform_field) return emulated();
        if (index == directory_field && emulated()) return false;
        if (target == Target::other) return false;
        return target == Target::custom || (target == Target::drm_free ? index != name_field : index == arguments_field);
    }
    unsigned hidden() const { // Bit per field the panel leaves out.
        unsigned mask = 0;
        for (int index = 0; index < field_count; ++index) if (!shows(index)) mask |= 1u << index;
        return mask;
    }
};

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
                     music_rows_row = field_count + 8;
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
    case Item::art_cover: case Item::art_poster: case Item::art_landscape: case Item::art_hero: case Item::art_logo: case Item::art_disc:
    case Item::art_crop_cover: case Item::art_crop_hero: case Item::art_retry: return art_row;
    case Item::extra_row: return extras_row;
    case Item::identify: return identify_row;
    case Item::tab_general: case Item::tab_artwork: case Item::tab_launch: case Item::tab_scripts: case Item::tab_mods: case Item::tab_extras:
    case Item::tab_music: return tabs_row;
    case Item::mods_folder: case Item::mod_method: case Item::mod_action: case Item::mod_remove: return mods_row;
    case Item::nfc_bind: case Item::nfc_unbind: case Item::nfc_suspend: return nfc_row;
    default: return buttons_row;
    }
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

// Grafika's slots, three in a row: each is as wide as its kind of picture asks (Kwadrat 1:1, Plakat 2:3, Kafel poziomy
// 460:215, Tło 96:31, Logo 2:1, Płyta 1:1), what is left of the row is shared. `label`: the strip under the picture.
inline settings_ui::Rect artSlotRect(int which, float left, float top, float width, float height, float gap, float pad, float label) {
    constexpr float ratios[6] = {1.0f, 2.0f / 3.0f, 460.0f / 215.0f, 96.0f / 31.0f, 2.0f, 1.0f};
    const int row = which / 3;
    const float* row_ratios = ratios + row * 3;
    const float sum = row_ratios[0] + row_ratios[1] + row_ratios[2], room = width - 2 * gap - 6 * pad;
    const float picture = std::min(height - pad - label, room / sum), spare = (room - picture * sum) / 3;
    const auto wide = [&](int column) { return 2 * pad + picture * row_ratios[column] + spare; };
    for (int column = 0; column < which % 3; ++column) left += wide(column) + gap;
    top += static_cast<float>(row) * (height + gap);
    return {left, top, left + wide(which % 3), top + height};
}

// Tryb TV's panel, laid out as Settings: the title with what starts the game under it, the tabs, then a
// card per row over the width (a field with its label, an option, the folder or a mod), the buttons at
// the bottom. A user-added game keeps its poster in a column on the right.
struct Layout {
    float width, height;
    unsigned hidden = 0;   // State::hidden(): left-out fields; the others close up.
    bool poster = false;   // State::posterVisible(): the poster column on the right.
    bool pills = false;    // State::pills(): "Wskaż plik" / "Wskaż folder", the first row.
    bool tabs = false;     // State::tabs(): "Uruchamianie" / "Skrypty" / "Mody" / "NFC" above the rows.
    int tab_count = 0;
    std::array<Tab, max_tabs> tab_order{Tab::general, Tab::artwork, Tab::launch, Tab::scripts, Tab::mods, Tab::extras, Tab::music};
    bool general = false;
    bool meta_identify = false, meta_overridden = false;
    bool artwork = false;
    bool mods = false;     // State::mods(): the Mody tab is shown.
    bool extras = false;   // State::extras(): the Zapisy i skróty tab is shown.
    int extra_count = 0;
    bool nfc = false;      // State::nfc(): the NFC rows inside Zapisy i skróty are shown.
    bool nfc_bound = false, nfc_pairing = false;
    bool music = false;    // State::music(): the Muzyka tab is shown.
    int music_count = 0;
    bool music_has = false, music_forget = false;
    bool instant = false;
    int mod_count = 0;
    std::vector<bool> mod_headers, mod_methods;
    int option_count = 0;
    std::vector<bool> removable, more; // Per mod row: its "Usuń"; per option: its "…".
    int rows = 0;          // The tallest tab's rows: the panel keeps its size across the tabs.
    float step = 76;       // A row and the gap under it, smaller when the tallest tab would not fit.
    Dropdown dropdown;
    static constexpr float pad = 40, gap = 10, row_gap = 10, tabs_top = 128, nav_width = 248, nav_gap = 28, nav_row_h = 56, nav_row_gap = 8,
                           poster_width = 200, poster_gap = 24, button_width = 170, label_width = 320, tabbed_label_width = 250, value_width = 360,
                           method_width = 260, remove_width = 110, more_width = 46, bottom_space = 120, hints_space = 60, drop_row = 50;
    static constexpr int drop_visible = 7;
    static int rowsOf(const State& s) {
        if (s.artwork()) return 6;
        if (s.mods()) return 1 + s.modCount();
        if (s.extras()) return s.extraCount() + (s.nfc() ? 2 : 0);
        if (s.music()) return 2 + music_results;
        int count = s.pills() ? 1 : 0;
        for (int index = 0; index < field_count; ++index) count += s.shows(index);
        if (s.general() && (s.meta_identify_offered || s.meta_overridden)) ++count;
        return count + s.optionCount();
    }
    static Layout of(const State& state, float width, float height) {
        Layout layout{width, height, state.hidden(), state.posterVisible(), state.pills(), state.tabs()};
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
        layout.instant = state.instantTab();
        layout.mod_count = state.modCount();
        layout.option_count = state.optionCount();
        for (const auto& row : state.mod_rows) {
            layout.removable.push_back(row.removable);
            layout.mod_headers.push_back(row.group != ModGroup::none);
            layout.mod_methods.push_back(row.methods);
        }
        for (const auto& option : state.options) layout.more.push_back(option.more);
        layout.dropdown = state.dropdown;
        layout.rows = rowsOf(state);
        if (layout.tabs)
            for (int i = 0; i < layout.tab_count; ++i) {
                auto other = state;
                other.tab = layout.tab_order[static_cast<size_t>(i)];
                layout.rows = std::max(layout.rows, rowsOf(other));
            }
        const float room = height - 20 - hints_space - layout.bodyOffset() - bottom_space;
        if (layout.rows > 0) layout.step = std::clamp((room + row_gap) / static_cast<float>(layout.rows), 54.0f, 76.0f);
        return layout;
    }
    float bodyOffset() const { return tabs_top; }
    float rowHeight() const { return step - row_gap; }
    float bodyHeight() const {
        const float own = rows > 0 ? static_cast<float>(rows) * step - row_gap : 0.0f;
        const float nav_h = tabs && tab_count > 0 ? static_cast<float>(tab_count) * (nav_row_h + nav_row_gap) - nav_row_gap : 0.0f;
        return std::max(std::max(own, nav_h), poster ? poster_width * 1.5f + 16 + 52 : 0.0f);
    }
    settings_ui::Rect panel() const {
        const float w = std::min(tabs ? 1340.0f : 1240.0f, width - 100), h = std::min(height - 20 - hints_space, bodyOffset() + bodyHeight() + bottom_space);
        const float top = std::min((height - h) * 0.5f, height - hints_space - h); // The hints lie under it, never over its buttons.
        return {(width - w) * 0.5f, top, (width + w) * 0.5f, top + h};
    }
    bool shown(int index) const { return !(hidden & (1u << index)); }
    bool browses(int index) const { return browseRow(index) && (index != file_field || !pills); }
    int slot(int index) const { // A field's row among the shown ones (after the pills).
        if (music && index == music_query_field) return 1; // Under the game's track.
        int result = pills ? 1 : 0;
        for (int i = 0; i < index; ++i) result += shown(i);
        return result;
    }
    float bodyTop() const { return panel().top + bodyOffset(); }
    float bodyLeft() const { return panel().left + pad + (tabs ? nav_width + nav_gap : 0.0f); }
    float rowsRight() const { return panel().right - pad - (poster ? poster_width + poster_gap : 0.0f); }
    float activeLabelWidth() const { return tabs ? tabbed_label_width : label_width; }
    // Small square cover beside the game title in the header (when tabbed).
    settings_ui::Rect headerCover() const {
        const auto p = panel();
        return {p.left + pad, p.top + 32, p.left + pad + 56, p.top + 88};
    }
    // Row `index` of the shown tab: its card.
    settings_ui::Rect card(int index) const {
        const float top = bodyTop() + static_cast<float>(index) * step;
        return {bodyLeft(), top, rowsRight(), top + rowHeight()};
    }
    // A control inside a card, `right` from its end: as high as fits, centred.
    settings_ui::Rect control(settings_ui::Rect row, float right, float w) const {
        const float h = std::min(46.0f, row.bottom - row.top - 16), y = (row.top + row.bottom - h) * 0.5f;
        return {row.right - 12 - right - w, y, row.right - 12 - right, y + h};
    }
    // Left vertical sidebar tabs (matching TV Settings).
    settings_ui::Rect tab(int which) const {
        const auto p = panel();
        const float top = bodyTop() + static_cast<float>(which) * (nav_row_h + nav_row_gap);
        return {p.left + pad, top, p.left + pad + nav_width, top + nav_row_h};
    }
    // The pills side by side in the first row: 0 "Wskaż plik", 1 "Wskaż folder", 2 "Uruchom instalator".
    settings_ui::Rect pill(int which) const {
        const auto row = card(0); const float w = (row.right - row.left - gap * 2.0f) / 3.0f, left = row.left + static_cast<float>(which) * (w + gap);
        return {left, row.top, left + w, row.bottom};
    }
    // A field's card, its label on the left, the field and its button ("Wybierz…", "Testuj") on the right.
    settings_ui::Rect fieldRow(int index) const { return card(slot(index)); }
    settings_ui::Rect label(int index) const { const auto row = fieldRow(index); return {row.left + 20, row.top, row.left + activeLabelWidth(), row.bottom}; }
    settings_ui::Rect input(int index) const {
        const auto row = fieldRow(index);
        const auto r = control(row, browses(index) ? button_width + gap : 0.0f, 0);
        return {row.left + activeLabelWidth() + 12, r.top, r.right, r.bottom};
    }
    settings_ui::Rect browse(int index) const { return control(fieldRow(index), 0, button_width); }
    // An option's card; a choice's value (it opens the list) and the "…" at its end.
    settings_ui::Rect option(int index) const {
        if (index < 0 || index >= option_count) return {};
        return card(slot(field_count) + index);
    }
    settings_ui::Rect optionMore(int index) const { return control(option(index), 0, more_width); }
    settings_ui::Rect optionValue(int index) const { return control(option(index), 0, value_width); }
    int optionAt(float x, float y) const {
        for (int index = 0; index < option_count; ++index) if (option(index).contains(x, y)) return index;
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
    settings_ui::Rect error() const { const auto p = panel(); return {bodyLeft(), p.bottom - 32 - 52 - 38, p.right - pad, p.bottom - 32 - 52 - 8}; }
    // The Mody tab: the folder's card (its path and "Zmień…"), then a card per mod: its name and state on
    // the left; its method (a list), "Usuń" for Launchme's own, and install at the row's end.
    settings_ui::Rect modsFolderRow() const { return card(0); }
    settings_ui::Rect modsFolderButton() const { return control(card(0), 0, button_width); }
    settings_ui::Rect modRow(int row) const { return card(1 + row); }
    settings_ui::Rect modAction(int row) const { return control(modRow(row), 0, button_width); }
    settings_ui::Rect modRemove(int row) const { return control(modRow(row), button_width + gap, remove_width); }
    settings_ui::Rect modMethod(int row) const { return control(modRow(row), remove_width + button_width + 2 * gap, method_width); }
    settings_ui::Rect modName(int row) const { const auto r = modRow(row); return {r.left + 24, r.top, modMethod(row).left - gap, r.bottom}; }
    int modAt(float x, float y) const {
        if (!mods) return -1;
        for (int row = 0; row < mod_count; ++row) if (modRow(row).contains(x, y)) return row;
        return -1;
    }
    // Ogólne: "Zidentyfikuj grę…" and "Przywróć automatyczne" under the metadata fields.
    settings_ui::Rect metaActionsRow() const { return card(slot(field_count)); }
    settings_ui::Rect metaIdentifyButton() const {
        const auto r = metaActionsRow();
        return {r.left, r.top + 6, r.left + 260, r.bottom - 6};
    }
    settings_ui::Rect metaRestoreButton() const {
        const auto r = metaActionsRow();
        const float left = meta_identify ? r.left + 276 : r.left;
        return {left, r.top + 6, left + 280, r.bottom - 6};
    }
    // Grafika: 6 artwork preview slots in a 3×2 grid (Kwadrat, Plakat, Kafel poziomy / Tło, Logo, Płyta) + 3 action buttons underneath.
    settings_ui::Rect artSlot(int which) const {
        constexpr float gap = 14.0f;
        const float h = std::clamp((bodyHeight() - 52.0f - 18.0f - gap) * 0.5f, 128.0f, 230.0f);
        return artSlotRect(which, bodyLeft(), bodyTop(), rowsRight() - bodyLeft(), h, gap, 10, 42);
    }
    settings_ui::Rect artAction(int which) const {
        const float left0 = bodyLeft();
        const float total = rowsRight() - left0;
        const float w = (total - 2 * 14.0f) / 3.0f;
        const float left = left0 + static_cast<float>(which) * (w + 14.0f);
        const float top = artSlot(3).bottom + 18.0f;
        return {left, top, left + w, top + 52.0f};
    }
    // Zapisy i skróty: extra_rows (Ludusavi, Aurelia Cloud, Shortcuts) followed by compact NFC rows.
    settings_ui::Rect extraRow(int index) const { return card(index); }
    settings_ui::Rect extraAction(int index) const { return control(extraRow(index), 0, button_width + 30); }
    int extraAt(float x, float y) const {
        if (!extras) return -1;
        for (int row = 0; row < extra_count; ++row) if (extraRow(row).contains(x, y)) return row;
        return -1;
    }
    // The NFC rows at the bottom of Zapisy i skróty (compact: reader + bound card in one card, suspend below).
    settings_ui::Rect nfcCardRow() const { return card(extra_count); }
    settings_ui::Rect nfcBindButton() const { return control(nfcCardRow(), 0, button_width); }
    settings_ui::Rect nfcUnbindButton() const { return control(nfcCardRow(), button_width + gap, remove_width); }
    settings_ui::Rect nfcSuspendRow() const { return card(extra_count + 1); }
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
    int tabIndex(Tab which) const {
        for (int i = 0; i < tab_count; ++i) if (tab_order[static_cast<size_t>(i)] == which) return i;
        return -1;
    }
    settings_ui::Rect button(Item item) const {
        const auto p = panel(); const float bottom = p.bottom - 32, top = bottom - 52;
        if (item == Item::remove) return {bodyLeft(), top, bodyLeft() + button_width + 70, bottom}; // "Usuń z biblioteki" is longer.
        const float right = item == Item::save ? p.right - pad : p.right - pad - button_width - gap;
        return {right - button_width, top, right, bottom};
    }
    // The list a choice or a method opens: under its control (above when it would not fit), as wide as it.
    settings_ui::Rect dropdownAnchor() const { return dropdown.owner == Item::mod_method ? modMethod(dropdown.index) : optionValue(dropdown.index); }
    int dropdownFirst() const {
        const int count = static_cast<int>(dropdown.items.size());
        return std::clamp(dropdown.focus - drop_visible / 2, 0, std::max(0, count - drop_visible));
    }
    settings_ui::Rect dropdownBox() const {
        const auto anchor = dropdownAnchor();
        const int shown = std::min(drop_visible, static_cast<int>(dropdown.items.size()));
        const float h = static_cast<float>(shown) * drop_row + 12, w = std::max(anchor.right - anchor.left, 360.0f);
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
    std::optional<Item> hit(float x, float y, bool editing) const {
        if (tabs)
            for (int which = 0; which < tab_count; ++which)
                if (tab(which).contains(x, y)) {
                    const auto t = tab_order[static_cast<size_t>(which)];
                    return t == Tab::general ? Item::tab_general : t == Tab::artwork ? Item::tab_artwork :
                           t == Tab::extras ? Item::tab_extras : t == Tab::mods ? Item::tab_mods : t == Tab::music ? Item::tab_music :
                           t == Tab::scripts ? Item::tab_scripts : Item::tab_launch;
                }
        if (artwork) {
            constexpr Item slots[6] = {Item::art_cover, Item::art_poster, Item::art_landscape, Item::art_hero, Item::art_logo, Item::art_disc};
            for (int i = 0; i < 6; ++i) if (artSlot(i).contains(x, y)) return slots[i];
            constexpr Item actions[3] = {Item::art_crop_cover, Item::art_crop_hero, Item::art_retry};
            for (int i = 0; i < 3; ++i) if (artAction(i).contains(x, y)) return actions[i];
        }
        if (mods) {
            if (modsFolderButton().contains(x, y)) return Item::mods_folder;
            for (int row = 0; row < mod_count; ++row) {
                if (mod_headers[row] && modRow(row).contains(x, y)) return Item::mod_action;
                if (mod_methods[row] && modMethod(row).contains(x, y)) return Item::mod_method;
                if (modAction(row).contains(x, y)) return Item::mod_action;
                if (row < static_cast<int>(removable.size()) && removable[static_cast<size_t>(row)] && modRemove(row).contains(x, y)) return Item::mod_remove;
            }
        }
        if (extras) {
            if (extraAt(x, y) >= 0) return Item::extra_row;
            if (nfc) {
                if (nfcBindButton().contains(x, y)) return Item::nfc_bind;
                if (nfc_bound && !nfc_pairing && nfcUnbindButton().contains(x, y)) return Item::nfc_unbind;
                if (nfcSuspendRow().contains(x, y)) return Item::nfc_suspend;
            }
        }
        if (music) {
            if (music_has && musicPlay().contains(x, y)) return Item::music_current;
            if (music_forget && musicForget().contains(x, y)) return Item::music_forget;
            if (const int row = musicAt(x, y); row >= 0) return musicUse(row).contains(x, y) ? Item::music_use : Item::music_row;
        }
        if (pills) {
            if (pill(0).contains(x, y)) return Item::pick_file;
            if (pill(1).contains(x, y)) return Item::pick_folder;
            if (pill(2).contains(x, y)) return Item::pick_installer;
        }
        for (int index = 0; index < field_count; ++index)
            if (shown(index) && browses(index) && browse(index).contains(x, y)) return browseItem(index);
        for (int index = 0; index < field_count; ++index)
            if (shown(index) && fieldRow(index).contains(x, y)) return fieldItem(index);
        if (general) {
            if (meta_identify && metaIdentifyButton().contains(x, y)) return Item::meta_identify;
            if (meta_overridden && metaRestoreButton().contains(x, y)) return Item::meta_restore;
        }
        if (const int index = optionAt(x, y); index >= 0)
            return index < static_cast<int>(more.size()) && more[static_cast<size_t>(index)] && optionMore(index).contains(x, y) ? Item::option_more : Item::option;
        if (poster && (identify().contains(x, y) || posterBox().contains(x, y))) return Item::identify;
        for (const auto item : {Item::remove, Item::cancel, Item::save})
            if ((item != Item::remove || editing) && (item != Item::cancel || !instant) && button(item).contains(x, y)) return item;
        return std::nullopt;
    }
    // The focused item's place (the focus outline springs to it in Tryb TV); none while it is not drawn.
    std::optional<settings_ui::Rect> focusRect(const State& state) const {
        if (state.dropdown.open) return dropdownRow(state.dropdown.focus);
        switch (state.focus) {
        case Item::tab_general: if (const int i = tabIndex(Tab::general); i >= 0) return tab(i); return std::nullopt;
        case Item::tab_artwork: if (const int i = tabIndex(Tab::artwork); i >= 0) return tab(i); return std::nullopt;
        case Item::tab_launch: if (const int i = tabIndex(Tab::launch); i >= 0) return tab(i); return std::nullopt;
        case Item::tab_scripts: if (const int i = tabIndex(Tab::scripts); i >= 0) return tab(i); return std::nullopt;
        case Item::tab_mods: if (const int i = tabIndex(Tab::mods); i >= 0) return tab(i); return std::nullopt;
        case Item::tab_extras: if (const int i = tabIndex(Tab::extras); i >= 0) return tab(i); return std::nullopt;
        case Item::tab_music: if (const int i = tabIndex(Tab::music); i >= 0) return tab(i); return std::nullopt;
        case Item::music_current: if (music && music_has) return musicPlay(); return std::nullopt;
        case Item::music_forget: if (music && music_forget) return musicForget(); return std::nullopt;
        case Item::music_row: if (music && state.music_row < music_count) return musicRow(state.music_row); return std::nullopt;
        case Item::music_use: if (music && state.music_row < music_count) return musicUse(state.music_row); return std::nullopt;
        case Item::pick_file: if (pills) return pill(0); return std::nullopt;
        case Item::pick_folder: if (pills) return pill(1); return std::nullopt;
        case Item::pick_installer: if (pills) return pill(2); return std::nullopt;
        case Item::identify: if (poster) return identify(); return std::nullopt;
        case Item::meta_identify: if (general && meta_identify) return metaIdentifyButton(); return std::nullopt;
        case Item::meta_restore: if (general && meta_overridden) return metaRestoreButton(); return std::nullopt;
        case Item::art_cover: if (artwork) return artSlot(0); return std::nullopt;
        case Item::art_poster: if (artwork) return artSlot(1); return std::nullopt;
        case Item::art_landscape: if (artwork) return artSlot(2); return std::nullopt;
        case Item::art_hero: if (artwork) return artSlot(3); return std::nullopt;
        case Item::art_logo: if (artwork) return artSlot(4); return std::nullopt;
        case Item::art_disc: if (artwork) return artSlot(5); return std::nullopt;
        case Item::art_crop_cover: if (artwork) return artAction(0); return std::nullopt;
        case Item::art_crop_hero: if (artwork) return artAction(1); return std::nullopt;
        case Item::art_retry: if (artwork) return artAction(2); return std::nullopt;
        case Item::extra_row: if (extras && state.extra_row < extra_count) return extraRow(state.extra_row); return std::nullopt;
        case Item::option: if (state.option < option_count) return option(state.option); return std::nullopt;
        case Item::option_more: if (state.option < option_count) return optionMore(state.option); return std::nullopt;
        case Item::mods_folder: if (mods) return modsFolderButton(); return std::nullopt;
        case Item::mod_method: if (mods) return modMethod(state.mod_row); return std::nullopt;
        case Item::mod_action: if (mods) return modAction(state.mod_row); return std::nullopt;
        case Item::mod_remove: if (mods) return modRemove(state.mod_row); return std::nullopt;
        case Item::nfc_bind: if (nfc) return nfcBindButton(); return std::nullopt;
        case Item::nfc_unbind: if (nfc && nfc_bound && !nfc_pairing) return nfcUnbindButton(); return std::nullopt;
        case Item::nfc_suspend: if (nfc) return nfcSuspendRow(); return std::nullopt;
        case Item::remove: case Item::cancel: case Item::save: return button(state.focus);
        case Item::file_browse: case Item::directory_browse: case Item::wine_page:
        case Item::test_before: case Item::test_started: case Item::test_exited: case Item::music_search: {
            const int index = row(state.focus);
            if (shown(index) && browses(index)) return browse(index);
            return std::nullopt;
        }
        default: {
            const int index = field(state.focus);
            if (index >= 0 && shown(index)) return input(index);
            return std::nullopt;
        }
        }
    }
};
} // namespace custom_game_ui
