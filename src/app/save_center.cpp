// Zapisy (Settings → Zapisy): every game's save backups in one place. A worker reads Ludusavi's backups
// (`backups --api`), Launchme's own of emulated games and whole emulators (src/library/save_snapshots.hpp)
// and each emulator's save folders (src/library/emulator_saves.hpp); the rows are in save_center_rows.cpp.
// Here: that reading, a game's state of protection (Ludusavi, Launchme, Steam Cloud, Aurelia), which
// emulator runs a game, and the rows' actions.
#include "launcher.hpp"
#include "save_center_internal.hpp"
#include "../library/emulators.hpp"
#include "../library/search.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/text_encoding.hpp"

using namespace settings_ui;
using save_center::emulatorGame;

bool Launcher::savesPage() const { return settings_state_.category == static_cast<int>(settings_ui::Category::saves); }

void Launcher::saveCenterLoad(bool force) {
    if (saves_.loading) { saves_.again |= force; return; }
    if (saves_.loaded && !force) return;
    saves_.loading = true;
    saves_.emulators_known = emulation_setup_ != nullptr;
    loadLudusaviTitles();
    const auto program = ludusaviProgram();
    std::vector<launcher_state::SaveEmulator> emulators;
    if (emulation_setup_)
        for (const auto& found : emulation_setup_->detected) {
            if (!found.found()) continue;
            const auto* info = emulators::find(found.id);
            if (!info || (info->manual_only && !emulator_saves::knows(found.id))) continue;
            launcher_state::SaveEmulator emulator;
            emulator.id = found.id;
            emulator.program = found.target.empty() ? found.program : found.target;
            emulator.name = save_center::emulatorName(found.id, emulator.program);
            emulators.push_back(std::move(emulator));
        }
    const auto generation = ++saves_.generation;
    const auto alive = alive_; const auto hwnd = hwnd_;
    work_.start([alive, hwnd, generation, program, emulators = std::move(emulators)]() mutable {
        std::map<std::wstring, ludusavi::GameBackups> ludusavi, ludusavi_undo;
        std::filesystem::path ludusavi_folder;
        uint64_t ludusavi_bytes = 0;
        if (!program.empty()) {
            const auto never = [] { return false; };
            ludusavi_folder = ludusavi::backupFolder(program);
            ludusavi = ludusavi::parseBackups(helper_process::run(program, {}, ludusavi::backupsArguments({}, ludusavi_folder), {}, never).output);
            if (ludusavi_folder.empty() && !ludusavi.empty()) ludusavi_folder = ludusavi.begin()->second.folder.parent_path();
            if (!ludusavi_folder.empty()) ludusavi_bytes = save_snapshots::measure({ludusavi_folder}).second;
            std::error_code ec;
            if (std::filesystem::is_directory(save_center::ludusaviUndoRoot(), ec))
                ludusavi_undo = ludusavi::parseBackups(helper_process::run(program, {}, ludusavi::backupsArguments({}, save_center::ludusaviUndoRoot()), {}, never).output);
        }
        const auto own_bytes = save_snapshots::total({save_center::gamesRoot(), save_center::emulatorsRoot()});
        std::map<std::string, std::vector<save_snapshots::Snapshot>> games, emulator_backups;
        std::map<std::string, std::wstring> titles;
        for (const auto& bucket : save_snapshots::buckets(save_center::gamesRoot())) {
            if (bucket.key.empty()) continue;
            titles[bucket.key] = bucket.title;
            games[bucket.key] = save_snapshots::list(bucket.folder);
        }
        for (const auto& bucket : save_snapshots::buckets(save_center::emulatorsRoot()))
            if (!bucket.key.empty()) emulator_backups[bucket.key] = save_snapshots::list(bucket.folder);
        const auto environment = emulator_saves::systemEnvironment();
        for (auto& emulator : emulators) {
            if (!alive->load()) return;
            emulator.folders = emulator_saves::emulatorFolders(emulator.id, emulator.program, environment);
            emulator.data = emulator_saves::dataFolder(emulator.id, emulator.program, environment);
            emulator.chosen = environment.folders.contains(emulator.id);
            std::tie(emulator.files, emulator.bytes) = save_snapshots::measure(emulator.folders);
        }
        // Listed: the emulators with saves somewhere or a backup, and every one whose saves Launchme knows how to find
        // (its data folder can be chosen when it is not found: a fork, a folder of its own).
        std::erase_if(emulators, [&](const launcher_state::SaveEmulator& emulator) {
            return emulator.folders.empty() && !emulator_backups.contains(text_encoding::utf8Lenient(emulator.id)) && !emulator_saves::knows(emulator.id);
        });
        UiPost{hwnd, alive}([generation, ludusavi = std::move(ludusavi), ludusavi_undo = std::move(ludusavi_undo), ludusavi_folder, ludusavi_bytes, own_bytes,
                             games = std::move(games), emulator_backups = std::move(emulator_backups),
                             titles = std::move(titles), emulators = std::move(emulators)](Launcher& app) mutable {
            auto& s = app.saves_;
            if (s.generation != generation) return;
            s.ludusavi = std::move(ludusavi); s.ludusavi_folder = ludusavi_folder; s.ludusavi_undo = std::move(ludusavi_undo);
            s.ludusavi_bytes = ludusavi_bytes; s.own_bytes = own_bytes;
            s.games = std::move(games); s.emulators = std::move(emulator_backups); s.titles = std::move(titles);
            s.found = std::move(emulators);
            s.loaded = true; s.loading = false;
            if (std::exchange(s.again, false)) { app.saveCenterLoad(true); return; }
            if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
            if (app.custom_editor_.open) app.propsRefreshExtras(); // The last copy's date.
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    }, workFailed([generation](Launcher& app) {
        if (generation != app.saves_.generation) return;
        app.saves_.loading = false;
        if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
    }));
}

const Game* Launcher::saveGame(const std::string& key) const {
    if (key.empty()) return nullptr;
    for (const auto* list : {&public_library_, &store_private_library_, &installed_library_, &custom_library_, &rom_library_})
        for (const auto& game : *list) if (gameKey(game) == key) return &game;
    return nullptr;
}

std::filesystem::path Launcher::nxnativeSaves([[maybe_unused]] const Game& game) const {
#ifdef __APPLE__
    if (game.source != GameSource::custom) return {};
    const auto key = gameKey(game);
    for (const auto& item : recomps_.installed.games) {
        if (!item.id.starts_with("nx-")) continue;
        for (const auto& [pack, id] : item.library)
            if ("custom:" + id == key) return nxnative::saves(item.id);
    }
#endif
    return {};
}
bool Launcher::ownSaves(const Game& game) const { return emulatorGame(game) || !nxnativeSaves(game).empty(); }

std::optional<emulator_saves::GameQuery> Launcher::saveQuery(const Game& game) const {
    if (auto folder = nxnativeSaves(game); !folder.empty()) return emulator_saves::GameQuery{L"nxnative", {}, std::move(folder), game.name};
    if (!emulatorGame(game)) return std::nullopt;
    emulators::Found own;
    const emulators::Found* found = nullptr;
    if (emulation_setup_) {
        if (const auto chosen = library_state_.game_emulators.find(gameKey(game)); chosen != library_state_.game_emulators.end()) {
            if (!chosen->second.id.empty()) found = emulation_setup_->found(text_encoding::wideLenient(chosen->second.id));
            else if (!chosen->second.program.empty()) {
                own.program = own.target = std::filesystem::path(chosen->second.program);
                own.id = std::wstring(emulators::forProgram(own.target));
                if (own.id.empty() && game.platform.starts_with(L"Switch")) own.id = game.platform == L"Switch 2" ? L"switch2" : L"switch";
                if (!own.id.empty()) found = &own;
            }
        }
        if ((!found || !found->found()) && found != &own)
            if (const auto* rule = emulation_setup_->forFile(game.platform, game.rom)) found = emulation_setup_->emulatorFor(*rule);
    }
    // A typed command or a game added by hand: the emulator its program's name says.
    if (!found || found->id.empty()) {
        own = {};
        own.id = std::wstring(emulators::forProgram(game.play_action->target));
        own.program = own.target = game.play_action->target;
        if (own.id.empty() && !own.program.empty() && game.platform.starts_with(L"Switch")) own.id = game.platform == L"Switch 2" ? L"switch2" : L"switch"; // Told by its data.
        if (own.id.empty()) return std::nullopt;
        found = &own;
    }
    emulator_saves::GameQuery query;
    query.emulator = found->id;
    query.program = found->target.empty() ? found->program : found->target;
    query.rom = game.rom;
    query.title = game.name;
    return query;
}

// Ludusavi's name of a game: found before (ludusavi-titles.tsv), else a backup of the same title.
std::wstring Launcher::saveLudusaviTitle(const Game& game) const {
    if (const auto known = ludusavi_titles_.find(gameKey(game)); known != ludusavi_titles_.end()) return known->second;
    const auto folded = foldGameTitle(game.name);
    for (const auto& [title, backups] : saves_.ludusavi) if (foldGameTitle(title) == folded) return title;
    return {};
}

Launcher::SaveStatus Launcher::saveStatus(const Game& game) const {
    SaveStatus status;
    const auto key = gameKey(game);
    if (!ownSaves(game)) {
        status.ludusavi_title = saveLudusaviTitle(game);
        if (const auto found = saves_.ludusavi.find(status.ludusavi_title); found != saves_.ludusavi.end()) {
            status.ludusavi = static_cast<int>(found->second.backups.size());
            if (!found->second.backups.empty()) status.last = std::max(status.last, found->second.backups.front().seconds);
        }
        status.steam_cloud = !steamCloudLabel(game).empty();
        status.aurelia = aureliaCloudFor(game) && settings_.aurelia_cloud && !settings_.aurelia_cloud_skip.contains(std::to_string(game.app_id));
        status.store_cloud = storeCloudWanted(game) && !(store_cloud_.contains(key) && store_cloud_.at(key).outcome == cloud_saves::Outcome::unsupported);
    }
    if (const auto found = saves_.games.find(key); found != saves_.games.end())
        for (const auto& snapshot : found->second)
            if (!snapshot.undo) { ++status.own; status.last = std::max(status.last, snapshot.when); }
    return status;
}

void Launcher::saveGameLocate(const Game& game) {
    const auto key = gameKey(game);
    if (saves_.located_key == key && (saves_.locating || saves_.located_done)) return;
    saves_.located_key = key;
    saves_.located = {};
    saves_.located_done = false;
    const auto query = saveQuery(game);
    if (!query) { saves_.located.known = false; saves_.located_done = true; return; }
    saves_.locating = true;
    const auto alive = alive_; const auto hwnd = hwnd_;
    work_.start([alive, hwnd, key, query = *query] {
        auto found = emulator_saves::locate(query, emulator_saves::systemEnvironment());
        UiPost{hwnd, alive}([key, found = std::move(found)](Launcher& app) mutable {
            if (app.saves_.located_key != key) return;
            app.saves_.located = std::move(found);
            app.saves_.locating = false;
            app.saves_.located_done = true;
            if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
        });
    }, workFailed([key](Launcher& app) {
        if (app.saves_.located_key != key) return;
        app.saves_.locating = false;
        app.saves_.located_done = true;
        if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
    }));
}

// A whole emulator's save folders: backed up, or a backup put back.
void Launcher::emulatorSaves(const std::wstring& id, bool restore, const std::wstring& backup) {
    const auto busy = "emu:" + text_encoding::utf8Lenient(id);
    if (saves_.busy.contains(busy)) return;
    const auto found = std::find_if(saves_.found.begin(), saves_.found.end(), [&](const auto& emulator) { return emulator.id == id; });
    const auto name = found != saves_.found.end() ? found->name : id;
    if (!restore && (found == saves_.found.end() || found->folders.empty())) { showNotification(NotificationKind::error, name, tr(L"Nie znaleziono zapisów tej gry.")); return; }
    if (restore)
        for (const auto& [key, session] : game_sessions_) // Never under a running game of it.
            if (const auto* game = saveGame(key); game && emulatorGame(*game))
                if (const auto query = saveQuery(*game); query && query->emulator == id) {
                    showNotification(NotificationKind::error, name, tr(L"Zamknij grę przed przywróceniem zapisów."), 0, {NoticeTarget::Action::temporary});
                    return;
                }
    saves_.busy.insert(busy);
    showNotification(NotificationKind::download, name, restore ? tr(L"Przywracanie zapisów…") : tr(L"Kopia zapisów…"));
    if (settingsOpen() && savesPage()) buildSettingsRows();
    const auto folders = found != saves_.found.end() ? found->folders : std::vector<std::filesystem::path>{};
    const auto bucket = save_snapshots::bucketFor(save_center::emulatorsRoot(), text_encoding::utf8Lenient(id));
    const int keep = save_center::keepCount(settings_);
    const auto limit = save_center::limitBytes(settings_);
    const auto key = text_encoding::utf8Lenient(id);
    const auto alive = alive_; const auto hwnd = hwnd_;
    work_.start([alive, hwnd, busy, name, folders, bucket, keep, limit, key, restore, backup] {
        auto result = restore ? save_snapshots::restore(bucket, backup)
                              : save_snapshots::create(bucket, folders, keep, name, key, [alive] { return !alive->load(); });
        if (!restore && result.ok && !result.unchanged) save_center::applyLimit(limit);
        UiPost{hwnd, alive}([busy, name, result, restore](Launcher& app) {
            app.saves_.busy.erase(busy);
            if (!result.ok) app.showNotification(NotificationKind::error, name, result.error.empty() ? std::wstring(tr(L"Nie znaleziono zapisów tej gry.")) : result.error);
            else app.showNotification(NotificationKind::download, name,
                                      restore ? tr(L"Przywrócono zapisy: ") + save_center::filesLabel(result.files, result.bytes) :
                                      result.unchanged ? std::wstring(tr(L"Bez zmian od ostatniej kopii.")) :
                                                         tr(L"Kopia zapisów: ") + save_center::filesLabel(result.files, result.bytes),
                                      0, {NoticeTarget::Action::history});
            app.saveCenterLoad(true);
        });
    }, workFailed([busy, name, restore](Launcher& app) {
        app.saves_.busy.erase(busy);
        app.showNotification(NotificationKind::error, name, restore ? tr(L"Nie udało się przywrócić zapisów.") : tr(L"Nie udało się zrobić kopii zapisów."));
        if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
    }));
}

// Nazwa w Ludusavi: Ludusavi's titles like the typed text (its data set: PCGamingWiki's games).
void Launcher::saveTitleSearch(const std::string& key, const std::wstring& text) {
    auto& s = saves_;
    s.title_for = key;
    s.title_query = text;
    s.title_found.clear();
    s.title_searched = false;
    const auto program = ludusaviProgram();
    if (program.empty() || text.empty()) { s.title_searching = false; s.title_searched = true; return; }
    s.title_searching = true;
    const auto alive = alive_; const auto hwnd = hwnd_;
    work_.start([alive, hwnd, key, text, program] {
        auto found = ludusavi::parseFindAll(helper_process::run(program, {}, ludusavi::searchArguments(text), {}, [] { return false; }).output);
        UiPost{hwnd, alive}([key, text, found = std::move(found)](Launcher& app) mutable {
            auto& s = app.saves_;
            if (s.title_for != key || s.title_query != text) return;
            s.title_found = std::move(found);
            s.title_searching = false; s.title_searched = true;
            if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    }, workFailed([key, text](Launcher& app) {
        auto& s = app.saves_;
        if (s.title_for != key || s.title_query != text) return;
        s.title_searching = false; s.title_searched = true;
        if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
    }));
}

// Zapisy from a game (its menu, Właściwości): its page there; Back leaves Settings.
void Launcher::openSaveCenter(const Game* game) {
    if (!profileMay(profiles::Action::settings)) return;
    dismissMenu();
    if (!settingsOpen()) openSettings();
    if (!settingsOpen()) return;
    settings_state_.selectCategory(static_cast<int>(settings_ui::Category::saves));
    if (game && !gameKey(*game).empty()) {
        settings_state_.open(Page::save_game, gameKey(*game), 0, std::nullopt);
        settings_page_exits_ = true;
    }
    settings_state_.options = true;
    clearSecretInput();
    settings_motion_.valid = false;
    saveCenterLoad(false);
    buildSettingsRows(); settingsPreviewFocus(); audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

namespace {

// Id::save_restore_entry's key: kind (L Ludusavi, S a game's own, E an emulator's), tab, game key or
// emulator ID, tab, the backup's name.
struct Entry { char kind = 0; std::string owner; std::wstring name; };
std::optional<Entry> parseEntry(const std::string& key) {
    const auto first = key.find('\t');
    const auto second = first == std::string::npos ? std::string::npos : key.find('\t', first + 1);
    if (first != 1 || second == std::string::npos) return std::nullopt;
    return Entry{key[0], key.substr(first + 1, second - first - 1), text_encoding::wideLenient(key.substr(second + 1))};
}
}

void Launcher::saveOpenFolder(const std::filesystem::path& path) {
    std::error_code ec;
    const auto folder = std::filesystem::is_regular_file(path, ec) ? path.parent_path() : path;
    if (folder.empty()) return;
    std::filesystem::create_directories(folder, ec);
    if (execute_(hwnd_, GameAction{folder.wstring(), {}, {}, ActionKind::open_client}) <= 32)
        showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), folder.wstring(), 0, {NoticeTarget::Action::temporary});
}

std::string Launcher::saveEntryKey(char kind, const std::string& owner, const std::wstring& name) {
    return std::string(1, kind) + '\t' + owner + '\t' + text_encoding::utf8Lenient(name);
}

bool Launcher::saveCenterActivate(const Row& row) {
    switch (row.id) {
    case Id::save_before_game:
        settings_.save_backup_before_game = !settings_.save_backup_before_game;
        settingsChanged(); audio_.context();
        return true;
    case Id::save_ludusavi_folder:
        saveOpenFolder(saves_.ludusavi_folder);
        return true;
    case Id::save_search: // A types, A again filters the list.
        settingsTextRow(saves_.query, [this](const std::wstring& value) {
            saves_.query = value;
            return true;
        }, false);
        if (!settings_state_.editing) buildSettingsRows();
        return true;
    case Id::save_title_query: { // A types, A again asks Ludusavi.
        const auto key = settings_state_.top() ? settings_state_.top()->key : std::string{};
        settingsTextRow(saves_.title_query, [this, key](const std::wstring& value) {
            saveTitleSearch(key, value);
            return true;
        }, false);
        if (!settings_state_.editing) buildSettingsRows();
        return true;
    }
    case Id::save_title_pick:
    case Id::save_title_auto: {
        const auto key = settings_state_.top() ? settings_state_.top()->key : std::string{};
        if (key.empty()) return true;
        loadLudusaviTitles();
        if (row.id == Id::save_title_pick) ludusavi_titles_[key] = text_encoding::wideLenient(row.key);
        else ludusavi_titles_.erase(key); // Found again at the next backup: by its Steam / GOG ID, then its name.
        saveLudusaviTitles();
        if (const auto* game = saveGame(key))
            showNotification(NotificationKind::download, game->name,
                             row.id == Id::save_title_pick ? tr(L"Ludusavi: ") + text_encoding::wideLenient(row.key) : std::wstring(tr(L"Ludusavi znajdzie grę sam.")),
                             0, {NoticeTarget::Action::temporary});
        saves_.check = {};
        audio_.context();
        closeSettingsPage();
        return true;
    }
    case Id::save_show_all:
        saves_.all = true;
        buildSettingsRows(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    case Id::save_open_folder:
        saveOpenFolder(std::filesystem::path(text_encoding::wideLenient(row.key)));
        return true;
    case Id::save_emulator_folder: saveChooseEmulatorFolder(row.key); return true;
    case Id::save_emulator_auto:
        emulator_saves::chooseFolder(text_encoding::wideLenient(row.key), {});
        showNotification(NotificationKind::download, tr(L"Zapisy"), tr(L"Folder danych emulatora: wykrywany automatycznie."), 0, {NoticeTarget::Action::temporary});
        saves_.located_key.clear();
        saveCenterLoad(true);
        buildSettingsRows();
        audio_.context();
        return true;
    case Id::save_store_cloud:
        settings_.store_cloud = !settings_.store_cloud;
        settingsChanged(); audio_.context();
        return true;
    case Id::save_store_cloud_game:
        if (!settings_.store_cloud_skip.erase(row.key)) settings_.store_cloud_skip.insert(row.key);
        settingsChanged(); audio_.context();
        return true;
    case Id::save_store_cloud_now:
        if (const auto* game = saveGame(row.key)) storeCloudActivate(Game(*game));
        return true;
    case Id::save_aurelia:
        if (const auto* game = saveGame(row.key)) { openAurelia(game); if (aurelia_ui_.open) aureliaPage(aurelia_ui::Page::cloud); }
        else openAurelia();
        return true;
    case Id::save_refresh:
        refreshAsked(row.id, row.source, [this] { saves_.located_key.clear(); saveCenterLoad(true); });
        return true;
    case Id::save_confirm:
        if (const auto* game = saveGame(row.key); game && saves_.check.key == row.key && !saves_.check.title.empty()) {
            ludusavi_titles_[row.key] = saves_.check.title;
            saveLudusaviTitles();
            saves_.check = {};
            audio_.context();
            gameSaves(*game, false, false);
        }
        return true;
    case Id::save_folder_add: saveAddFolder(row.key); return true;
    case Id::save_folder_remove: {
        const auto key = settings_state_.top() ? settings_state_.top()->key : std::string{};
        const auto* game = saveGame(key);
        if (const auto own = save_folders_.find(key); game && own != save_folders_.end()) {
            std::erase(own->second, std::filesystem::path(text_encoding::wideLenient(row.key)));
            audio_.context();
            saveFoldersChanged(*game);
        }
        return true;
    }
    case Id::save_auto_game:
        if (const auto* game = saveGame(row.key)) saveToggleAutomatic(*game);
        return true;
    case Id::save_open_center:
        settings_state_.selectCategory(static_cast<int>(settings_ui::Category::saves));
        settings_state_.options = true;
        buildSettingsRows(); audio_.context();
        return true;
    case Id::save_info:
        navigationBoundary();
        return true;
    case Id::save_backup_now:
        if (row.locked) { navigationBoundary(); return true; }
        if (row.key.starts_with("emu:")) emulatorSaves(text_encoding::wideLenient(row.key.substr(4)), false, {});
        else if (const auto* game = saveGame(row.key)) gameSaves(*game, false, false);
        else if (ludusaviProgram().empty()) installLudusavi();
        return true;
    case Id::save_restore_entry: {
        if (row.locked) { navigationBoundary(); return true; }
        auto entry = parseEntry(row.key);
        if (!entry) return true;
        if (entry->kind == 'E') { emulatorSaves(text_encoding::wideLenient(entry->owner), true, entry->name); return true; }
        if (entry->kind == 'U') entry->name = std::wstring(save_center::undo_backup); // Ludusavi's copy made before a restore.
        const auto* game = saveGame(entry->owner);
        if (!game) { showNotification(NotificationKind::error, tr(L"Gry nie ma w bibliotece"), {}); return true; }
        if (sessionState(*game) != SessionState::none) {
            showNotification(NotificationKind::error, game->name, tr(L"Zamknij grę przed przywróceniem zapisów."), 0, {NoticeTarget::Action::temporary});
            return true;
        }
        gameSaves(*game, true, false, entry->name);
        return true;
    }
    default: return false;
    }
}

bool Launcher::saveCenterChoose(const Row& row) {
    if (row.id == Id::save_keep) {
        static constexpr int counts[] = {1, 3, 5, 10};
        settings_.save_backup_keep = counts[std::clamp(settings_state_.choice, 0, 3)];
    } else if (row.id == Id::save_filter) {
        saves_.filter = std::clamp(settings_state_.choice, 0, 2);
    } else if (row.id == Id::save_sort) {
        saves_.sort = std::clamp(settings_state_.choice, 0, 2);
    } else if (row.id == Id::save_limit) {
        settings_.save_backup_limit_gb = save_center::limit_choices[std::clamp(settings_state_.choice, 0, static_cast<int>(std::size(save_center::limit_choices)) - 1)];
        // A lower limit applies now: the oldest backups past it go.
        if (const auto limit = save_center::limitBytes(settings_)) {
            const auto alive = alive_; const auto hwnd = hwnd_;
            work_.start([alive, hwnd, limit] {
                const auto removed = save_center::applyLimit(limit);
                UiPost{hwnd, alive}([removed](Launcher& app) {
                    if (removed) app.showNotification(NotificationKind::download, tr(L"Zapisy"), tr(L"Usunięte stare kopie: ") + std::to_wstring(removed), 0, {NoticeTarget::Action::temporary});
                    app.saveCenterLoad(true);
                });
            });
        }
    } else return false;
    settings_state_.editing = false;
    settingsChanged();
    buildSettingsRows();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// "Zmień folder danych": a fork or a folder of its own; its saves are then read from there (emulator_saves::chooseFolder).
void Launcher::saveChooseEmulatorFolder(const std::string& key) {
    const auto id = text_encoding::wideLenient(key);
    const auto found = std::find_if(saves_.found.begin(), saves_.found.end(), [&](const auto& emulator) { return emulator.id == id; });
    file_browser::Request request;
    request.mode = file_browser::Mode::folder;
    request.title = tr(L"Folder danych emulatora") + (found != saves_.found.end() ? L": " + found->name : std::wstring{});
    request.initial = found != saves_.found.end() && !found->data.empty() ? found->data : emulator_saves::systemEnvironment().app_data;
    request.native = [this, title = request.title] { return pickPath(hwnd_, true, title, {}, {}, false, {}); };
    const auto generation = saves_.generation;
    openFileBrowser(std::move(request), [this, id, generation](const std::filesystem::path& folder) {
        if (folder.empty() || !folder.is_absolute() || saves_.generation != generation) return;
        if (!emulator_saves::chooseFolder(id, folder)) return;
        showNotification(NotificationKind::download, tr(L"Zapisy"), tr(L"Folder danych emulatora: ") + folder.wstring(), 0, {NoticeTarget::Action::temporary});
        saves_.located_key.clear();
        saveCenterLoad(true);
        if (settingsOpen()) buildSettingsRows();
    });
}
