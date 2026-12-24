// Kopie zapisów: a game's saves backed up and restored. PC games through Ludusavi (src/library/ludusavi.hpp),
// which finds the game by its Steam or GOG ID, else its title, and keeps the backups in the folder of its
// own configuration (Wine prefixes of Windows games on Linux are named to it); emulated games by Launchme
// itself (src/library/emulator_saves.hpp finds the emulator's save files of the ROM, save_snapshots.hpp
// keeps them). After each game (and before it) when Zapisy says so, from the game's menu and from Zapisy.
#include "launcher.hpp"
#include "save_center_internal.hpp"
#include "../library/emulators.hpp"
#include "../library/ludusavi.hpp"
#include "../library/save_snapshots.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/user_config.hpp"

#include <chrono>
#include <sstream>

using save_center::emulatorGame;

namespace {
std::filesystem::path titlesFile() { return userConfigDirectory() / L"ludusavi-titles.tsv"; }
std::filesystem::path foldersFile() { return userConfigDirectory() / L"save-folders.tsv"; }

// "<key>\t<value>" lines.
template <class Take> void readPairs(const std::filesystem::path& file, Take take) {
    std::istringstream lines(file_io::readText(file, 4 * 1024 * 1024));
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto tab = line.find('\t');
        if (tab != std::string::npos && tab > 0 && tab + 1 < line.size()) take(line.substr(0, tab), text_encoding::wideLenient(line.substr(tab + 1)));
    }
}
bool oneLine(std::string_view text) { return text.find_first_of("\t\r\n") == std::string_view::npos; }
}

std::filesystem::path Launcher::ludusaviProgram() const { return ludusavi::find(userConfigDirectory()); }

void Launcher::installLudusavi() {
    if (ludusavi_busy_) return;
    ludusavi_busy_ = true;
    showNotification(NotificationKind::download, L"Ludusavi", tr(L"Pobieranie…"));
    if (settingsOpen()) buildSettingsRows();
    const auto alive = alive_; const auto hwnd = hwnd_;
    if (!work_.start([alive, hwnd] {
        auto error = ludusavi::install(userConfigDirectory());
        UiPost{hwnd, alive}([error = std::move(error)](Launcher& app) {
            app.ludusavi_busy_ = false;
            if (error.empty()) app.showNotification(NotificationKind::download, L"Ludusavi", tr(L"Zainstalowano"), 0, {NoticeTarget::Action::history});
            else app.showNotification(NotificationKind::error, tr(L"Nie udało się pobrać Ludusavi"), error);
            app.saveCenterLoad(true);
            if (app.settingsOpen()) app.buildSettingsRows();
        });
    }, workFailed([](Launcher& app) { app.ludusavi_busy_ = false; app.showNotification(NotificationKind::error, L"Ludusavi", tr(L"Nie udało się pobrać Ludusavi")); if (app.settingsOpen()) app.buildSettingsRows(); }))) ludusavi_busy_ = false;
}

void Launcher::openLudusavi() {
    if (!profileMay(profiles::Action::settings)) return;
    const auto program = ludusaviProgram();
    if (program.empty()) { installLudusavi(); return; }
    if (execute_(hwnd_, GameAction{program.wstring(), L"gui", program.parent_path(), ActionKind::open_client}) <= 32)
        showNotification(NotificationKind::error, tr(L"Nie można otworzyć programu"), program.wstring());
}

// Ludusavi's titles of games the player confirmed (up to 1.0.2: found), and the folders of saves they gave games,
// kept between runs: ludusavi-titles.tsv and save-folders.tsv (key, tab, the title or a folder).
void Launcher::loadLudusaviTitles() {
    if (ludusavi_titles_loaded_) return;
    ludusavi_titles_loaded_ = true;
    readPairs(titlesFile(), [this](std::string key, std::wstring title) { ludusavi_titles_.try_emplace(std::move(key), std::move(title)); });
    readPairs(foldersFile(), [this](const std::string& key, const std::wstring& folder) {
        if (const std::filesystem::path path(folder); path.is_absolute()) save_folders_[key].push_back(path);
    });
}

void Launcher::saveLudusaviTitles() const {
    std::string titles, folders;
    for (const auto& [key, title] : ludusavi_titles_)
        if (oneLine(key)) titles += key + '\t' + text_encoding::utf8Lenient(title) + '\n';
    for (const auto& [key, paths] : save_folders_)
        for (const auto& path : paths)
            if (const auto text = text_encoding::utf8Lenient(path.wstring()); oneLine(key) && oneLine(text)) folders += key + '\t' + text + '\n';
    atomic_file::write(titlesFile(), titles);
    std::error_code ec;
    if (!folders.empty() || std::filesystem::exists(foldersFile(), ec)) atomic_file::write(foldersFile(), folders);
}

// The Zapisy line of the desktop pane: this game's backup running or made in this session, else its last
// backup (once Zapisy has read them), else the action when a backup can be made.
std::wstring Launcher::ludusaviPaneLabel(const Game& game) const {
    const auto key = gameKey(game);
    if (key.empty() || !isGame(game)) return {};
    if (const auto state = save_backup_states_.find(key); state != save_backup_states_.end()) return state->second;
    if (saves_.loaded)
        if (const auto status = saveStatus(game); status.last) return tr(L"Ostatnia kopia: ") + save_center::whenLabel(status.last);
    if (ownSaves(game)) return saveQuery(game) ? std::wstring(tr(L"Zrób kopię zapisów")) : std::wstring{};
    static bool found = false;
    static std::chrono::steady_clock::time_point checked{};
    if (const auto now = std::chrono::steady_clock::now(); checked == std::chrono::steady_clock::time_point{} || now - checked > std::chrono::seconds(5)) {
        found = !ludusaviProgram().empty();
        checked = now;
    }
    return found ? std::wstring(tr(L"Zrób kopię przez Ludusavi")) : std::wstring{};
}

void Launcher::gameSaves(const Game& game, bool restore, bool quiet, const std::wstring& backup) {
    if (!quiet && !profileMay(profiles::Action::settings)) return; // The quiet ones, around a game, are Launchme's own.
    const auto key = gameKey(game);
    if (key.empty() || !isGame(game) || saves_.busy.contains(key)) return;
    if (restore && sessionState(game) != SessionState::none) { // Started since the question was asked, from the phone say.
        showNotification(NotificationKind::error, game.name, tr(L"Zamknij grę przed przywróceniem zapisów."), 0, {NoticeTarget::Action::temporary});
        return;
    }
    if (ownSaves(game)) { emulatorGameSaves(game, restore, quiet, backup); return; }
    const auto program = ludusaviProgram();
    if (program.empty()) {
        if (!quiet) showNotification(NotificationKind::error, tr(L"Brak Ludusavi"), tr(L"Pobierz go w Ustawieniach → Zapisy."));
        return;
    }
    loadLudusaviTitles();
    if (!restore && !saveConfirmed(game)) {
        // Its first backup: Ludusavi's guess is shown first, on the game's page. After a game it is asked for once per run.
        if (!quiet) {
            const auto* page = settingsOpen() && settings_state_.at(settings_ui::Page::save_game) ? settings_state_.top() : nullptr;
            if (!page || page->key != key) openSaveCenter(&game);
            saveCheck(game);
        }
        else if (save_asked_.insert(key).second)
            showNotification(NotificationKind::download, game.name, tr(L"Potwierdź zapisy tej gry, żeby robić ich kopie"), 0, {NoticeTarget::Action::saves, key, account_});
        return;
    }
    const auto query = saveLudusaviQuery(game);
    const auto wine_prefix = saveWinePrefix(game);
    const auto own_folders = saveFolders(key) ? *saveFolders(key) : std::vector<std::filesystem::path>{};
    const auto known = saveLudusaviTitle(game);
    const auto name = game.name;
    const int keep = save_center::keepCount(settings_);
    // A restore first copies what is there now into Launchme's own folder (outside Ludusavi's backups and their
    // limit, which could prune the very backup being restored); restoring that copy makes none.
    const bool from_undo = restore && backup == save_center::undo_backup;
    const auto undo = save_center::ludusaviUndoRoot();
    if (!quiet) showNotification(NotificationKind::download, name, restore ? tr(L"Przywracanie zapisów…") : tr(L"Kopia zapisów…"));
    if (!restore) save_backup_states_[key] = tr(L"Kopia zapisów…");
    saves_.busy.insert(key);
    if (settingsOpen() && savesPage()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
    const auto alive = alive_; const auto hwnd = hwnd_;
    work_.start([alive, hwnd, program, query, wine_prefix, known, own_folders, key, name, restore, quiet, keep, backup, from_undo, undo] {
        const auto never = [] { return false; };
        std::wstring title = known.empty() ? save_center::findTitle(program, query) : known;
        if (!own_folders.empty()) { // Ludusavi's window may have written its settings without them since.
            if (title.empty()) title = name;
            save_center::writeCustomGame(program, title, own_folders);
        }
        ludusavi::Outcome outcome;
        if (!title.empty()) {
            if (restore && !from_undo) {
                std::error_code ec;
                std::filesystem::create_directories(undo, ec);
                helper_process::run(program, {}, ludusavi::operationArguments(false, title, wine_prefix, 0, {}, undo), {}, never);
            }
            const auto folder = from_undo ? undo : restore ? ludusavi::backupFolder(program) : std::filesystem::path{};
            outcome = ludusavi::parseOperation(helper_process::run(program, {}, ludusavi::operationArguments(restore, title, wine_prefix, keep,
                                                                                                             from_undo ? std::wstring{} : backup, folder), {}, never).output);
        }
        UiPost{hwnd, alive}([key, name, title, outcome, restore, quiet](Launcher& app) {
            app.saves_.busy.erase(key);
            if (!restore) app.save_backup_states_.erase(key); // Back to the action unless it made one (below).
            InvalidateRect(app.hwnd_, nullptr, FALSE);
            if (title.empty()) {
                if (!quiet) app.showNotification(NotificationKind::error, name, tr(L"Ludusavi nie zna zapisów tej gry."));
                if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
                return;
            }
            // As Ludusavi files it: the name its backups are listed under.
            if (const auto& filed = outcome.title.empty() ? title : outcome.title; app.ludusavi_titles_[key] != filed) { app.ludusavi_titles_[key] = filed; app.saveLudusaviTitles(); }
            if (!outcome.games) {
                if (!quiet) app.showNotification(NotificationKind::error, name, restore ? tr(L"Brak kopii zapisów tej gry.") : tr(L"Nie znaleziono zapisów tej gry."));
                if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
                return;
            }
            const auto detail = save_center::filesLabel(outcome.files, outcome.bytes);
            if (!restore) app.save_backup_states_[key] = tr(L"Kopia zapisów: ") + detail;
            app.showNotification(NotificationKind::download, name, (restore ? tr(L"Przywrócono zapisy: ") : tr(L"Kopia zapisów: ")) + detail, 0, {NoticeTarget::Action::history});
            app.saveCenterLoad(true);
        });
    }, workFailed([key, name, restore](Launcher& app) {
        app.saves_.busy.erase(key);
        if (!restore) app.save_backup_states_.erase(key);
        app.showNotification(NotificationKind::error, name, restore ? tr(L"Nie udało się przywrócić zapisów.") : tr(L"Nie udało się zrobić kopii zapisów."));
        if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
    }));
}

// An emulated game's saves: found where its emulator keeps them, copied into Launchme's own backups (a
// backup without changes is not made again); restore: the named backup, else the newest.
void Launcher::emulatorGameSaves(const Game& game, bool restore, bool quiet, const std::wstring& backup) {
    const auto key = gameKey(game);
    loadLudusaviTitles();
    const auto own_folders = saveFolders(key) ? *saveFolders(key) : std::vector<std::filesystem::path>{};
    auto query = saveQuery(game);
    if (!query && !own_folders.empty()) query.emplace(); // The folders are enough.
    if (!query) {
        if (!quiet) showNotification(NotificationKind::error, game.name, tr(L"Nie wiadomo, który emulator uruchamia tę grę."));
        return;
    }
    if (saves_.busy.contains(key)) return;
    saves_.busy.insert(key);
    if (!restore) save_backup_states_[key] = tr(L"Kopia zapisów…");
    if (!quiet) showNotification(NotificationKind::download, game.name, restore ? tr(L"Przywracanie zapisów…") : tr(L"Kopia zapisów…"));
    if (settingsOpen() && savesPage()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
    const auto bucket = save_snapshots::bucketFor(save_center::gamesRoot(), key);
    const int keep = save_center::keepCount(settings_);
    const auto limit = save_center::limitBytes(settings_);
    const auto name = game.name;
    const std::wstring emulator_name = save_center::emulatorName(query->emulator, query->program);
    const auto alive = alive_; const auto hwnd = hwnd_;
    work_.start([alive, hwnd, query = *query, own_folders, bucket, keep, limit, key, name, emulator_name, restore, quiet, backup] {
        save_snapshots::Result result, whole;
        emulator_saves::GameSaves saves;
        uint32_t pruned = 0;
        if (restore) {
            auto chosen = backup;
            if (chosen.empty())
                for (const auto& snapshot : save_snapshots::list(bucket)) if (!snapshot.undo) { chosen = snapshot.name; break; }
            if (chosen.empty()) result.error = L"none";
            else result = save_snapshots::restore(bucket, chosen);
        } else {
            const auto environment = emulator_saves::systemEnvironment();
            if (own_folders.empty()) saves = emulator_saves::locate(query, environment);
            else { saves.known = true; saves.items = own_folders; }
            if (!saves.items.empty()) result = save_snapshots::create(bucket, saves.items, keep, name, key, [alive] { return !alive->load(); });
            // A memory card or disk every game shares (PCSX2, xemu, Xenia): the whole emulator's saves too, as Zapisy →
            // Emulatory backs them up (an unchanged one is not made again).
            if (saves.shared && alive->load()) {
                const auto id = text_encoding::utf8Lenient(query.emulator);
                const auto folders = emulator_saves::emulatorFolders(query.emulator, query.program, environment);
                if (!folders.empty())
                    whole = save_snapshots::create(save_snapshots::bucketFor(save_center::emulatorsRoot(), id), folders, keep, emulator_name, id,
                                                   [alive] { return !alive->load(); });
            }
            if ((result.ok && !result.unchanged) || (whole.ok && !whole.unchanged)) pruned = save_center::applyLimit(limit);
        }
        if (!result.ok && whole.ok) { result = whole; whole = {}; result.name = L"emulator"; } // Only the shared file: that backup is the game's.
        UiPost{hwnd, alive}([key, name, restore, quiet, result, whole, saves, pruned](Launcher& app) {
            app.saves_.busy.erase(key);
            if (!restore) app.save_backup_states_.erase(key);
            InvalidateRect(app.hwnd_, nullptr, FALSE);
            if (!result.ok) {
                if (!quiet) {
                    std::wstring reason = restore ? (result.error == L"none" ? std::wstring(tr(L"Brak kopii zapisów tej gry.")) : result.error)
                                        : !saves.known ? std::wstring(tr(L"Launchme nie zna zapisów tego emulatora. Wskaż ich folder: Ustawienia → Zapisy → ta gra."))
                                        : saves.items.empty() && saves.shared ? std::wstring(tr(L"Zapisy tej gry są we wspólnym pliku emulatora: zrób kopię całego emulatora w Ustawienia → Zapisy → Emulatory."))
                                        : saves.items.empty() ? std::wstring(tr(L"Nie znaleziono zapisów tej gry."))
                                        : result.error;
                    app.showNotification(NotificationKind::error, name, reason);
                }
                if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
                return;
            }
            auto detail = save_center::filesLabel(result.files, result.bytes);
            const bool emulator_only = result.name == L"emulator";
            const bool unchanged = result.unchanged && (!whole.ok || whole.unchanged);
            if (!restore) app.save_backup_states_[key] = result.unchanged ? tr(L"Kopia aktualna: ") + detail : tr(L"Kopia zapisów: ") + detail;
            if (emulator_only) detail = tr(L"cały emulator, ") + detail;
            else if (whole.ok && !whole.unchanged) detail += L" · " + std::wstring(tr(L"i cały emulator"));
            if (pruned) detail += L" · " + std::wstring(tr(L"usunięte stare kopie: ")) + std::to_wstring(pruned);
            if (!quiet || !unchanged)
                app.showNotification(NotificationKind::download, name,
                                     restore ? tr(L"Przywrócono zapisy: ") + detail :
                                     unchanged ? std::wstring(tr(L"Bez zmian od ostatniej kopii.")) : tr(L"Kopia zapisów: ") + detail,
                                     0, {NoticeTarget::Action::history});
            app.saveCenterLoad(true);
        });
    }, workFailed([key, name, restore](Launcher& app) {
        app.saves_.busy.erase(key);
        if (!restore) app.save_backup_states_.erase(key);
        app.showNotification(NotificationKind::error, name, restore ? tr(L"Nie udało się przywrócić zapisów.") : tr(L"Nie udało się zrobić kopii zapisów."));
        if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
    }));
}

void Launcher::askRestoreSaves(const Game& game) {
    if (!profileMay(profiles::Action::settings)) return;
    if (sessionState(game) != SessionState::none) { // Never under a running game.
        showNotification(NotificationKind::error, game.name, tr(L"Zamknij grę przed przywróceniem zapisów."), 0, {NoticeTarget::Action::temporary});
        return;
    }
    dismissMenu();
    restore_game_ = game;
    prompt_kind_ = PromptKind::restore_saves;
    exit_prompt_ = 1; // "Najpierw zrób kopię" is the safe default.
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
