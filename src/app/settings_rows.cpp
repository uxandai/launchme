// Settings row definitions and presentation; interaction and persistence live in settings.cpp.
// Settings 2.0: every category is split into titled sections (Row::section on a section's first row).
#include "../model/counts.hpp"
#include "launcher.hpp"
#include "../platform/etw_access.hpp"
#include "../platform/flac.hpp"
#include "../platform/music_themes.hpp"
#include "../platform/sound_cues.hpp"
#include "../platform/sound_packs.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../store/game_music.hpp"
#include "../library/description_translation.hpp"
#include "../library/screenscraper_config.hpp"
#include "../library/search.hpp"
#include "../artwork/artwork_sources.hpp"
#include <algorithm>
#include <cmath>

using namespace settings_ui;
namespace {
std::wstring percent(float value) { return std::to_wstring(static_cast<int>(std::round(value * 100))) + L"%"; }
// An excluded game's store, from its key ("steam:620", "drmfree:…", "shortcut:…" an emulated or Steam shortcut).
std::wstring excludedSourceName(std::string_view key) {
    const auto slug = key.substr(0, key.find(':'));
    if (slug == "shortcut") return tr(L"Emulacja lub skrót Steam");
    for (const auto source : {GameSource::steam, GameSource::gog, GameSource::epic, GameSource::battlenet, GameSource::ea, GameSource::ubisoft,
                              GameSource::amazon, GameSource::itch, GameSource::xbox, GameSource::multimc, GameSource::gacha, GameSource::drmfree})
        if (slug == sourceSlug(source)) return sourceName(source);
    return {};
}
}

// Which page of Settings the rows describe: a rebuild of the same page keeps the focused row by
// its identity, so rows appearing or disappearing above it never move the focus.
std::string Launcher::settingsPage() const {
    const auto& state = settings_state_;
    std::string page = std::to_string(state.category);
    for (const auto& frame : state.pages)
        page += '|' + std::to_string(static_cast<int>(frame.page)) + ':' + frame.key + ':' + std::to_string(frame.value);
    if (desktopSettingsSearchActive()) page += "|search";
    return page;
}

// The title of the open page (its tile's or plugin's name); empty on a category's own list.
std::wstring Launcher::settingsPageTitle() const { return settingsPageTitle(settings_state_.top()); }

// The way back under the heading: the page this one opened from (Emulacja under a system's page);
// empty on a category's first page (the category's name).
std::wstring Launcher::settingsParentTitle() const {
    const auto& pages = settings_state_.pages;
    return pages.size() >= 2 ? settingsPageTitle(&pages[pages.size() - 2]) : std::wstring{};
}

std::wstring Launcher::settingsPageTitle(const settings_ui::PageFrame* frame) const {
    if (!frame) return {};
    switch (frame->page) {
    case Page::plugin: if (const auto* plugin = plugins_.find(frame->key)) return plugin->manifest.name.localized(); return {};
    case Page::platform: {
        const auto source = static_cast<GameSource>(frame->value);
        return source != GameSource::drmfree ? std::wstring(sourceName(source)) : std::wstring(tr(L"Katalog DRM-free"));
    }
    case Page::drm_games: return tr(L"Znalezione gry");
    case Page::screenscraper: return L"ScreenScraper";
    case Page::custom_games: return tr(L"Gry dodane ręcznie");
    case Page::hidden_studios: return tr(L"Ukryci wydawcy i developerzy");
    case Page::excluded_games: return tr(L"Wykluczone gry");
    case Page::tile_visibility: return tr(L"Widoczność platform i kolekcji");
    case Page::tile_places: return tileTitle(frame->key);
    case Page::tile_members: return tr(L"Logo z gry");
    case Page::home_rows: return tr(L"Ekran główny i kolekcje");
    case Page::home_row: return homeRowTitle(frame->key);
    case Page::library_visibility: return tr(L"Widoczność gier");
    case Page::library_views: return tr(L"Widoki bibliotek");
    case Page::default_grid: {
        const wchar_t* group = frame->key == "pc" ? trKey(L"Platformy PC") :
                               frame->key == "console" ? trKey(L"Emulatory i konsole") :
                               frame->key == "collection" ? trKey(L"Kolekcje") :
                               frame->key == "studio" ? trKey(L"Wydawcy i developerzy") :
                               frame->key == "all" ? trKey(L"Wszystkie gry") : nullptr;
        return group ? std::wstring(tr(L"Układ siatki: ")) + tr(group) : std::wstring(tr(L"Układ siatki"));
    }
#ifdef __APPLE__
    case Page::launching: return tr(L"Uruchamianie");
#else
    case Page::launching: return tr(L"Uruchamianie i mody");
#endif
    case Page::outside_shortcuts: return tr(L"Skróty poza Launchme");
    case Page::layout_options: return tr(L"Opcje układu: ") + std::wstring(tr(home_layouts[std::min(static_cast<size_t>(settings_.home_layout), home_layouts.size() - 1)]));
    case Page::cover_focus: return tr(L"Zaznaczona okładka");
    case Page::backdrop: return tr(L"Tło i szkło");
    case Page::settings_search: return tr(L"Szukaj w ustawieniach");
    case Page::appearance_all: return tr(L"Wszystkie opcje wyglądu");
    case Page::videos: return tr(L"Filmy w tle");
    case Page::screenshots: return tr(L"Zrzuty ekranu");
    case Page::game_music: return tr(L"Muzyka z gier");
    case Page::soundtracks: return tr(L"Odtwarzacz soundtracków");
    case Page::system_updates: return tr(L"Aktualizacje");
    case Page::system_window: return tr(L"Uruchamianie i okno");
    case Page::system_notifications: return tr(L"Powiadomienia i osiągnięcia");
    case Page::system_remote: return tr(L"Dostęp zdalny");
    case Page::system_features: return tr(L"Integracje");
    case Page::system_help: return tr(L"Pomoc i informacje");
    case Page::interface_keys: return tr(L"Nawigacja i skróty");
    case Page::interface_details: return tr(L"Szczegóły gry");
    case Page::performance: return tr(L"Wydajność");
    case Page::phone: return tr(L"Telefon");
    case Page::achievements: return tr(L"Osiągnięcia");
    case Page::sunshine: return L"Sunshine / Apollo";
    case Page::romm: return tr(L"Serwer RomM");
    case Page::service_keys: return tr(L"Klucze usług");
    case Page::sounds: return tr(L"Dźwięki interfejsu");
    case Page::sound_themes: return tr(L"Motywy AudioLoadera");
    case Page::screensaver: return tr(L"Wygaszacz ekranu");
    case Page::fps_limiter: return tr(L"FPS i limiter");
    case Page::dualsense: return L"DualSense";
    case Page::transfer: return tr(L"Kopia i przenoszenie");
    case Page::transfer_import: return tr(L"Wczytaj kopię");
    case Page::playnite: return tr(L"Import z Playnite");
    case Page::saves_list: return tr(L"Gry i ich kopie");
    case Page::save_game: {
        if (const auto* game = saveGame(frame->key)) return game->name;
        const auto title = saves_.titles.find(frame->key);
        return title != saves_.titles.end() ? title->second : std::wstring(tr(L"Zapisy"));
    }
    case Page::save_emulators: return tr(L"Emulatory");
    case Page::save_ludusavi_title: return tr(L"Nazwa w Ludusavi");
    case Page::save_emulator: {
        const auto id = text_encoding::wideLenient(frame->key);
        for (const auto& emulator : saves_.found) if (emulator.id == id) return emulator.name;
        return id;
    }
    case Page::storage: return tr(L"Pamięć masowa");
    case Page::profile: {
        const auto* person = profiles_.store.find(frame->key);
        return person ? profileName(*person) : std::wstring(tr(L"Profil"));
    }
    case Page::profile_collections: return tr(L"Kolekcje dziecka");
    case Page::profile_time: return tr(L"Czas gry");
    case Page::storage_games:
        return frame->key.empty() ? std::wstring(tr(L"Wszystkie zainstalowane gry"))
                                  : std::wstring(tr(L"Dysk: ")) + text_encoding::wideLenient(frame->key);
    case Page::companion_model: return tr(L"Model AI");
    case Page::companion_voice: return tr(L"Głos (ElevenLabs)");
    case Page::companion_remote: return tr(L"Dostęp z telefonu");
    case Page::compat: return tr(L"Proton i Wine");
    case Page::compat_source: {
#ifndef _WIN32
        if (const auto* source = compat_tools::findSource(frame->key)) return source->name;
#endif
        return tr(L"Pobierz");
    }
    case Page::prefixes: return tr(L"Prefiksy");
    case Page::compat_stores: return tr(L"Sklepy i launchery");
    case Page::game_shortcuts: return tr(L"Skróty: ") + shortcuts_game_.name;
    case Page::artwork_sources: return tr(L"Źródła grafik");
    case Page::emulation: return tr(L"Emulacja");
    case Page::drm_roots: return tr(L"Katalogi");
    case Page::emulation_system: return tr(L"Emulacja: ") + emulationSystemTitle(text_encoding::wideLenient(frame->key));
    case Page::prefix: {
#ifndef _WIN32
        const auto path = std::filesystem::path(text_encoding::wideLenient(frame->key)).lexically_normal();
        for (const auto& entry : compat_.prefixes) if (entry.path == path) return compatPrefixName(entry);
        return path.filename().wstring();
#else
        return tr(L"Prefiks");
#endif
    }
    case Page::steam_game:
#ifndef _WIN32
        return L"Proton · Steam: " + steam_game_.game.name;
#else
        return {};
#endif
    case Page::launch_options:
#ifndef _WIN32
        if (!frame->key.empty()) return std::wstring(tr(L"Proton / Wine")) + L": " + compat_.game.name;
#endif
        return tr(L"Domyślne opcje uruchamiania");
    }
    return {};
}

void Launcher::buildSettingsRows() {
    closed_categories = profileClosedCategories();
    settings_state_.icons_top = settings_.settings_icons_top && !desktop_mode_; // The desktop window has its own list of them.
    if (!categoryOpen(settings_state_.category)) settings_state_.selectCategory(static_cast<int>(settings_ui::Category::profiles));
    if (settings_state_.pages.empty()) settings_page_exits_ = false; // Left for a category: Back is Settings' own again.
    // Rows of one kind (DRM-free folders and games, collections) are told apart by their key.
    std::optional<RowRef> selected_row;
    const auto page = settingsPage();
    if (page == settings_rows_page_ && !settings_rows_.empty() && settings_state_.row() < static_cast<int>(settings_rows_.size()))
        selected_row = RowRef::of(settings_rows_[settings_state_.row()]);
    // Back from a page: the row it was opened from, wherever it is now.
    bool reopened = false;
    if (!selected_row && settings_state_.reopen) { selected_row = std::move(settings_state_.reopen); reopened = true; }
    settings_state_.reopen.reset();
    settings_rows_page_ = page;
    settings_rows_.clear();
    // The next row pushed starts a section with this heading (Row::section, Layout::sections).
    std::wstring next_section;
    const auto section = [&](const wchar_t* title) { next_section = title; };
    const auto add = [&](Row row) {
        if (!next_section.empty()) { row.section = std::move(next_section); next_section.clear(); }
        settings_rows_.push_back(std::move(row));
    };
    const auto choiceRow = [&](Id id, const wchar_t* title, const wchar_t* description, const auto& names, int current) {
        Row row{id, Control::choice, title, description};
        for (const auto* name : names) row.choices.push_back({tr(name)});
        row.choice = std::clamp(current, 0, static_cast<int>(row.choices.size()) - 1);
        row.value = row.choices[row.choice].label;
        add(std::move(row));
    };
    // A tile opening a page of related settings: what is on it, and a short summary on the right.
    const auto pageRow = [&](Page target, const wchar_t* title, std::wstring description, std::wstring value) {
        Row row{Id::page, Control::page, title, std::move(description), std::move(value)};
        row.page = target;
        row.key = std::to_string(static_cast<int>(target));
        add(std::move(row));
    };
    const auto gridOptions = [&](const std::string& kind) {
        library_view::Options options;
        if (const auto it = settings_.default_grids.find(kind); it != settings_.default_grids.end()) {
            library_view::setGridArt(options, it->second.art);
            options.grid_columns = it->second.columns;
        }
        return options;
    };
    const wchar_t* gridShapes[] = {tr(L"Kwadratowe"), tr(L"Pionowe plakaty"), tr(L"Poziome")};
    const auto viewRows = [&] {
        // Default view per library kind, grouped into clear sections. When some libraries of a kind
        // have custom overrides, the value shows "Mieszany" and an indented reset row appears under it.
        const auto viewSection = [&](const wchar_t* heading, Id id, const wchar_t* description, int saved, const char* kind) {
            section(heading);
            Row row{id, Control::choice, tr(L"Domyślny widok"), description};
            for (const auto view : library_view::default_views) row.choices.push_back({library_view::label(view)});
            row.choice = library_view::defaultViewChoice(library_view::viewFromPersisted(std::clamp(saved, 0, library_view::persisted_view_count - 1)));
            const int own = libraryViewOverrides(kind);
            if (own > 0) {
                row.value = tr(L"Mieszany");
                row.description = tr(L"Domyślny: ") + row.choices[row.choice].label + L" · " + tr(L"Z własnym widokiem: ") + std::to_wstring(own);
                row.reset = std::string("views:") + kind;
            } else {
                row.value = row.choices[row.choice].label;
            }
            add(std::move(row));
            if (own > 0) {
                Row reset{Id::default_view_reset, Control::action, tr(L"Przywróć domyślny widok"),
                          tr(L"Ujednolica wszystkie biblioteki w tej grupie (usuwa własne widoki: ") + std::to_wstring(own) + L").",
                          tr(L"Przywróć")};
                reset.key = kind;
                reset.indent = 1;
                add(std::move(reset));
            }
            if (library_view::viewFromPersisted(saved) == library_view::View::grid) {
                const auto options = gridOptions(kind);
                const auto columns = options.grid_columns ? std::to_wstring(options.grid_columns) : std::wstring(tr(L"Automatycznie"));
                Row detail{Id::default_grid_options, Control::page, tr(L"Układ siatki"), tr(L"Kształt okładek i liczba kolumn."),
                           std::wstring(gridShapes[library_view::gridArt(options)]) + L" · " + columns};
                detail.page = Page::default_grid;
                detail.key = kind;
                detail.indent = 1;
                add(std::move(detail));
            }
        };
        viewSection(tr(L"Platformy PC"), Id::default_view_pc,
                    tr(L"Sklepy PC (Steam, GOG, Epic, Amazon, Xbox, Battle.net) i gry DRM-free."), settings_.default_view_pc, "pc");
        viewSection(tr(L"Emulatory i konsole"), Id::default_view_console,
                    tr(L"Biblioteki konsol i emulatorów."), settings_.default_view_console, "console");
        viewSection(tr(L"Kolekcje"), Id::default_view_collection,
                    tr(L"Kolekcje Steam i własne."), settings_.default_view_collection, "collection");
        viewSection(tr(L"Wydawcy i developerzy"), Id::default_view_studio,
                    tr(L"Biblioteki wydawców i studiów."), settings_.default_view_studio, "studio");
        viewSection(tr(L"Wszystkie gry"), Id::default_view_all,
                    tr(L"Domyślny widok całej biblioteki."), settings_.default_view_all, "all");
    };
    // Biblioteka → Skróty poza Launchme: the place exists (Menu Start, Steam) and an installed game has none there yet.
    const auto shortcutsEverywhere = [&](bool steam) {
        return shortcutAvailableAnywhere(steam ? ShortcutPlace::steam : ShortcutPlace::menu) &&
            std::any_of(grouped_library_.begin(), grouped_library_.end(), [&](const Game& game) {
                return isGame(game) && game.installed && !gameKey(game).empty() && (!steam || game.source != GameSource::steam);
            });
    };
    if (settings_state_.at(Page::settings_search)) settingsSearchRows(add, true);
    else if (desktopSettingsSearchActive()) settingsSearchRows(add, false);
    else if (settings_state_.at(Page::library_views)) viewRows();
    else if (settings_state_.at(Page::default_grid)) {
        const auto kind = settings_state_.pages.back().key;
        const auto options = gridOptions(kind);
        Row shape{Id::default_grid_art, Control::choice, tr(L"Kształt kafelków"), {}};
        shape.key = kind;
        for (const auto* label : gridShapes) shape.choices.push_back({label});
        shape.choice = library_view::gridArt(options);
        shape.value = shape.choices[shape.choice].label;
        add(std::move(shape));
        Row columns{Id::default_grid_columns, Control::choice, tr(L"Liczba kolumn"), {}};
        columns.key = kind;
        columns.choices.push_back({tr(L"Automatycznie")});
        for (int i = library_view::gridColumnsMin(options); i <= library_view::gridColumnsMax(options); ++i)
            columns.choices.push_back({std::to_wstring(i)});
        columns.choice = library_view::gridColumnsChoice(options);
        columns.value = columns.choices[columns.choice].label;
        add(std::move(columns));
    }
    else switch (static_cast<settings_ui::Category>(settings_state_.category)) {
    case settings_ui::Category::appearance: settingsAppearanceRows(); break;
#ifndef _WIN32
    case settings_ui::Category::compat: compatSettingsRows(); break; // Proton i Wine, its pages, a game's options.
#endif
    case settings_ui::Category::emulation: emulationSettingsRows(); break; // Emulacja and its systems (emulation_settings.cpp).
    case settings_ui::Category::library:
        if (settings_state_.in(Page::emulation)) { emulationSettingsRows(); break; } // Opened before it was a category (kept for old links).
        if (settings_state_.at(Page::custom_games)) { customGamesSettingsRows(); break; } // Under DRM-free: the games added by hand.
        if (settings_state_.platform()) { pcSettingsRows(); break; } // A platform's page (DRM-free: its folders and games).
        if (settings_state_.at(Page::game_shortcuts)) { // One game's shortcuts (its menu → Skróty in Tryb TV).
            const auto direct = settings_.shortcuts_direct ? directShortcut(shortcuts_game_) : GameAction{};
            for (const auto place : {ShortcutPlace::desktop, ShortcutPlace::menu, ShortcutPlace::steam}) {
                if (!shortcutAvailable(shortcuts_game_, place)) continue;
                const bool there = hasShortcut(shortcuts_game_, place);
                Row row{place == ShortcutPlace::desktop ? Id::launch_shortcut_desktop : place == ShortcutPlace::menu ? Id::launch_shortcut_menu : Id::launch_steam,
                        Control::toggle, shortcutPlaceName(place),
                        place == ShortcutPlace::steam ? std::wstring(tr(L"Skrót z grafikami w bibliotece Steam, także na Steam Decku."))
                        : !direct ? std::wstring(tr(L"Uruchamia grę przez Launchme, z jej opcjami uruchamiania."))
                        : std::wstring(game_shortcuts::address(direct.target) ? tr(L"Uruchamia grę w jej kliencie, bez Launchme.") : tr(L"Uruchamia plik gry, bez Launchme.")),
                        {}, there};
                add(std::move(row));
            }
            break;
        }
        if (settings_state_.at(Page::excluded_games)) {
            // Wykluczone gry: a thin list of titles (with their store), each with Przywróć.
            add({Id::excluded_restore_all, Control::action, tr(L"Przywróć wszystkie"), tr(L"Wszystkie wykluczone gry wracają do biblioteki."), tr(L"Przywróć")});
            std::vector<std::pair<std::wstring, std::string>> excluded;
            for (const auto& [key, name] : library_state_.excluded_games) excluded.emplace_back(name.empty() ? text_encoding::wide(key) : name, key);
            std::sort(excluded.begin(), excluded.end(), [](const auto& a, const auto& b) { return foldGameTitle(a.first) < foldGameTitle(b.first); });
            for (const auto& [name, key] : excluded) {
                Row row{Id::excluded_game, Control::action, name, excludedSourceName(key), tr(L"Przywróć")};
                row.key = key;
                add(std::move(row));
            }
            break;
        }
        if (settings_state_.at(Page::tile_visibility) || settings_state_.at(Page::tile_places) ||
            settings_state_.at(Page::tile_members)) { tileSettingsRows(add); break; }
        if (settings_state_.at(Page::home_rows)) { homeRowsSettingsRows(add); break; } // Ekran główny i kolekcje (home_rows.cpp).
        if (settings_state_.at(Page::home_row)) { homeRowSettingsRows(settings_state_.top()->key, add); break; } // One row's page.
        if (settings_state_.at(Page::outside_shortcuts)) {
            Row target{Id::shortcuts_direct, Control::choice, tr(L"Skróty uruchamiają"),
                       tr(L"Bezpośrednio: plik gry albo jej klienta (np. Steam), bez opcji z Launchme. Gdy gra tego nie obsługuje, startuje przez Launchme.")};
            target.choices = {{tr(L"Grę przez Launchme")}, {tr(L"Grę bezpośrednio")}};
            target.choice = settings_.shortcuts_direct ? 1 : 0;
            target.value = target.choices[target.choice].label;
            add(std::move(target));
            if (shortcutsEverywhere(false))
                add({Id::shortcuts_all_menu, Control::action, shortcutPlaceName(ShortcutPlace::menu),
                     tr(L"Dodaje skróty wszystkich zainstalowanych gier."), tr(L"Dodaj wszystkie")});
            if (shortcutsEverywhere(true))
                add({Id::shortcuts_all_steam, Control::action, L"Steam",
                     tr(L"Dodaje gry spoza Steam jako skróty w bibliotece Steam (także na Steam Decku)."), tr(L"Dodaj wszystkie")});
            break;
        }
        if (settings_state_.at(Page::library_visibility)) {
            add({Id::uninstalled, Control::toggle, tr(L"Niezainstalowane gry"),
                tr(L"Pokazuj je w kolekcjach i bibliotekach sklepów."), {}, settings_.show_uninstalled});
            add({Id::recent_uninstalled, Control::toggle, tr(L"Niezainstalowane w Ostatnio granych"),
                tr(L"Także gry bez instalacji, według daty dodania."), {}, settings_.recent_uninstalled});
            add({Id::show_private, Control::toggle, tr(L"Pokaż ukryte/prywatne gry"),
                tr(L"Szybciej: Ctrl+H."), {}, settings_.show_private});
            add({Id::merge_versions, Control::toggle, tr(L"Łącz wersje tej samej gry"),
                tr(L"Wersje gry z różnych sklepów i emulatorów jako jeden kafelek."), {},
                settings_.merge_versions});
            add({Id::excluded_games, Control::count, tr(L"Wykluczone gry"),
                 tr(L"Ukryte z menu gry; tu je przywrócisz."),
                 std::to_wstring(library_state_.excluded_games.size())});
            break;
        }
        if (settings_state_.at(Page::library_views)) { viewRows(); break; }
        if (settings_state_.at(Page::hidden_studios)) {
            // Ukryci wydawcy i developerzy: each one with a switch that shows it again, by name.
            add({Id::studio_show_all, Control::action, tr(L"Pokaż wszystkich"), tr(L"Przywraca każdego ukrytego wydawcę i developera."), tr(L"Pokaż")});
            std::vector<std::pair<std::wstring, std::string>> hidden;
            for (const auto& key : settings_.hidden_studios)
                if (const auto studio = studios::parse(key)) hidden.emplace_back(std::wstring(studio->second->name), key);
            std::sort(hidden.begin(), hidden.end());
            for (const auto& [name, key] : hidden) {
                const bool publisher = studios::parse(key)->first == studios::Role::publisher;
                Row row{Id::studio_hidden_entry, Control::toggle, name, publisher ? tr(L"Wydawca") : tr(L"Developer"), {}, false};
                row.key = key;
                add(std::move(row));
            }
            break;
        }
        {
            // Overview: the platforms first (Platformy PC: Steam, the DRM-free catalogue with the games
            // added by hand, then the others by name, each with its page behind the cog).
            const size_t first_platform = settings_rows_.size();
            pcSettingsRows();
            if (settings_rows_.size() > first_platform && !next_section.empty()) {
                settings_rows_[first_platform].section = std::move(next_section); next_section.clear();
            }
        }
        // Wyświetlanie: what the home screen and the libraries show; Granie: starting games, saves, shortcuts.
        // Each a page of its own, its state on the right.
        section(tr(L"Wyświetlanie"));
        {
            const auto entries = homeRowEntries();
            const auto shown = std::count_if(entries.begin(), entries.end(), [&](const HomeRowEntry& entry) { return homeRowOnHome(entry.id); });
            pageRow(Page::home_rows, tr(L"Ekran główny i kolekcje"),
                    tr(L"Rzędy ekranu głównego, zakładki Wszystkich gier i kolekcje."),
                    tr(L"Na ekranie: ") + std::to_wstring(shown));
        }
        pageRow(Page::tile_visibility, tr(L"Widoczność platform i kolekcji"),
                tr(L"Ekran główny TV, zakładki, kafle kolekcji i pasek boczny na pulpicie."), {});
        {
            std::wstring summary = settings_.show_uninstalled ? tr(L"Wszystkie gry") : tr(L"Tylko zainstalowane");
            if (!library_state_.excluded_games.empty()) summary += L" · " + (tr(L"Wykluczone: ") + std::to_wstring(library_state_.excluded_games.size()));
            pageRow(Page::library_visibility, tr(L"Widoczność gier"), tr(L"Niezainstalowane gry, ukryte i prywatne gry Steam, wykluczone gry."), std::move(summary));
        }
        pageRow(Page::library_views, tr(L"Widoki bibliotek"), tr(L"Domyślny widok platform PC, emulatorów, kolekcji i wydawców."),
                library_view::label(library_view::viewFromPersisted(std::clamp(settings_.default_view_collection, 0, library_view::persisted_view_count - 1))));
        if (shortcutsEverywhere(false) || shortcutsEverywhere(true))
            pageRow(Page::outside_shortcuts, tr(L"Skróty poza Launchme"), tr(L"Skróty gier w Menu Start i bibliotece Steam."), {});
        break;
    case settings_ui::Category::media: {
        if (settings_state_.at(Page::screenscraper)) {
            // ScreenScraper page (library/screenscraper_config.hpp): one row per request parameter.
            for (const auto& field : screenscraper::fields) {
                const auto current = field.secret ? std::wstring{} : screenscraper::value(field.field); // Passwords are never read for display.
                Row row{Id::screenscraper, field.secret ? Control::secret : Control::text, tr(field.title), tr(field.description),
                    field.secret ? (screenscraper::stored(field.field) ? tr(L"Hasło zapisane") : tr(L"Wpisz hasło")) :
                                   (current.empty() ? tr(L"Wpisz") : current)};
                row.key = std::string(field.key);
                add(std::move(row));
            }
            add({Id::screenscraper_test, Control::action, tr(L"Sprawdź połączenie"),
                screenscraper_status_.empty() ? std::wstring(tr(L"Jedno zapytanie: czy dane działają i ile zapytań zostało na dziś.")) : screenscraper_status_,
                screenscraper_testing_ ? tr(L"Sprawdzanie…") : tr(L"Sprawdź")});
            add({Id::screenscraper_clear, Control::action, tr(L"Wyczyść dane ScreenScraper"),
                tr(L"Zapomina rozpoznane ROM-y i sprawdza je od nowa."), tr(L"Wyczyść")});
            break;
        }
        const int delay_index = std::clamp(static_cast<int>(std::find(video_delays.begin(), video_delays.end(), settings_.video_delay) - video_delays.begin()),
                                           0, static_cast<int>(video_delays.size()) - 1);
        if (settings_state_.at(Page::videos)) {
            // When a background video starts, the trailers' disk space and the folder they are kept in.
            Row delay{Id::video_delay, Control::choice, tr(L"Opóźnienie filmu"), tr(L"Jak długo gra musi być zaznaczona, zanim ruszy film.")};
            for (const int seconds : video_delays) delay.choices.push_back({std::to_wstring(seconds) + L" s"});
            delay.choice = delay_index;
            delay.value = delay.choices[delay.choice].label;
            add(std::move(delay));
            add({Id::trailer_sound, Control::toggle, tr(L"Dźwięk zwiastunów i wyciszanie tła"),
                tr(L"Dźwięk zwiastunów w tle; muzyka i dźwięki interfejsu wtedy milkną."),
                {}, settings_.trailer_sound});
            if (settings_.trailer_sound)
                add({Id::trailer_volume, Control::slider, tr(L"Głośność zwiastunów"),
                    L"",
                    percent(settings_.trailer_volume), false, settings_.trailer_volume});
            if (settings_.steam_trailers) {
                Row space{Id::trailer_space, Control::choice, tr(L"Miejsce na zwiastuny"), tr(L"Po przekroczeniu znikają najdawniej oglądane.")};
                for (const int megabytes : trailer_spaces) space.choices.push_back({megabytes >= 1000 ? std::to_wstring(megabytes / 1000) + L" GB" : std::to_wstring(megabytes) + L" MB"});
                space.choice = std::clamp(static_cast<int>(std::find(trailer_spaces.begin(), trailer_spaces.end(), settings_.trailer_space_mb) - trailer_spaces.begin()),
                                          0, static_cast<int>(trailer_spaces.size()) - 1);
                space.value = space.choices[space.choice].label;
                add(std::move(space));
            }
            // Downloaded videos (app/game_video.cpp): ES-DE's own play where they are and are never copied.
            add({Id::video_folder, Control::action, tr(L"Folder filmów"),
                videoFolder().wstring() + tr(L" · filmy ScreenScraper oraz zwiastuny Steam i Nintendo; układ jak downloaded_media ES-DE."),
                tr(L"Zmień")});
            if (!settings_.video_folder.empty())
                add({Id::video_folder_reset, Control::action, tr(L"Domyślny folder filmów"),
                    (userConfigDirectory() / L"media").wstring(), tr(L"Przywróć")});
            break;
        }
        if (settings_state_.at(Page::game_music)) {
            add({Id::game_music_volume, Control::slider, tr(L"Głośność muzyki z gier"),
                L"",
                percent(settings_.game_music_volume), false, settings_.game_music_volume});
            add({Id::game_music_normalize, Control::toggle, tr(L"Wyrównaj głośność muzyki z gier"),
                tr(L"Każdy utwór gra podobnie głośno: ciche podgłaśnia, głośne ścisza (do 12 dB)."), {}, settings_.game_music_normalize});
            {
                const uint64_t used_bytes = game_music::cacheBytes(game_music::musicFolder(userConfigDirectory()));
                std::wstring desc = tr(L"Limit cache pobranych utworów. Najdawniej odtwarzane znikają pierwsze.");
                if (used_bytes > 0) {
                    const uint64_t used_mb = std::max<uint64_t>(1, (used_bytes + 512 * 1024) / (1024 * 1024));
                    desc += L" · " + std::wstring(tr(L"Zajęte")) + L": " + std::to_wstring(used_mb) + L" MB";
                }
                Row music_space{Id::game_music_space, Control::choice, tr(L"Miejsce na muzykę z gier"), std::move(desc)};
                for (const int megabytes : game_music_spaces)
                    music_space.choices.push_back({megabytes >= 1000 ? std::to_wstring(megabytes / 1000) + L" GB" : std::to_wstring(megabytes) + L" MB"});
                music_space.choice = std::clamp(
                    static_cast<int>(std::find(game_music_spaces.begin(), game_music_spaces.end(), settings_.game_music_space_mb) - game_music_spaces.begin()),
                    0, static_cast<int>(game_music_spaces.size()) - 1);
                music_space.value = music_space.choices[music_space.choice].label;
                add(std::move(music_space));
            }
            const auto ytdlp = gameMusicYtDlpProgram();
            if (!ytdlp.empty()) checkYtDlpVersion();
            // Aktualizuj only when GitHub has a newer release (or it could not be told).
            const bool outdated = game_music::ytDlpOutdated(ytdlp_version_, ytdlp_latest_);
            std::wstring installed = tr(L"Zainstalowany: ") + ytdlp.wstring();
            if (!ytdlp_version_.empty()) installed += L" · " + text_encoding::wideLenient(ytdlp_version_);
            if (ytdlp_check_done_ && outdated && !ytdlp_latest_.empty()) installed += L" · " + std::wstring(tr(L"nowa: ")) + text_encoding::wideLenient(ytdlp_latest_);
            Row ytdlp_row{Id::game_music_ytdlp, Control::action, L"yt-dlp (YouTube)",
                ytdlp.empty() ? std::wstring(tr(L"Pełne utwory z YouTube (pobierane z GitHuba). Bez niego działa fallback iTunes (30 s)."))
                              : std::move(installed),
                ytdlp_busy_ ? tr(L"Pobieranie…") : ytdlp.empty() ? tr(L"Pobierz") :
                !ytdlp_check_done_ ? tr(L"Sprawdzanie…") : outdated ? tr(L"Aktualizuj") : tr(L"Aktualny")};
            ytdlp_row.locked = ytdlp_busy_;
            add(std::move(ytdlp_row));
            break;
        }
        if (settings_state_.at(Page::screenshots)) {
            section(tr(L"Galeria"));
            add({Id::screenshots_open, Control::action, tr(L"Otwórz galerię zrzutów"),
                L"", tr(L"Otwórz")});
            add({Id::screenshots_steam, Control::toggle, tr(L"Zrzuty ekranu ze Steam"),
                tr(L"Razem z Twoimi zrzutami z Launchme."), {}, settings_.screenshots_steam});
            add({Id::screenshots_tile, Control::toggle, tr(L"Kafel „Zrzuty ekranu”"),
                tr(L"W pierwszym rzędzie trybu TV."), {}, settings_.screenshots_tile});
            add({Id::screenshots_bar, Control::toggle, tr(L"Zrzuty ekranu na dolnym pasku"),
                L"", {}, settings_.screenshots_bar});
            section(tr(L"Dodatkowe foldery"));
            for (const auto& extra : settings_.screenshots_extra) {
                Row row{Id::screenshots_extra, Control::action, screenshots::folderTitle(extra),
                        extra.wstring() + (file_io::isFolder(extra) ? L"" : L" · " + std::wstring(tr(L"Tego folderu nie ma."))), tr(L"Usuń")};
                row.key = text_encoding::utf8Lenient(extra.wstring());
                add(std::move(row));
            }
            if (const auto found = screenshots_.minecraft_fn(); !found.empty() && file_io::isFolder(found) &&
                std::find(settings_.screenshots_extra.begin(), settings_.screenshots_extra.end(), found) == settings_.screenshots_extra.end())
                add({Id::screenshots_extra_minecraft, Control::action, tr(L"Zrzuty z Minecrafta"), found.wstring(), tr(L"Dodaj")});
            add({Id::screenshots_extra_add, Control::action, tr(L"Dodaj folder ze zrzutami"),
                tr(L"Na przykład z gry, emulatora albo nagrywarki. Pliki zostają na swoim miejscu."), tr(L"Dodaj")});
            section(tr(L"Zapisywanie zrzutów"));
            add({Id::screenshots_folder, Control::action, tr(L"Folder zapisu zrzutów"),
                screenshots::effectiveFolder(settings_.screenshots_folder).wstring(), tr(L"Zmień")});
            if (!settings_.screenshots_folder.empty()) {
                add({Id::screenshots_folder_reset, Control::action, tr(L"Domyślny folder zrzutów"),
                    screenshots::defaultFolder().wstring(), tr(L"Przywróć")});
            }
            choiceRow(Id::screenshots_jpeg, tr(L"Format plików"),
                      tr(L"Bezstratny PNG lub mniejszy JPEG (92%)."),
                      screenshot_formats, settings_.screenshots_jpeg ? 1 : 0);
            add({Id::screenshots_outside_games, Control::toggle, tr(L"Zrzuty także poza grami"),
                tr(L"Na pulpicie i w Launchme."), {}, settings_.screenshots_outside_games});
            if (clips_.support != clip_recorder::Support::not_offered) {
                askClipSupport();
                section(tr(L"Klipy"));
                const bool possible = clips_.support == clip_recorder::Support::ready || clips_.support == clip_recorder::Support::unknown;
                Row row{Id::clips, Control::toggle, tr(L"Nagrywaj ostatnie 30 sekund gry"),
                        clips_.support == clip_recorder::Support::no_encoder ? tr(L"Karta graficzna nie koduje sama wideo H.264.") :
                        clips_.support == clip_recorder::Support::no_program ? tr(L"Potrzebny jest program gpu-screen-recorder.") :
                                                                               tr(L"Klip zapiszesz w widżetach albo przytrzymując skrót zrzutu. Do tego czasu nagranie jest tylko w pamięci."),
                        {}, settings_.clips && possible};
                row.locked = !possible;
                add(std::move(row));
            }
            section(tr(L"Skróty robienia zrzutów"));
            {
                Row row{Id::screenshot_key, Control::choice, tr(L"Skrót klawiszowy"),
                        tr(L"Alt+F12 nie koliduje z F12 w Steamie."),
                        screenshotKeyLabel()};
                row.choice = static_cast<int>(settings_.screenshot_key);
                for (const auto* name : screenshot_keys) row.choices.push_back({tr(name)});
                add(std::move(row));
            }
            add({Id::screenshot_key_custom, Control::action, tr(L"Nagraj własny skrót klawiszowy"),
                screenshots_.record_mode == ScreenshotsState::RecordMode::keyboard
                    ? std::wstring(tr(L"Naciśnij dowolną kombinację klawiszy (Esc anuluje)…"))
                    : std::wstring(tr(L"Aktywuj, a potem wciśnij własną kombinację klawiszy (np. Ctrl+Alt+S).")),
                screenshots_.record_mode == ScreenshotsState::RecordMode::keyboard ? tr(L"Nasłuch…") : tr(L"Nagraj")});
            {
                Row row{Id::screenshot_pad, Control::choice, tr(L"Skrót na padzie"),
                        tr(L"Działa też w grach, gdy Launchme jest w tle."),
                        screenshotPadLabel()};
                row.choice = static_cast<int>(settings_.screenshot_pad);
                for (const auto* name : screenshot_pads) row.choices.push_back({tr(name)});
                add(std::move(row));
            }
            add({Id::screenshot_pad_custom, Control::action, tr(L"Nagraj własny skrót na padzie"),
                screenshots_.record_mode == ScreenshotsState::RecordMode::pad
                    ? std::wstring(tr(L"Przytrzymaj 1–2 przyciski na padzie (Esc anuluje)…"))
                    : std::wstring(tr(L"Aktywuj, a potem przytrzymaj wybraną kombinację przycisków na padzie.")),
                screenshots_.record_mode == ScreenshotsState::RecordMode::pad ? tr(L"Nasłuch…") : tr(L"Nagraj")});
            break;
        }
        if (settings_state_.at(Page::service_keys)) {
            add({Id::steam_key, Control::secret, tr(L"Klucz Steam Web API"),
                tr(L"Znajomi, nazwy niezainstalowanych gier i pełna lista osiągnięć."),
                storedUserSecret(L"steam_web_api_key.txt") ? tr(L"Klucz zapisany") : tr(L"Wpisz klucz")});
            add({Id::sgdb_key, Control::secret, tr(L"Klucz SteamGridDB"),
                tr(L"Okładki, tła, logo, plakaty i przeglądarka grafik."),
                storedUserSecret(L"steamgriddb_api_key.txt") ? tr(L"Klucz zapisany") : tr(L"Wpisz klucz")});
            add({Id::rawg_key, Control::secret, tr(L"Klucz RAWG"),
                tr(L"Oceny przy starcie i identyfikacja metadanych gier spoza Steam."),
                storedUserSecret(L"rawg_api_key.txt") ? tr(L"Klucz zapisany") : tr(L"Wpisz klucz")});
            add({Id::thegamesdb_key, Control::secret, tr(L"Klucz TheGamesDB"),
                tr(L"Opisy i grafiki gier z konsol. Darmowy klucz z forum TheGamesDB."),
                storedUserSecret(L"thegamesdb_api_key.txt") ? tr(L"Klucz zapisany") : tr(L"Wpisz klucz")});
            add({Id::igdb_client, Control::secret, tr(L"IGDB: Client ID (Twitch)"),
                tr(L"Opisy i okładki gier z konsol. Darmowy Client ID z dev.twitch.tv/console."),
                storedUserSecret(L"igdb_client_id.txt") ? tr(L"Klucz zapisany") : tr(L"Wpisz klucz")});
            add({Id::igdb_secret, Control::secret, tr(L"IGDB: Client Secret (Twitch)"),
                tr(L"Sekret tej samej aplikacji Twitch (Nowy sekret w jej ustawieniach)."),
                storedUserSecret(L"igdb_client_secret.txt") ? tr(L"Klucz zapisany") : tr(L"Wpisz klucz")});
            add({Id::deepl_key, Control::secret, tr(L"Klucz DeepL"),
                tr(L"Tłumaczenie opisów gier. Darmowy plan: 500 tys. znaków miesięcznie."),
                storedUserSecret(L"deepl_api_key.txt") ? tr(L"Klucz zapisany") : tr(L"Wpisz klucz")});
            // ScreenScraper: several fields of its own, one level further.
            const bool ready = screenscraper::load().ready();
            Row scraper{Id::screenscraper_open, Control::page, L"ScreenScraper",
                tr(L"Identyfikacja ROM-ów, opisy, grafiki i filmy gier z emulatorów."), ready ? tr(L"Gotowe") : tr(L"Wpisz dane")};
            scraper.page = Page::screenscraper;
            add(std::move(scraper));
            break;
        }
        if (settings_state_.at(Page::artwork_sources)) {
            // The galleries "Zmień grafikę" offers in its "Źródło" list; those needing a key say so.
            for (const auto provider : artwork_sources::all) {
                const auto slug = std::string(artwork_sources::slug(provider));
                std::wstring description = tr(artwork_sources::description(provider));
                if (artwork_sources::needsKey(provider)) description += L" · " + std::wstring(tr(L"wymaga klucza"));
                Row row{Id::artwork_source, Control::toggle, artwork_sources::name(provider), std::move(description), {},
                        !settings_.artwork_sources_off.contains(slug)};
                row.key = slug;
                add(std::move(row));
            }
            break;
        }
        section(tr(L"Usługi"));
        {
            const int stored = static_cast<int>(storedUserSecret(L"steam_web_api_key.txt")) + static_cast<int>(storedUserSecret(L"steamgriddb_api_key.txt")) +
                               static_cast<int>(storedUserSecret(L"rawg_api_key.txt")) + static_cast<int>(screenscraper::load().ready()) +
                               static_cast<int>(storedUserSecret(L"thegamesdb_api_key.txt")) + static_cast<int>(storedUserSecret(L"deepl_api_key.txt"));
            pageRow(Page::service_keys, tr(L"Klucze usług"), tr(L"Steam Web API, SteamGridDB, RAWG, TheGamesDB, ScreenScraper i DeepL."),
                    tr(L"Zapisane: ") + std::to_wstring(stored) + L"/6");
        }
        section(tr(L"Opisy gier"));
        add({Id::identify_in_background, Control::toggle, tr(L"Uzupełniaj opisy w tle"),
            tr(L"Uzupełnia opis, twórcę i datę premiery gier spoza Steama, po kilka przy każdym starcie."),
            {}, settings_.identify_in_background});
        add({Id::translate_descriptions, Control::toggle, tr(L"Tłumacz opisy gier"),
            descriptionTranslationNote(), {}, settings_.translate_descriptions});
        if (settings_.translate_descriptions) {
            Row language{Id::translate_language, Control::choice, tr(L"Język opisów"),
                tr(L"Opisy w tym języku nie są tłumaczone.")};
            language.choices.push_back({tr(L"Język interfejsu")});
            for (const auto item : description_translation::all) language.choices.push_back({description_translation::nativeName(item)});
            language.choice = 0;
            if (const auto chosen = description_translation::fromCode(settings_.translate_language))
                language.choice = 1 + static_cast<int>(std::find(description_translation::all.begin(), description_translation::all.end(), *chosen) -
                                                       description_translation::all.begin());
            language.value = language.choices[static_cast<size_t>(language.choice)].label;
            add(std::move(language));
        }
        section(tr(L"Okładki"));
        add({Id::bulk_covers, Control::action, tr(L"Pobierz brakujące okładki"),
            tr(L"Kwadratowe, pionowe i poziome."), tr(L"Otwórz")});
        add({Id::backgrounds_4k, Control::toggle, tr(L"Tła gier w 4K"),
            tr(L"Ze Steama i SteamGridDB."),
            {}, settings_.backgrounds_4k});
        {
            const auto enabled = std::count_if(artwork_sources::all.begin(), artwork_sources::all.end(), [&](ArtworkProvider provider) {
                return !settings_.artwork_sources_off.contains(artwork_sources::slug(provider));
            });
            pageRow(Page::artwork_sources, tr(L"Źródła grafik"),
                    tr(L"Serwisy w „Zmień grafikę”."),
                    tr(L"Włączone: ") + std::to_wstring(enabled) + L"/" + std::to_wstring(artwork_sources::all.size()));
        }
        section(tr(L"Filmy w tle"));
        add({Id::game_videos, Control::toggle, tr(L"Autoodtwarzanie filmów z emulatorów"),
            tr(L"Film z ES-DE lub ScreenScraper zastępuje tło zaznaczonej gry."), {}, settings_.game_videos});
        add({Id::steam_trailers, Control::toggle, tr(L"Zwiastuny gier Steam i Nintendo"),
            tr(L"Krótkie zwiastuny ze sklepu zamiast statycznego tła, pobierane raz."), {}, settings_.steam_trailers});
        add({Id::game_music, Control::toggle, tr(L"Muzyka z gier w tle"),
            tr(L"Muzyka zaznaczonej gry zamiast muzyki Launchme. Pobierana raz; milknie, gdy film ma dźwięk."),
            {}, settings_.game_music});
        if (settings_.game_music) {
            pageRow(Page::game_music, tr(L"Opcje muzyki z gier"), tr(L"Głośność, miejsce na dysku i yt-dlp."), percent(settings_.game_music_volume));
        }
        pageRow(Page::videos, tr(L"Opcje filmów"),
                settings_.steam_trailers ? std::wstring(tr(L"Opóźnienie, miejsce na zwiastuny i folder filmów.")) : std::wstring(tr(L"Opóźnienie i folder filmów.")),
                std::to_wstring(video_delays[delay_index]) + L" s");
        section(tr(L"Zrzuty ekranu"));
        pageRow(Page::screenshots, tr(L"Zrzuty ekranu"),
                tr(L"Folder, format, skróty i miejsce w trybie TV."),
                screenshotKeyLabel());
        section(tr(L"Dane techniczne"));
        add({Id::pcgw_enabled, Control::toggle, tr(L"PCGamingWiki (dane techniczne)"),
            tr(L"HDR, ultrawide, wysoki FPS i obsługa pada na stronie gry."),
            {}, settings_.pcgw_enabled});
        add({Id::pcgw_badges, Control::toggle, tr(L"Plakietki PCGamingWiki i Anti-Cheat"),
            tr(L"W sekcji Informacje na stronie gry."),
            {}, settings_.pcgw_badges});
#if !defined(_WIN32) && !defined(__APPLE__)
        add({Id::protondb_enabled, Control::toggle, tr(L"Oceny ProtonDB i Steam Deck"),
            tr(L"Oceny zgodności z ProtonDB i Steam Decka w Szczegółach i w panelu gry."),
            {}, settings_.protondb});
#endif
        // Names and artwork of emulated games: Biblioteka → Emulacja (emulation_settings.cpp).
        break;
    }
    case settings_ui::Category::audio: {
        const auto& data = settings_devices_;
        const bool ready = settings_devices_ready_;
        // The sound folder's audio files follow the built-in choices, by file name.
        sound_files_ = soundFolderFiles(settings_.sound_folder);
        const auto withFiles = [&](Row& row, const std::wstring& file) {
            const int builtin = static_cast<int>(row.choices.size());
            for (const auto& name : sound_files_) row.choices.push_back({name});
            // A file chosen earlier counts only while the folder holds it; otherwise the built-in
            // choice shows (and plays), with no stale name in the list.
            const auto found = std::find(sound_files_.begin(), sound_files_.end(), file);
            if (file.empty() || found == sound_files_.end()) return;
            row.choice = builtin + static_cast<int>(found - sound_files_.begin());
            row.value = file;
        };
        const auto soundRow = [&](Id id, const wchar_t* title, const wchar_t* description, int selected, const auto& options, const std::wstring* file) {
            const int index = std::clamp(selected, 0, static_cast<int>(options.size()) - 1);
            Row row{id, Control::choice, title, description, tr(options[index].name)};
            row.choice = index;
            for (const auto& option : options) row.choices.push_back({tr(option.name)});
            if (file) withFiles(row, *file);
            add(std::move(row));
        };
        if (settings_state_.at(Page::soundtracks)) {
            add({Id::music_player_volume, Control::slider, tr(L"Głośność odtwarzacza soundtracków"),
                L"",
                percent(settings_.music_player_volume), false, settings_.music_player_volume});
            add({Id::music_mute_on_game, Control::toggle, tr(L"Wyciszaj muzykę po uruchomieniu gry"),
                tr(L"Gra dalej po powrocie do Launchme."), {}, settings_.music_mute_on_game});
            add({Id::music_resume_tv, Control::toggle, tr(L"Wznawiaj muzykę przy starcie (Tryb TV)"),
                tr(L"Od ostatnio słuchanego soundtracku."), {}, settings_.music_resume_tv});
            add({Id::music_resume_desktop, Control::toggle, tr(L"Wznawiaj muzykę przy starcie (Desktop)"),
                tr(L"Od ostatnio słuchanego soundtracku."), {}, settings_.music_resume_desktop});
            add({Id::music_tile, Control::toggle, tr(L"Kafel „Muzyka”"),
                tr(L"W pierwszym rzędzie trybu TV."), {}, settings_.music_tile});
            add({Id::music_bar, Control::toggle, tr(L"Muzyka na dolnym pasku"),
                L"", {}, settings_.music_bar});
            break;
        }
        if (settings_state_.at(Page::sound_themes)) { soundThemeRows(); break; }
        if (settings_state_.at(Page::sounds)) {
            // One set of interface sounds (or none), its volume with a mute that keeps it, and the moments it
            // plays at; the start sound is a file of its own.
            // The built-in sets, then the custom ones found in <config>/sounds (sound_packs.hpp), by folder name.
            const auto sounds = sound_packs::root(userConfigDirectory());
            ui_sound_packs_.clear();
            for (const auto& pack : sound_packs::list(sounds)) ui_sound_packs_.push_back(pack.name);
            {
                const int index = std::clamp(settings_.ui_sound, 0, static_cast<int>(ui_sounds.size()) - 1);
                Row row{Id::ui_sound, Control::choice, tr(L"Zestaw dźwięków"), tr(L"Nawigacja, menu, uruchomienie gry i powiadomienia."), tr(ui_sounds[index].name)};
                row.choice = index == ui_sound_none ? 0 : 1;
                for (const auto id : ui_sound_choices) row.choices.push_back({tr(ui_sounds[id].name)});
                for (const auto& name : ui_sound_packs_) row.choices.push_back({name});
                const auto chosen = std::find(ui_sound_packs_.begin(), ui_sound_packs_.end(), settings_.ui_sound_pack);
                if (index != ui_sound_none && !settings_.ui_sound_pack.empty() && chosen != ui_sound_packs_.end()) {
                    row.choice = static_cast<int>(ui_sound_choices.size() + static_cast<size_t>(chosen - ui_sound_packs_.begin()));
                    row.value = *chosen;
                }
                add(std::move(row));
            }
            add({Id::ui_sound_packs, Control::action, tr(L"Własne zestawy dźwięków"),
                 ui_sound_packs_.empty() ? std::wstring(tr(L"Twoje pliki .wav lub .mp3 jako dźwięki interfejsu."))
                                         : tr(L"Zestawy w folderze sounds: ") + std::to_wstring(ui_sound_packs_.size()),
                 tr(L"Jak dodać")});
            pageRow(Page::sound_themes, tr(L"Motywy AudioLoadera"), tr(L"Zestawy graczy z deckthemes.com."), L"");
            if (settings_.ui_sound != ui_sound_none) {
                const float volume = std::clamp(settings_.ui_volume, 0, 100) / 100.0f;
                add({Id::ui_volume, Control::slider, tr(L"Głośność interfejsu"), tr(L"0% wycisza dźwięki interfejsu."),
                     percent(volume), false, volume}); // Muted: the switch below says so; the level is kept.
                add({Id::ui_muted, Control::toggle, tr(L"Wycisz dźwięki interfejsu"), tr(L"Głośność zostaje zapamiętana."), {}, settings_.ui_muted});
                section(tr(L"Odtwarzane dźwięki"));
                add({Id::ui_sound_moves, Control::toggle, tr(L"Przejście między elementami"), tr(L"Ruch po listach, półkach i menu."), {}, settings_.ui_sound_moves});
                add({Id::ui_sound_menus, Control::toggle, tr(L"Otwieranie menu i powrót"), tr(L"Menu kontekstowe, szybkie menu i Wstecz."), {}, settings_.ui_sound_menus});
                add({Id::ui_sound_launch, Control::toggle, tr(L"Uruchomienie gry"), L"", {}, settings_.ui_sound_launch});
                add({Id::ui_sound_jingles, Control::toggle, tr(L"Start i wyłączenie"), tr(L"Krótkie melodie launchme w trybie TV. Własny dźwięk startu ma pierwszeństwo."), {}, settings_.ui_sound_jingles});
                add({Id::ui_sound_keys, Control::toggle, tr(L"Klawiatura ekranowa"), tr(L"Litery, spacja, kasowanie i Gotowe."), {}, settings_.ui_sound_keys});
                add({Id::toast_sound, Control::toggle, tr(L"Powiadomienia"), L"", {}, settings_.toast_sound != 0});
            }
            section(tr(L"Start launchera"));
            soundRow(Id::boot_sound, tr(L"Dźwięk startu"), tr(L"Odtwarzany przy uruchomieniu launchera."), settings_.boot_sound, boot_sounds, &settings_.boot_file);
            break;
        }
        // Two tiles at the top: the default output and input; A opens the list of devices.
        section(tr(L"Urządzenia audio"));
        Row sources{Id::audio_sources, Control::sources, tr(L"Urządzenia audio")};
        for (const bool input : {false, true}) {
            Tile tile;
            tile.caption = input ? tr(L"Nagrywanie") : tr(L"Odtwarzanie");
            tile.input = input;
            tile.title = !ready ? tr(L"Wczytywanie…") : input ? tr(L"Brak wejścia audio") : tr(L"Brak wyjścia audio");
            for (const auto& endpoint : data.endpoints) {
                if (endpoint.input != input) continue;
                tile.choices.push_back({endpoint.name, 0, false, endpoint.id});
                if (endpoint.active) { tile.choice = static_cast<int>(tile.choices.size()) - 1; tile.title = endpoint.name; }
            }
            const auto& channel = data.audio[input];
            if (channel.available) { tile.level = channel.volume; tile.muted = channel.muted; }
            const size_t n = tile.choices.size();
            tile.value = !n ? std::wstring{} : std::to_wstring(n) + (n == 1 ? tr(L" urządzenie") :
                n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 12 || n % 100 > 14) ? tr(L" urządzenia") : tr(L" urządzeń"));
            tile.action = tile.choices.size() > 1 ? tr(L"Zmień") : L"";
            sources.tiles.push_back(std::move(tile));
        }
        add(std::move(sources));
        section(tr(L"Głośność"));
        if (data.audio[0].available)
            add({Id::system_volume, Control::slider, tr(L"Głośność systemu"), tr(L"Domyślne wyjście Windows."),
                percent(data.audio[0].volume), false, std::clamp(data.audio[0].volume, 0.0f, 1.0f)});
        add({Id::music, Control::slider, tr(L"Muzyka w tle"),
            settings_.game_music
                ? std::wstring(tr(L"0% wycisza muzykę. Dźwięki nawigacji pozostają aktywne.")) + tr(L" · Wyciszona (aktywna muzyka z gier).")
                : std::wstring(tr(L"0% wycisza muzykę. Dźwięki nawigacji pozostają aktywne.")),
            percent(settings_.music_volume), false, settings_.music_volume / 0.4f});
        choiceRow(Id::video_volume, tr(L"Dźwięk filmów"), tr(L"Muzyka cichnie, gdy gra film."),
                  video_volumes, settings_.video_volume);
        section(tr(L"Muzyka i dźwięki"));
        const int theme_index = std::clamp(settings_.music_theme, 0, static_cast<int>(music_themes.size()) - 1);
        Row theme{Id::music_theme, Control::choice, tr(L"Motyw muzyczny"), tr(music_status_), tr(music_themes[theme_index].name)};
        theme.choice = theme_index;
        for (const auto& music : music_themes) theme.choices.push_back({tr(music.name)});
        withFiles(theme, settings_.music_file);
        // Własny plik…: any .mp3, .wav or .flac on the disk; the row then names it.
        theme.choices.push_back({tr(L"Własny plik…")});
        if (!settings_.music_path.empty()) { theme.choice = static_cast<int>(theme.choices.size()) - 1; theme.value = settings_.music_path.filename().wstring(); }
        add(std::move(theme));
        // No value: one of its three sounds would read as the state of all of them.
        pageRow(Page::sounds, tr(L"Dźwięki interfejsu"), tr(L"Zestaw, głośność, powiadomienia i dźwięk startu."), L"");
        add({Id::sound_folder, Control::action, tr(L"Folder dźwięków"),
            settings_.sound_folder.empty() ? std::wstring(tr(L"Pliki .mp3, .flac, .wav do motywu muzycznego i dźwięku startu.")) :
                                             settings_.sound_folder.wstring() + L" · " + counts::files(sound_files_.size()),
            tr(L"Wybierz")});
        pageRow(Page::soundtracks, tr(L"Odtwarzacz soundtracków"), tr(L"Głośność, wznawianie i miejsce na ekranie."), percent(settings_.music_player_volume));
        // Bluetooth headphones and speakers seen by the device watcher: paired ones first.
        section(L"Bluetooth");
        std::vector<const devices::BluetoothDevice*> audio_devices;
        for (const auto& device : data.bluetooth) if (device.audio) audio_devices.push_back(&device);
        std::stable_sort(audio_devices.begin(), audio_devices.end(), [](const auto* a, const auto* b) {
            return (a->connected ? 2 : a->paired ? 1 : 0) > (b->connected ? 2 : b->paired ? 1 : 0);
        });
        for (const auto* device : audio_devices) {
            Row row{Id::bt_audio, Control::action, device->name,
                device->connected ? tr(L"Połączono") : device->paired ? tr(L"Sparowano · niepołączone") : tr(L"W pobliżu"),
                device->paired ? tr(L"Ustawienia") : tr(L"Sparuj")};
            row.checked = device->paired;
            row.locked = data.busy;
            row.key = text_encoding::utf8Lenient(device->id);
            add(std::move(row));
        }
        add({Id::bt_devices, Control::action, tr(L"Urządzenia Bluetooth"),
            !data.status.empty() ? data.status : audio_devices.empty() && ready ? std::wstring(tr(L"Słuchawki i głośniki pojawią się tutaj w trybie parowania.")) :
                                                std::wstring(tr(L"Wszystkie urządzenia w pobliżu i parowanie.")),
            tr(L"Otwórz")});
        add({Id::windows_sound, Control::action, tr(L"Dźwięk w Windows"), tr(L"Ustawienia urządzeń, formaty i dźwięk przestrzenny."), tr(L"Otwórz")});
        break;
    }
    case settings_ui::Category::controllers: {
        if (settings_state_.at(Page::launching)) {
            choiceRow(Id::accept_action, tr(L"Domyślna akcja gry"),
                      tr(L"Co robi wybranie gry. Menu i strona gry zawsze uruchamiają."),
                      accept_actions, static_cast<int>(settings_.accept_action));
            // Właściwości gry → Mody (game_mods.cpp): the badges and each mod's preferred method.
            auto mods = gameModsSettingsRows();
            if (!mods.empty()) section(tr(L"Mody gier"));
            for (auto& row : mods) add(std::move(row));
            break;
        }
        if (settings_state_.at(Page::fps_limiter)) {
            {
                static constexpr std::array<const wchar_t*, 3> fps{trKey(L"Wyłączony"), trKey(L"Średnie FPS"), trKey(L"FPS i 1% low")};
                section(tr(L"Widget FPS"));
                choiceRow(Id::game_fps, tr(L"Widget FPS gry"),
#if defined(_WIN32)
                          tr(L"Pomiar PresentMon / ETW (wymaga uprawnień wydajności)."),
#elif defined(__APPLE__)
                          tr(L"Od następnego uruchomienia gry z Launchme."),
#else
                          tr(L"Mierzy MangoHud, od następnego uruchomienia gry z Launchme. Gier włączanych przez klienta sklepu nie widzi."),
#endif
                          fps, !settings_.game_fps ? 0 : settings_.game_fps_low ? 2 : 1);
            }
            if (settings_.game_fps) {
                // The trace needs the user in "Performance Log Users" once; the launcher itself stays unelevated.
                switch (etw_access::state()) {
                case etw_access::State::missing:
                    add({Id::fps_access, Control::action, tr(L"Uprawnienia pomiaru FPS"),
                        tr(L"Dodaje konto do grupy dzienników wydajności (jednorazowo, UAC)."),
                        tr(L"Nadaj")});
                    break;
                case etw_access::State::pending_sign_in:
                    add({Id::fps_access, Control::action, tr(L"Uprawnienia pomiaru FPS"),
                        tr(L"Nadane. Wyloguj się z Windows i zaloguj ponownie, aby pomiar zadziałał."), L""});
                    break;
                default: break;
                }
                add({Id::fps_frametime, Control::toggle, tr(L"Czas klatki (ms)"),
                    tr(L"Średni czas klatki w ms w kaflu i widgecie."),
                    {}, settings_.fps_frametime});
                if (settings_.fps_frametime)
                    add({Id::fps_frametime_spike, Control::toggle, tr(L"Skoki czasu klatki (max ms)"),
                        tr(L"Najwolniejsza klatka z ostatniej sekundy (wykrywa mikroprzycięcia)."),
                        {}, settings_.fps_frametime_spike});
                add({Id::fps_graph, Control::toggle, tr(L"Wykres czasu klatek"),
                    tr(L"Wykres ostatnich 6 sekund w kaflu FPS i nakładce."), {}, settings_.fps_graph});
            }
            // What the widget over the game shows. Each switch only shows or hides a line: measuring starts when a line needs it.
            section(tr(L"Widget na ekranie gry"));
            add({Id::hud_enabled, Control::toggle, tr(L"Widget w grze"),
#ifdef _WIN32
                tr(L"Wyświetla wybrane parametry na ekranie gry."), {}, settings_.hud_enabled});
#else
                tr(L"Wyświetla wybrane parametry na ekranie gry, od jej następnego uruchomienia."), {}, settings_.hud_enabled});
#endif
            {
#if defined(_WIN32)
                constexpr auto cpu_title = trKey(L"Temperatura CPU"), cpu_text = trKey(L"Z czujników Windows lub MSI Afterburner.");
                constexpr auto gpu_title = trKey(L"Temperatura GPU"), gpu_text = trKey(L"Odczyt ze sterownika karty graficznej (WDDM).");
#elif defined(__APPLE__) // Metal's HUD has no thermometer.
                constexpr auto cpu_title = trKey(L"Obciążenie cieplne"), cpu_text = trKey(L"Czy Mac zwalnia z powodu temperatury.");
                constexpr auto gpu_title = trKey(L"Czas GPU"), gpu_text = trKey(L"Ile karta graficzna liczy jedną klatkę.");
#else
                constexpr auto cpu_title = trKey(L"Temperatura CPU"), cpu_text = trKey(L"Temperatura i obciążenie procesora.");
                constexpr auto gpu_title = trKey(L"Temperatura GPU"), gpu_text = trKey(L"Temperatura i obciążenie karty graficznej.");
#endif
                struct Pin { const char* id; const wchar_t* title; const wchar_t* description; };
                const Pin pins[] = {
                    {"fps", trKey(L"FPS"), trKey(L"Klatki na sekundę (wymaga włączonego pomiaru powyżej).")},
                    {"cpu", cpu_title, cpu_text},
                    {"gpu", gpu_title, gpu_text},
                    {"ram", trKey(L"Pamięć RAM"), trKey(L"Zajęta i całkowita pamięć RAM.")},
                    {"vram", trKey(L"Pamięć karty (VRAM)"), trKey(L"Zajęta i całkowita pamięć karty graficznej.")},
                };
                for (const auto& pin : pins) {
                    if (std::string_view(pin.id) == "fps" && !settings_.game_fps) continue;
                    Row row{Id::hud_pin, Control::toggle, tr(pin.title), tr(pin.description)};
                    row.key = pin.id;
                    row.checked = std::find(settings_.hud_pins.begin(), settings_.hud_pins.end(), pin.id) != settings_.hud_pins.end();
                    add(std::move(row));
                }
            }
            {
                static constexpr std::array<const wchar_t*, 2> layouts{trKey(L"Lista (pionowo)"), trKey(L"Pasek (w jednej linii)")};
                choiceRow(Id::hud_layout, tr(L"Układ widgetu"),
                          tr(L"Pionowa lista w rogu lub kompaktowy pasek w jednej linii."),
                          layouts, settings_.hud_layout);
                add({Id::hud_label_colors, Control::toggle, tr(L"Kolorowe etykiety"),
                    tr(L"Osobne kolory etykiet FPS, CPU, GPU, RAM i VRAM."), {}, settings_.hud_label_colors});
                const int percent = std::clamp(settings_.hud_size, 50, 100);
                add({Id::hud_size, Control::slider, tr(L"Rozmiar widgetu"),
                    tr(L"Skala okna widgetu na ekranie gry (50–100%)."),
                    std::to_wstring(percent) + L"%", false, (percent - 50) / 50.0f});
#ifdef _WIN32
                static constexpr std::array<const wchar_t*, 2> sources{trKey(L"Automatycznie (Afterburner, gdy działa)"), trKey(L"Tylko czujniki Windows")};
                choiceRow(Id::cpu_temp_source, tr(L"Źródło temperatury CPU"),
                          tr(L"Czujniki Windows lub odczyt z MSI Afterburner (bez wstrzykiwania)."),
                          sources, settings_.cpu_temp_source);
#endif
            }
            // Outside Windows from the game's start: MangoHud's on Linux, DXMT's on macOS.
            section(tr(L"Limiter klatek"));
            Row limiter{Id::fps_limiter, Control::toggle, tr(L"Limiter klatek"),
#ifdef _WIN32
                tr(L"Równo rozkłada klatki w grach DX10–12 (pomija gry z anti-cheat).")};
#elif defined(__APPLE__)
                tr(L"Tylko gry Windows na DXMT, od następnego uruchomienia. Inne mają limit w swoich ustawieniach.")};
#else
                tr(L"Limit MangoHud, od następnego uruchomienia gry z Launchme.")};
#endif
            limiter.checked = settings_.fps_limiter;
            add(std::move(limiter));
            if (settings_.fps_limiter) {
                static constexpr int limits[] = {0, 30, 40, 45, 60, 72, 90, 120, 144, 165, 240};
                Row global{Id::fps_limit, Control::choice, tr(L"Limit globalny"), tr(L"Dla każdej gry bez własnego limitu.")};
                for (const int limit : limits) {
                    global.choices.push_back({limit ? std::to_wstring(limit) + L" FPS" : std::wstring(tr(L"Bez limitu"))});
                    if (limit == settings_.fps_limit) global.choice = static_cast<int>(global.choices.size()) - 1;
                }
                if (std::find(std::begin(limits), std::end(limits), settings_.fps_limit) == std::end(limits)) {
                    global.choices.push_back({std::to_wstring(settings_.fps_limit) + L" FPS"});
                    global.choice = static_cast<int>(global.choices.size()) - 1;
                }
                global.value = global.choices[global.choice].label;
                add(std::move(global));
#ifndef __APPLE__ // Metal keeps an even pace, always.
                {
                    static constexpr std::array<const wchar_t*, 2> modes{trKey(L"Równe klatki (smooth)"), trKey(L"Niskie opóźnienie (adaptacyjny)")};
                    choiceRow(Id::fps_limit_mode, tr(L"Tryb limitera"),
                              tr(L"Równe klatki: najstabilniejsze tempo. Niskie opóźnienie: szybsza reakcja."),
                              modes, settings_.fps_limit_mode);
                }
#endif
#ifdef _WIN32
                add({Id::fps_badges, Control::toggle, tr(L"Plakietki limitera"),
                    tr(L"Pokazuje LIMIT i aktywny tryb na widgecie w grze."), {}, settings_.fps_badges});
                add({Id::fps_limit_precise, Control::toggle, tr(L"Dokładne wygładzanie"),
                    tr(L"Aktywne czekanie ostatnich milisekund — najrówniejsze klatki kosztem CPU."),
                    {}, settings_.fps_limit_precise});
                add({Id::fps_limiter_status, Control::action, tr(L"Gra na pierwszym planie"), limiterStatus(), L""});
#endif
                // Games with their own limit, and the one in front, whatever it has.
                std::vector<std::string> keys;
                for (const auto& [game, limit] : settings_.fps_game_limits) { (void)limit; keys.push_back(game); }
                if (overlay_snapshot_.target && std::find(keys.begin(), keys.end(), overlay_snapshot_.target->key) == keys.end())
                    keys.push_back(overlay_snapshot_.target->key);
                if (!keys.empty()) section(tr(L"Limity gier"));
                for (const auto& game : keys) {
                    Row row{Id::fps_game_limit, Control::choice, libraryGameName(game), tr(L"Własny limit tej gry zamiast globalnego.")};
                    row.key = game;
                    row.choices.push_back({tr(L"Jak globalny")});
                    row.choices.push_back({tr(L"Bez limitu")});
                    for (const int limit : limits) if (limit) row.choices.push_back({std::to_wstring(limit) + L" FPS"});
                    const auto own = settings_.fps_game_limits.find(game);
                    row.choice = 0;
                    if (own != settings_.fps_game_limits.end()) {
                        const auto at = std::find(std::begin(limits), std::end(limits), own->second);
                        if (at != std::end(limits)) row.choice = 1 + static_cast<int>(at - std::begin(limits)); // 0 -> "Bez limitu".
                        else { row.choices.push_back({std::to_wstring(own->second) + L" FPS"}); row.choice = static_cast<int>(row.choices.size()) - 1; }
                    }
                    row.value = row.choices[row.choice].label;
                    add(std::move(row));
                }
            }
            break;
        }
        if (settings_state_.at(Page::dualsense)) {
            if (!dualsense_.status || dualsense_.status->supported) {
                section(L"Bluetooth (BT+)");
                // DualSense over Bluetooth as a virtual USB pad (dualsense_bt.cpp).
                const auto& status = dualsense_.status;
                add({Id::dualsense_bt, Control::toggle, tr(L"DualSense przez Bluetooth"), dualSenseRowDescription(), {},
                     settings_.dualsense_bt_bridge});
                if (settings_.dualsense_bt_bridge || (status && status->installed()))
                    add({Id::dualsense_bt_speaker, Control::toggle, tr(L"Głośnik w kontrolerze DualSense"),
                         tr(L"Dźwięk gry w głośniku lub słuchawkach pada przez Bluetooth."), {},
                         settings_.dualsense_bt_speaker});
                if (settings_.dualsense_bt_bridge || (status && status->installed())) {
                    Row haptics{Id::dualsense_bt_haptics, Control::choice, tr(L"Siła haptyki DualSense"),
                                tr(L"Przez Bluetooth. 100%: tak jak w grze.")};
                    for (const int percent : dualsense_haptics_gains) haptics.choices.push_back({std::to_wstring(percent) + L"%"});
                    haptics.choice = std::clamp(static_cast<int>(std::find(dualsense_haptics_gains.begin(), dualsense_haptics_gains.end(),
                                                                           settings_.dualsense_bt_haptics) - dualsense_haptics_gains.begin()),
                                                0, static_cast<int>(dualsense_haptics_gains.size()) - 1);
                    haptics.value = haptics.choices[haptics.choice].label;
                    add(std::move(haptics));
                    add({Id::dualsense_bt_mic, Control::toggle, tr(L"Mikrofon w kontrolerze DualSense"),
                         tr(L"Dla aplikacji, które korzystają z jego wejścia USB."), {},
                         settings_.dualsense_bt_mic});
                }
                if (status && status->supported && (!status->installed() || !status->bridge))
                    add({Id::dualsense_bt_setup, Control::action, tr(L"Sterowniki DualSense przez Bluetooth"),
                         status->detail.empty() ? std::wstring(tr(L"Jednorazowa instalacja sterowników systemowych.")) : tr(status->detail),
                         status->driver && status->hider ? tr(L"Napraw") : tr(L"Zainstaluj")});
                else if (status && status->reboot_pending)
                    add({Id::dualsense_bt_setup, Control::action, tr(L"Sterowniki DualSense przez Bluetooth"),
                         tr(L"Wymaga restartu komputera."), tr(L"Uruchom ponownie")});
            }
            section(tr(L"Światło pada"));
            add({Id::dualsense_game_light, Control::toggle, tr(L"Światło w kolorach gry"),
                 tr(L"Pad z kolorem „Auto” świeci barwą okładki wybranej gry."), {}, settings_.dualsense_game_light});
            section(tr(L"Mody DSX"));
            add({Id::dualsense_dsx_udp, Control::toggle, tr(L"Odbiornik modów DSX (UDP 6969)"),
                 dualSenseDsxDescription(), {}, settings_.dualsense_dsx_udp});
            break;
        }
        // Gallery: every pad with its picture (downloaded or drawn), battery and Bluetooth action.
        section(tr(L"Połączone"));
        Row pads{Id::controller_pads, Control::pads, tr(L"Kontrolery")};
        const auto& list = settings_devices_ready_ && settings_device_panel_ == devices::Panel::controllers ? settings_devices_.controllers : connected_pads_;
        for (const auto& pad : list) {
            Tile tile;
            tile.caption = devices::connectionBadge(pad);
            tile.timing = pad.timing;
            tile.title = devices::shortName(pad.name);
            tile.picture = pad.picture;
            tile.connected = pad.connected;
            tile.battery = pad.connected ? pad.battery : std::nullopt;
            tile.led_color = pad.led_color;
            tile.player_index = pad.player_index;
            tile.charging = pad.charging;
            tile.value = pad.connected ? devices::batteryLabel(pad) : std::wstring(pad.radio_off ? tr(L"wyłączony") : tr(L"Rozłączono"));
            tile.key = pad.bluetooth_id;
            tile.pad_id = pad.id;
            if (pad.connected && devices::dualSenseFamily(pad.picture)) {
                tile.action = tile.caption == L"BT+" ? tr(L"Opcje BT+")
                            : tile.caption == L"USB+" ? tr(L"Opcje USB+")
                            : tr(L"Opcje");
            }
            else if (!pad.bluetooth_id.empty()) tile.action = pad.connected ? tr(L"Rozłącz") : tr(L"Połącz");
            else if (pad.connection == L"Bluetooth LE" || pad.radio_off) tile.action = tr(L"Ustawienia"); // Windows' Bluetooth settings.
            pads.tiles.push_back(std::move(tile));
        }
        Tile pair;
        pair.pair = true;
        pair.title = tr(L"Sparuj kontroler");
        pair.caption = L"Bluetooth";
        pair.value = list.empty() && settings_devices_ready_ ? std::wstring(tr(L"Brak kontrolerów")) : std::wstring{};
        pair.action = tr(L"Sparuj");
        pads.tiles.push_back(std::move(pair));
        add(std::move(pads));
        add({Id::pad_monitor, Control::action, tr(L"Tester kontrolera"),
             tr(L"Sprawdź przyciski, drążki i spusty aktywnego pada."), tr(L"Testuj")});
        section(tr(L"Wspólne granie"));
        {
            Row two{Id::two_pads_category, Control::choice, tr(L"Gdy połączysz dwa pady"),
                    tr(L"Launchme sam pokazuje tę kolekcję: przy starcie i po podłączeniu drugiego pada.")};
            const auto choices = twoPadsChoices();
            for (size_t i = 0; i < choices.size(); ++i) {
                if (choices[i].first == settings_.two_pads_category) two.choice = static_cast<int>(i);
                two.choices.push_back({choices[i].second});
            }
            two.value = two.choices[static_cast<size_t>(two.choice)].label;
            add(std::move(two));
            static constexpr std::array<const wchar_t*, 2> places{trKey(L"Ekran główny"), trKey(L"Biblioteka")};
            if (settings_.two_pads_category != "off")
                choiceRow(Id::two_pads_library, tr(L"Gdzie ją pokazać"), tr(L"Na ekranie głównym albo jako otwarta biblioteka (tryb TV)."),
                          places, settings_.two_pads_library ? 1 : 0);
        }
        section(tr(L"Sterowanie i nakładka"));
        add({Id::pad_cursor, Control::toggle, tr(L"Kursor na padzie (L3 + R3)"),
            tr(L"Lewa gałka: ruch, R2: klik, L2: wstecz."),
            {}, settings_.pad_cursor});
#ifndef _WIN32
        add({Id::guide_overlay, Control::toggle, tr(L"Guide wraca z gry"),
            tr(L"Guide lub PS w trakcie gry pokazuje Launchme."),
            {}, settings_.guide_overlay});
#else
        add({Id::guide_overlay, Control::toggle, tr(L"Nakładka w grze"),
            tr(L"Widżety, menu i ustawienia nad grą w oknie lub bez ramek."),
            {}, settings_.guide_overlay});
        if (settings_.guide_overlay) {
            choiceRow(Id::overlay_key, tr(L"Skrót klawiaturowy nakładki"),
                      tr(L"Otwiera nakładkę z klawiatury, gdy gra jest aktywna."),
                      overlay_keys, static_cast<int>(settings_.overlay_key));
            choiceRow(Id::overlay_pad, tr(L"Skrót na padzie nakładki"),
                      tr(L"Guide / PS lub kombinacja przycisków otwierająca nakładkę."),
                      overlay_pads, static_cast<int>(settings_.overlay_pad));
            choiceRow(Id::overlay_style, tr(L"Styl nakładki"),
                      tr(L"Kółka albo szklany pasek z FPS."),
                      overlay_styles, static_cast<int>(settings_.overlay_style));
            choiceRow(Id::device_menu, tr(L"Menu kontrolerów i dźwięku"),
                      tr(L"Małe nad paskiem albo na pełnym ekranie."),
                      device_menus, static_cast<int>(settings_.device_menu));
            add({Id::overlay_studio, Control::action, tr(L"Wygląd nakładki"),
                 tr(L"Styl i skróty nakładki z podglądem, w Dostosuj wygląd."), tr(L"Dostosuj")});
        }
#endif
        // The Widżety's Discord tile: Discord's own client, or another one picked here (Vesktop, Legcord…).
        add({Id::discord_program, Control::action, tr(L"Discord w Widżetach"),
             settings_.discord_program.empty() ? std::wstring(tr(L"Domyślny Discord lub inny klient (np. Vesktop, Legcord)."))
                                               : tr(L"Kafel otwiera: ") + settings_.discord_program.wstring(),
             settings_.discord_program.empty() ? tr(L"Wybierz program") : tr(L"Zmień")});
        if (!settings_.discord_program.empty())
            add({Id::discord_program_reset, Control::action, tr(L"Discord w Widżetach: zwykły Discord"),
                 tr(L"Kafel znów otwiera Discorda, PTB lub Canary."), tr(L"Przywróć")});
        section(tr(L"Granie i wydajność"));
#ifdef __APPLE__
        pageRow(Page::launching, tr(L"Uruchamianie"), tr(L"Domyślna akcja gry."),
#else
        pageRow(Page::launching, tr(L"Uruchamianie i mody"), tr(L"Domyślna akcja gry oraz mody gier."),
#endif
                tr(accept_actions[std::clamp(static_cast<size_t>(settings_.accept_action), size_t{0}, accept_actions.size() - 1)]));
        pageRow(Page::fps_limiter, tr(L"FPS i limiter"),
                tr(L"Widget FPS, wykres czasu klatek i limiter klatek."),
                settings_.fps_limiter && settings_.fps_limit ? std::to_wstring(settings_.fps_limit) + L" FPS" :
                settings_.game_fps ? std::wstring(tr(L"Widget włączony")) : std::wstring(tr(L"Wyłączony")));
        add({Id::quick_resume, Control::toggle, tr(L"Szybkie wznawianie"),
            tr(L"Wstrzymaj grę w jej menu i wróć później (gry online mogą się rozłączyć)."), {}, settings_.quick_resume});
        section(tr(L"Zaawansowane"));
        add({Id::steam_controller, Control::toggle, tr(L"Steam Controller bez Steam"),
            tr(L"Obsługa HID dla Steam Controllera (2026), gdy Steam nie działa."), {},
            settings_.steam_controller});
        pageRow(Page::dualsense, L"DualSense",
                tr(L"Bluetooth, głośnik, haptyka, mikrofon i mody DSX."),
                dualSensePageSummary());
        break;
    }
    case settings_ui::Category::plugins:
        pluginSettingsRows();
        break;
    case settings_ui::Category::companion:
        companionOllamaLook(); // Its models and memory, when that page is open.
        companionAssetsCheck(); // What "Zaktualizuj" can offer: companion-assets.json, once a run.
        for (auto& row : companionSettingsRows()) add(std::move(row)); // Her rows bring their own sections.
        break;
    case settings_ui::Category::saves:
        for (auto& row : saveCenterRows()) add(std::move(row)); // They bring their own sections.
        break;
    case settings_ui::Category::profiles:
        for (auto& row : profileSettingsRows()) add(std::move(row));
        break;
    case settings_ui::Category::system: {
        if (transferPage()) {
            transferMeasure(); // The parts' sizes, once.
            for (auto& row : transferSettingsRows()) add(std::move(row)); // They bring their own sections.
            break;
        }
        if (storagePage()) {
            storageMeasure(false); // Manifest sizes + cached non-manifest folders.
            for (auto& row : storageSettingsRows()) add(std::move(row));
            break;
        }
        if (settings_state_.at(Page::performance)) {
            add({Id::low_memory, Control::toggle, tr(L"Tryb niskiego zużycia RAM"),
                tr(L"Mniejszy cache grafik i zwalnianie pamięci w trakcie gry."),
                {}, settings_.low_memory});
#ifdef _WIN32 // Elsewhere artwork stays BGRA (neither GPU port takes block-compressed textures).
            add({Id::texture_compression, Control::toggle, tr(L"Kompresja grafik (BC1)"),
                tr(L"Okładki zajmują do 8× mniej VRAM, z minimalną utratą jakości."),
                {}, settings_.texture_compression});
            // Direct2D's Gaussian shadow, blur and saturation effects (src/ui/effects_renderer.cpp).
            add({Id::hq_effects, Control::toggle, tr(L"Efekty wysokiej jakości"),
                tr(L"Miękkie cienie i mocniej rozmyte szkło. Bardziej obciąża GPU."),
                {}, settings_.hq_effects});
#endif
            add({Id::background_yield, Control::toggle, tr(L"Oszczędzaj zasoby za grą"),
                tr(L"Przy grze na pełnym ekranie launcher zwalnia i pauzuje wideo."),
                {}, settings_.background_yield});
            break;
        }
        if (settings_state_.at(Page::phone)) { phoneSettingsRows(); break; }
        if (settings_state_.at(Page::achievements)) { achievementSettingsRows(); break; }
        if (settings_state_.at(Page::sunshine)) {
            add({Id::sunshine_enabled, Control::toggle, tr(L"Integracja Sunshine / Apollo"),
                sunshine_syncing_ ? std::wstring(tr(L"Synchronizacja z hostem…"))
                                  : (!sunshine_status_.empty() ? sunshine_status_
                                                               : std::wstring(tr(L"Dodaje Launchme do Sunshine/Apollo. Pojedyncze gry dodasz we Właściwościach gry."))),
                {}, settings_.sunshine_enabled});
            add({Id::sunshine_url, Control::text, tr(L"Adres Sunshine / Apollo"),
                tr(L"Np. https://127.0.0.1:47990."),
                settings_.sunshine_url.empty() ? std::wstring(L"https://127.0.0.1:47990") : settings_.sunshine_url});
            add({Id::sunshine_user, Control::text, tr(L"Użytkownik Sunshine / Apollo"),
                tr(L"Nazwa konta w panelu webowym Sunshine lub Apollo."),
                settings_.sunshine_user.empty() ? std::wstring(tr(L"Brak")) : settings_.sunshine_user});
            add({Id::sunshine_password, Control::secret, tr(L"Hasło Sunshine / Apollo"),
                tr(L"Zapisywane w postaci zaszyfrowanej."),
                userSecret(L"SUNSHINE_PASSWORD", L"sunshine_password.txt").empty() ? std::wstring(tr(L"Brak")) : std::wstring(tr(L"Zapisane"))});
            break;
        }
        if (settings_state_.at(Page::system_updates)) {
            {
                const auto [title, help, button] = updateRow();
                add({Id::update, Control::action, title, help, button});
            }
            add({Id::update_check, Control::toggle, tr(L"Sprawdzaj aktualizacje"),
                tr(L"Powiadamia o nowych wydaniach na GitHubie."), {}, settings_.update_check});
            {
                Row channel{Id::update_channel, Control::choice, tr(L"Kanał aktualizacji"),
                    betaChannel() ? tr(L"Beta: nowości wcześniej, czasem z błędami. Na stabilny wrócisz z kolejnym stabilnym wydaniem.") : tr(L"Stabilny: sprawdzone wydania. Beta dostaje nowości wcześniej.")};
                channel.choices = {{tr(L"Stabilny")}, {tr(L"Beta")}};
                channel.choice = betaChannel();
                channel.value = channel.choices[static_cast<size_t>(channel.choice)].label;
                add(std::move(channel));
            }
            break;
        }
        if (settings_state_.at(Page::system_window)) {
            add({Id::autostart, Control::toggle, tr(L"Uruchamiaj z systemem Windows"),
                settings_.close_to_tray ? tr(L"Po zalogowaniu (okno desktopowe czeka w zasobniku).")
                                        : tr(L"Po zalogowaniu (okno desktopowe startuje zminimalizowane)."),
                {}, settings_.autostart});
            // The notification area (src/app/tray.cpp).
            add({Id::close_to_tray, Control::toggle, tr(L"Zamknięcie okna chowa do zasobnika"),
                L"",
                {}, settings_.close_to_tray});
            add({Id::hide_while_playing, Control::toggle, tr(L"Chowaj do zasobnika podczas gry"),
                tr(L"Ukrywa launcher z paska zadań i Alt+Tab, gdy działa gra."),
                {}, settings_.hide_while_playing});
            break;
        }
        if (settings_state_.at(Page::system_notifications)) {
            {
                const size_t unread = notification_center_.unreadCount();
                const size_t total = notification_center_.items.size();
                const std::wstring value = unread > 0 ? counts::fresh(unread)
                                         : total > 0 ? std::to_wstring(total)
                                                     : std::wstring(tr(L"Otwórz"));
                add({Id::notifications_open, Control::action, tr(L"Centrum powiadomień"),
                     tr(L"Powiadomienia z tej sesji."), value});
            }
            add({Id::notifications_dnd, Control::toggle, tr(L"Nie przeszkadzać podczas gry"),
                tr(L"W trakcie gry powiadomienia trafiają po cichu do Centrum powiadomień."),
                {}, settings_.notifications_dnd});
            pageRow(Page::achievements, tr(L"Osiągnięcia"), tr(L"Karta nad grą, jej miejsce i dźwięk, źródła oraz trwała kopia zdobytych."),
                    settings_.achievement_cards ? tr(L"Włączone") : tr(L"Wyłączone"));
            break;
        }
        if (settings_state_.at(Page::system_remote)) {
            if (profileAllows(profiles::Action::phone))
                pageRow(Page::phone, tr(L"Telefon"), tr(L"Biblioteka, pilot i klawiatura w przeglądarce telefonu."), settings_.phone ? tr(L"Włączone") : tr(L"Wyłączone"));
            pageRow(Page::sunshine, L"Sunshine / Apollo", tr(L"Granie na innym urządzeniu przez Moonlight."), settings_.sunshine_enabled ? tr(L"Włączone") : tr(L"Wyłączone"));
            break;
        }
        if (settings_state_.at(Page::system_features)) {
            add({Id::glance, Control::toggle, L"Glance",
                tr(L"Nowości i premiery na ekranie głównym (G lub R2/RT)."), {}, settings_.glance});
            add({Id::store_hub, Control::toggle, tr(L"Launchery, promocje i recompy w Sklepach"),
                tr(L"Launchery, promocje i darmowe gry oraz porty gier z konsol."),
                {}, settings_.store_hub});
            break;
        }
        if (settings_state_.at(Page::system_help)) {
            // The version, and the folder with the logs and crash reports a user can send.
            add({Id::about, Control::action, L"Launchme " + diagnostics::version(),
                tr(L"Dane i raporty awarii (crashes): ") + userConfigDirectory().wstring(), tr(L"Otwórz folder")});
            add({Id::logs, Control::action, tr(L"Logi"),
                tr(L"Launchme z 3 dni oraz włączone logi gier."),
                tr(L"Folder logów")});
            add({Id::discord, Control::action, L"Discord",
                tr(L"Pytania, pomysły i nowości: serwer społeczności Launchme."), tr(L"Otwórz")});
            // The first run of both faces: Tryb TV's walkthrough (tour.cpp) and the desktop window's first steps
            // (getting_started.cpp). The reset of both comes last on the page.
            if (!desktop_mode_)
                add({Id::tour, Control::action, tr(L"Przewodnik"),
                    tr(L"Panele, menu gry, wybór układu i pierwsze kroki."), tr(L"Pokaż")});
            add({Id::start_reset, Control::action, tr(L"Zresetuj wprowadzenie"),
                desktop_mode_ ? tr(L"Pierwsze kroki wrócą na pasek boczny, a Tryb TV zacznie od przewodnika.")
                              : tr(L"Przewodnik zacznie się teraz, a pierwsze kroki wrócą też do okna desktopowego."), tr(L"Zresetuj")});
            break;
        }
        {
            Row language{Id::language, Control::choice, tr(L"Język"), L""};
            language.choices = {{tr(L"Systemowy")}, {L"Polski"}, {L"English"}, {L"Português (Brasil)"}, {L"Español"}, {L"Deutsch"}, {L"Français"}};
            language.choice = std::clamp(static_cast<int>(settings_.language), 0, 6);
            language.value = language.choices[language.choice].label;
            add(std::move(language));
        }
        pageRow(Page::system_updates, tr(L"Aktualizacje"), {}, diagnostics::version());
        add(storageSummaryRow());
        {
            Row limit{Id::download_limit, Control::choice, tr(L"Limit prędkości pobierania"), tr(L"Gry i narzędzia pobierane przez launchme, razem. Steam ma własny limit w swoich ustawieniach.")};
            limit.choice = 0;
            for (size_t i = 0; i < download_limits.size(); ++i) {
                limit.choices.push_back({download_limits[i] ? std::to_wstring(download_limits[i]) + L" MB/s" : std::wstring(tr(L"Bez limitu"))});
                if (download_limits[i] == settings_.download_limit) limit.choice = static_cast<int>(i);
            }
            limit.value = limit.choices[static_cast<size_t>(limit.choice)].label;
            add(std::move(limit));
        }
        pageRow(Page::system_window, tr(L"Uruchamianie i okno"), {}, {});
        pageRow(Page::system_notifications, tr(L"Powiadomienia i osiągnięcia"), {}, {});
        pageRow(Page::performance, tr(L"Wydajność"), tr(L"Pamięć, efekty i praca w tle."), {});
        pageRow(Page::system_remote, tr(L"Dostęp zdalny"), tr(L"Telefon"), L"Sunshine / Apollo");
        pageRow(Page::system_features, tr(L"Integracje"), L"Glance", tr(L"Sklepy"));
        pageRow(Page::transfer, tr(L"Kopia i przenoszenie"),
                tr(L"Ustawienia, biblioteka i grafiki; także import z Playnite."),
                transfer_.restart_ready ? std::wstring(tr(L"Import gotowy")) : std::wstring{});
        pageRow(Page::system_help, tr(L"Pomoc i informacje"), {}, {});
        break;
    }
    }
    // A page closed while its rows were built (its plugin or its last game went away): the parent's
    // rows are here, focused on the row the page was opened from.
    if (settings_state_.reopen) {
        selected_row = std::move(settings_state_.reopen); reopened = true;
        settings_state_.reopen.reset();
        settings_rows_page_ = settingsPage();
    }
    profileFilterSettings(settings_rows_);
    if (selected_row) {
        const auto found = std::find_if(settings_rows_.begin(), settings_rows_.end(), [&](const Row& row) { return selected_row->matches(row); });
        if (found != settings_rows_.end()) settings_state_.selected[settings_state_.category] = static_cast<int>(found - settings_rows_.begin());
        else if (!reopened) {
            // A removed folder/game: stay at the same place in the list rather than jumping to the top;
            // a platform page that lost its row (signed out) starts again at its first row.
            if (settings_state_.platform() && selected_row->key.empty()) settings_state_.selected[settings_state_.category] = 0;
            settings_state_.editing = false;
        }
    }
    if (!settings_rows_.empty() && tiled(settings_rows_[std::clamp(settings_state_.row(), 0, static_cast<int>(settings_rows_.size()) - 1)].control)) {
        const auto& tiles = settings_rows_[std::clamp(settings_state_.row(), 0, static_cast<int>(settings_rows_.size()) - 1)].tiles;
        settings_state_.tile = std::clamp(settings_state_.tile, 0, std::max(0, static_cast<int>(tiles.size()) - 1));
    }
    if (settings_confirm_id_) {
        for (auto& row : settings_rows_)
            if (row.id == *settings_confirm_id_ && row.key == settings_confirm_key_) row.value = tr(L"Potwierdź");
    }
    settings_state_.clamp(static_cast<int>(settings_rows_.size()));
    attachSettingsHero();
    renderer_.fitSettingsDescriptions(settings_rows_, settings_state_, desktop_mode_); // Heights before scrolling to the row.
    ensureSettingVisible();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
