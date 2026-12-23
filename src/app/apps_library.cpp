// Aplikacje: the programs that stand in the library beside the games (src/library/apps.hpp). Found and checked on a
// worker; the player's choice is apps.json. They have a row of their own on the home screen, a section in the desktop
// window, favourites, collections and the search; they stay out of Wszystkie gry, the recent rows, statistics and
// everything looked up for games. Starting one opens it, as from the system.
#include "launcher.hpp"
#include "../library/apps.hpp"
#include "../library/custom_games.hpp"
#include "../platform/program_files.hpp"
#include "../store/launchers.hpp"

using namespace settings_ui;

namespace {
std::filesystem::path appsFile() { return userConfigDirectory() / L"apps.json"; }
}

bool Launcher::appsShown() const { return settings_.enabled_pc_sources.contains(sourceSlug(GameSource::app)); }

void Launcher::loadApps() {
    app_choice_ = apps::load(appsFile());
    refreshApps();
}

// Every known program and the added ones' files, off the UI thread: both may stand on slow or missing drives.
void Launcher::refreshApps() {
    if (!appsShown() && !(settingsOpen() && settings_state_.platform() == GameSource::app)) return;
    const auto generation = ++apps_generation_;
    apps_looking_ = true;
    work_.start([alive = alive_, hwnd = hwnd_, generation, probe_of = launcher_probe_, added = app_choice_.added, config = userConfigDirectory()] {
        const auto probe = probe_of ? probe_of() : launchers::systemProbe(config);
        auto found = apps::detect(probe);
        std::set<std::string> missing;
        for (const auto& app : added) if (probe.exists && !probe.exists(app.path)) missing.insert(app.id);
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, found = std::move(found), missing = std::move(missing)](Launcher& app) mutable {
            if (generation != app.apps_generation_) return;
            app.apps_looking_ = false;
            const bool same = app.apps_known_ && app.apps_found_ == found && app.apps_missing_ == missing;
            app.apps_known_ = true;
            app.apps_found_ = std::move(found);
            app.apps_missing_ = std::move(missing);
            if (!same) app.applyApps();
            else if (app.settingsOpen()) app.buildSettingsRows();
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

std::vector<Game> Launcher::appLibrary() const {
    std::vector<Game> games;
    if (!appsShown()) return games;
    for (const auto& app : apps_found_) if (apps::shown(app_choice_, app)) games.push_back(apps::makeGame(app));
    for (const auto& app : app_choice_.added) games.push_back(apps::makeGame(app, !apps_missing_.contains(app.id)));
    return games;
}

// Wszystkie gry: the public library without the apps.
std::vector<Game> Launcher::collapsedLibrary() const {
    if (std::none_of(public_library_.begin(), public_library_.end(), appEntry))
        return versions_.collapse(public_library_, library_state_.preferred_versions, library_state_.first_seen);
    std::vector<Game> games;
    games.reserve(public_library_.size());
    std::copy_if(public_library_.begin(), public_library_.end(), std::back_inserter(games), [](const Game& game) { return !appEntry(game); });
    return versions_.collapse(games, library_state_.preferred_versions, library_state_.first_seen);
}

// The list changed: the shelves and the visible screen again, the focus kept by identity.
void Launcher::applyApps() {
    const auto selected_key = cards_.empty() ? std::string{} : library_view::selectionKey(cards_[selected_].game);
    const auto category_id = categories_.empty() ? std::string{} : categories_[category_].id;
    buildShelves();
    const auto category = std::find_if(categories_.begin(), categories_.end(), [&](const Category& entry) { return entry.id == category_id; });
    if (category != categories_.end()) category_ = static_cast<size_t>(category - categories_.begin());
    if (settingsOpen()) buildSettingsRows();
    if (screen_ == ScreenMode::search) updateSearch();
    else if (screen_ == ScreenMode::shelves || screen_ == ScreenMode::library) {
        rebuildCards();
        if (homeUntouched()) focusCard(0, false);
        else if (const auto found = findCard(selected_key, true)) focusCard(*found, library_controls_.focus < 0);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::saveApps(apps::Choice next) {
    if (!apps::save(next, appsFile())) {
        showNotification(NotificationKind::error, tr(L"Nie udało się zapisać listy aplikacji"), appsFile().wstring());
        return false;
    }
    app_choice_ = std::move(next);
    applyApps();
    return true;
}

// A program of its own process: no session, no play time, Launchme stays where it was.
void Launcher::openApp(const Game& game) {
    if (!game.installed || !game.play_action) { showNotification(NotificationKind::error, tr(L"Brak pliku"), game.name); navigationBoundary(); return; }
    if (execute_(hwnd_, game.play_action) <= 32) showNotification(NotificationKind::error, tr(L"Nie można uruchomić aplikacji"), game.name);
    else audio_.launch();
}

// Usuń z biblioteki: a found one is only no longer shown, an added one loses its entry; Cofnij brings either back.
void Launcher::removeApp(const Game& game) {
    if (!appEntry(game)) return;
    dismissMenu();
    const auto before = app_choice_;
    auto next = app_choice_;
    const auto name = game.name;
    const auto key = game.source_id;
    if (!std::erase_if(next.added, [&](const apps::Added& app) { return app.id == key; })) next.shown[key] = false;
    if (!saveApps(std::move(next))) return;
    audio_.context();
    showUndo(tr(L"Usunięto z biblioteki"), name, [this, before] { saveApps(before); refreshApps(); });
}

void Launcher::addApp() {
    file_browser::Request request;
    request.title = tr(L"Wybierz aplikację");
    request.extensions = program_files::extensions();
    request.programs = true;
    request.filter_label = tr(L"Programy i skróty");
    request.all_files_option = true;
    if (pick_path_) { addApp(pick_path_(hwnd_, false, {})); return; } // Tests: an injected picker answers at once.
    openFileBrowser(std::move(request), [this](const std::filesystem::path& picked) { addApp(picked); });
}

void Launcher::addApp(const std::filesystem::path& picked) {
    if (picked.empty()) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
    const auto refuse = [&](const wchar_t* reason) { showNotification(NotificationKind::error, reason, picked.wstring()); };
    auto next = app_choice_;
    // One of the found ones: switched on instead of listed twice.
    if (const auto found = std::find_if(apps_found_.begin(), apps_found_.end(), [&](const apps::Found& app) { return app.program == picked; }); found != apps_found_.end())
        next.shown[found->id] = true;
    else {
        if (std::any_of(next.added.begin(), next.added.end(), [&](const apps::Added& app) { return app.path == picked; })) { refuse(tr(L"Ta aplikacja jest już dodana")); return; }
        apps::Added app{custom_games::newId({}), apps::nameOf(picked), picked, {}};
        if (next.added.size() >= apps::max_added || !apps::valid(app)) { refuse(tr(L"Nie można dodać tej aplikacji")); return; }
        next.added.push_back(std::move(app));
    }
    if (settings_.enabled_pc_sources.insert(sourceSlug(GameSource::app)).second) settingsChanged(true);
    if (!saveApps(std::move(next))) return;
    audio_.context();
    refreshApps();
}

std::wstring Launcher::appsSummary() const {
    if (!appsShown()) return tr(L"Discord, Spotify, odtwarzacze i launchery obok gier");
    const auto apps = appLibrary();
    if (apps.empty()) return tr(L"Discord, Spotify, odtwarzacze i launchery obok gier");
    std::wstring names;
    for (size_t i = 0; i < apps.size() && i < 3; ++i) names += (i ? L", " : L"") + apps[i].name;
    return apps.size() > 3 ? names + L" +" + std::to_wstring(apps.size() - 3) : names;
}

void Launcher::appsSettingsRows() {
    const auto add = [&](Row row) { row.source = GameSource::app; settings_rows_.push_back(std::move(row)); };
    add({Id::app_add, Control::action, tr(L"Dodaj aplikację"), tr(L"Program z dysku. Logo i kolor dobiorą się same, okładkę zmienisz w menu kafla."), tr(L"Dodaj")});
    bool first = true;
    for (const auto& found : apps_found_) {
        Row row{Id::app_found, Control::toggle, found.name, {}, {}, apps::shown(app_choice_, found)};
        row.key = found.id; row.app = found.id;
        if (std::exchange(first, false)) row.section = tr(L"Znalezione na tym komputerze");
        add(std::move(row));
    }
    if (apps_found_.empty()) {
        Row row{Id::app_scan, Control::action, tr(L"Znalezione na tym komputerze"), apps_looking_ ? tr(L"Szukam…") : tr(L"Nie znaleziono znanych aplikacji."), tr(L"Szukaj")};
        add(std::move(row));
    }
    first = true;
    for (const auto& app : app_choice_.added) {
        auto description = app.path.wstring();
        if (apps_missing_.contains(app.id)) description = tr(L"Brak pliku") + (L" · " + description);
        Row row{Id::app_added, Control::action, app.name, std::move(description), tr(L"Usuń")};
        row.key = app.id; row.app = text_encoding::utf8Lenient(app.name);
        if (std::exchange(first, false)) row.section = tr(L"Dodane ręcznie");
        add(std::move(row));
    }
}

bool Launcher::appsSettingsActivate(const Row& row) {
    if (row.source != GameSource::app) return false;
    switch (row.id) {
    case Id::app_add: addApp(); return true;
    case Id::app_scan: refreshApps(); buildSettingsRows(); audio_.context(); return true;
    case Id::app_found: {
        auto next = app_choice_;
        const auto key = row.key; // The rows are built again below.
        next.shown[key] = !row.checked;
        if (saveApps(std::move(next))) audio_.context();
        return true;
    }
    case Id::app_added: {
        const auto app = std::find_if(app_choice_.added.begin(), app_choice_.added.end(), [&](const apps::Added& item) { return item.id == row.key; });
        if (app != app_choice_.added.end()) removeApp(apps::makeGame(*app, true));
        return true;
    }
    default: return false;
    }
}
