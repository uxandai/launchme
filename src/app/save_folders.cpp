// Zapisy, one game's own choices: folders of saves the player gave it, the switch of its automatic backups, and
// the yes to the game Ludusavi took it for, asked before its first backup. The folders win over what Ludusavi's
// data set (or the emulator) says: a PC game's are written to Ludusavi's settings as an own game of that title,
// so Ludusavi's window shows and uses them too; an emulated game's are what Launchme copies itself.
#include "launcher.hpp"
#include "save_center_internal.hpp"
#include "../library/ludusavi.hpp"
#include "../library/search.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/user_config.hpp"
#ifndef _WIN32
#include "../library/launch_options_store.hpp"
#endif

namespace {
bool never() { return false; }
}

const std::vector<std::filesystem::path>* Launcher::saveFolders(const std::string& key) const {
    const auto found = save_folders_.find(key);
    return found == save_folders_.end() || found->second.empty() ? nullptr : &found->second;
}

bool Launcher::saveAutomatic(const Game& game, bool globally) const {
    const auto own = settings_.save_backup_games.find(gameKey(game));
    return own == settings_.save_backup_games.end() ? globally : own->second;
}

void Launcher::saveToggleAutomatic(const Game& game) {
    const auto key = gameKey(game);
    if (key.empty() || !profileMay(profiles::Action::settings)) return;
    const bool on = !saveAutomatic(game, settings_.save_backup_after_game);
    if (on == settings_.save_backup_after_game) settings_.save_backup_games.erase(key);
    else settings_.save_backup_games[key] = on;
    settingsChanged();
    audio_.context();
    if (settingsOpen() && savesPage()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::saveSwitchShown(const Game& game) const { return isGame(game) && !gameKey(game).empty() && !ludusaviPaneLabel(game).empty(); }

bool Launcher::saveConfirmed(const Game& game) const {
    return ownSaves(game) || saveFolders(gameKey(game)) || !saveLudusaviTitle(game).empty();
}

ludusavi::Query Launcher::saveLudusaviQuery(const Game& game) const {
    ludusavi::Query query;
    if (game.source == GameSource::steam) query.steam_id = game.app_id;
    else if (game.source == GameSource::gog) query.gog_id = game.source_id;
    query.title = game.name;
    return query;
}

// A Windows game's own prefix (Steam's, Heroic's and Lutris' Ludusavi finds itself).
std::filesystem::path Launcher::saveWinePrefix([[maybe_unused]] const Game& game) const {
#ifndef _WIN32
    if (compatGame(game)) if (const auto launch = launch_options_store::compatLaunch(game)) {
        std::error_code ec;
        return std::filesystem::is_directory(launch->prefix / L"pfx", ec) ? launch->prefix / L"pfx" : launch->prefix;
    }
#endif
    return {};
}

namespace save_center {
std::wstring findTitle(const std::filesystem::path& program, const ludusavi::Query& query) {
    // The player's own game in Ludusavi of this name comes before its data set.
    const auto folded = foldGameTitle(query.title);
    for (const auto& title : ludusavi::customTitles(file_io::readText(ludusavi::configFile(program), 4 * 1024 * 1024)))
        if (!folded.empty() && foldGameTitle(title) == folded) return title;
    const auto ask = [&](const ludusavi::Query& by) {
        return ludusavi::parseFind(helper_process::run(program, {}, ludusavi::findArguments(by), {}, never).output);
    };
    auto found = ask(query);
    if (!found && (query.steam_id || !query.gog_id.empty())) found = ask({0, {}, query.title}); // An ID it does not know: its title, then.
    return found.value_or(std::wstring{});
}

bool writeCustomGame(const std::filesystem::path& program, const std::wstring& title, const std::vector<std::filesystem::path>& folders) {
    const auto file = ludusavi::configFile(program);
    if (file.empty()) return false;
    const auto before = file_io::readText(file, 4 * 1024 * 1024);
    const auto after = ludusavi::withCustomGame(before, title, folders);
    if (!after) return false;
    if (*after == before) return true;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    auto kept = file; kept += L".launchme"; // As it was before Launchme touched it, once.
    if (!before.empty() && !std::filesystem::exists(kept, ec)) atomic_file::write(kept, before);
    if (!atomic_file::write(file, *after)) return false;
    // Ludusavi must still read its settings: it answers about the title now, or they go back as they were.
    if (folders.empty() || ludusavi::parseFind(helper_process::run(program, {}, {L"find", L"--api", L"--", title}, {}, never).output)) return true;
    if (before.empty()) std::filesystem::remove(file, ec); else atomic_file::write(file, before);
    return false;
}
}

void Launcher::saveCheck(const Game& game) {
    const auto key = gameKey(game);
    auto& check = saves_.check;
    if (key.empty() || (check.key == key && check.running)) return;
    check = {};
    check.key = key;
    check.running = true;
    const auto alive = alive_; const auto hwnd = hwnd_;
    const bool started = work_.start([alive, hwnd, key, program = ludusaviProgram(), query = saveLudusaviQuery(game), prefix = saveWinePrefix(game)] {
        const auto title = save_center::findTitle(program, query);
        ludusavi::Outcome preview;
        if (!title.empty()) preview = ludusavi::parseOperation(helper_process::run(program, {}, ludusavi::previewArguments(title, prefix), {}, never).output);
        UiPost{hwnd, alive}([key, title, preview = std::move(preview)](Launcher& app) mutable {
            auto& check = app.saves_.check;
            if (check.key != key) return;
            check.title = title; check.preview = std::move(preview);
            check.running = false; check.done = true;
            if (app.settingsOpen() && app.savesPage()) {
                app.buildSettingsRows();
                const auto& rows = app.settings_rows_; // The question has the focus.
                const auto asked = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row.id == settings_ui::Id::save_confirm; });
                if (asked != rows.end() && app.settings_state_.at(settings_ui::Page::save_game)) {
                    app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(asked - rows.begin());
                    app.settings_state_.scroll[app.settings_state_.category] = 0;
                }
            }
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    }, workFailed([key](Launcher& app) { if (app.saves_.check.key == key) app.saves_.check.running = false; if (app.settingsOpen()) app.buildSettingsRows(); }));
    if (!started) check.running = false;
    if (settingsOpen() && savesPage()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::saveAddFolder(const std::string& key) {
    const auto* game = saveGame(key);
    if (!game) return;
    file_browser::Request request;
    request.mode = file_browser::Mode::folder;
    request.title = tr(L"Folder zapisów") + (L": " + game->name);
    request.initial = saveFolders(key) ? saveFolders(key)->back() : !saves_.located.items.empty() && saves_.located_key == key ? saves_.located.items.front().parent_path() : gameFolder(*game);
    request.native = [this, title = request.title] { return pickPath(hwnd_, true, title, {}, {}, false, {}); };
    openFileBrowser(std::move(request), [this, key](const std::filesystem::path& folder) {
        const auto* chosen = saveGame(key);
        if (!chosen || folder.empty() || !folder.is_absolute() || folder == folder.root_path()) return; // Never a whole disk.
        auto& folders = save_folders_[key];
        if (std::find(folders.begin(), folders.end(), folder) == folders.end()) folders.push_back(folder);
        saveFoldersChanged(*chosen);
    });
}

void Launcher::saveFoldersChanged(const Game& game) {
    const auto key = gameKey(game);
    const auto* own = saveFolders(key);
    const auto folders = own ? *own : std::vector<std::filesystem::path>{};
    if (!own) save_folders_.erase(key);
    saveLudusaviTitles();
    saves_.check = {};
    if (settingsOpen() && savesPage()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
    const auto program = ludusaviProgram();
    if (ownSaves(game) || program.empty()) return;
    const auto alive = alive_; const auto hwnd = hwnd_;
    work_.start([alive, hwnd, key, name = game.name, program, folders, query = saveLudusaviQuery(game), known = saveLudusaviTitle(game)] {
        // Its title stays the one its backups are under; a game Ludusavi does not know gets its own name.
        auto title = known.empty() ? save_center::findTitle(program, query) : known;
        if (title.empty()) title = name;
        const bool written = save_center::writeCustomGame(program, title, folders);
        UiPost{hwnd, alive}([key, name, title, folders, written](Launcher& app) {
            if (!folders.empty()) { app.ludusavi_titles_[key] = title; app.saveLudusaviTitles(); }
            if (!written) app.showNotification(NotificationKind::error, name, tr(L"Nie udało się zapisać folderu w ustawieniach Ludusavi."));
            else app.showNotification(NotificationKind::download, name, folders.empty() ? tr(L"Zapisy znowu znajdzie Ludusavi.") : tr(L"Ludusavi kopiuje teraz Twoje foldery zapisów."),
                                      0, {NoticeTarget::Action::temporary});
            if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
        });
    });
}
