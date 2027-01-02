// Experimental quick resume: suspend a running game in RAM from its menu and
// resume it later. Resuming or starting one game suspends the others. The list
// of suspended processes is persisted, so a restart never orphans a game.
#include "launcher.hpp"
#include "../platform/text_encoding.hpp"
#include "../ui/exit_prompt.hpp"
#include "../ui/settings_view.hpp"

#include <algorithm>

namespace {
// A Game from the library can be observed by path/registry telemetry; a restored
// placeholder cannot, and keeps being observed by its exact processes instead.
bool observable(const Game& game) {
    return (game.source == GameSource::steam && game.app_id && isGame(game)) ||
           game.executable.is_absolute() || game.install_directory.is_absolute();
}
}

std::filesystem::path Launcher::quickResumeFile() const { return userConfigDirectory() / L"quick-resume.txt"; }

SessionState Launcher::sessionState(const Game& game) const {
    if (!isGame(game)) return SessionState::none;
    const auto state = ::sessionState(game_sessions_, gameKey(game));
    // A failed recovery must remain resumable even after the feature was disabled.
    return settings_.quick_resume || settings_.guide_overlay || state == SessionState::frozen ? state : SessionState::none;
}

// File operations must respect confirmed sessions even when their UI is disabled.
bool Launcher::gameInUse(const Game& game) const {
    return ::sessionState(game_sessions_, gameKey(game)) != SessionState::none;
}

bool Launcher::anyActiveSession() const {
    return std::any_of(game_sessions_.begin(), game_sessions_.end(), [](const auto& entry) { return !entry.second.frozen(); });
}

// Games that keep Launchme (or Steam) from restarting: seen running, or suspended in RAM. A session
// only dispatched (a client that never reported its game, a start that failed with unknown telemetry)
// does not count: it made "Close the game first" appear with nothing running.
std::vector<Launcher::BlockingGame> Launcher::blockingGames(bool steam_only) const {
    std::vector<BlockingGame> list;
    for (const auto& [key, session] : game_sessions_) {
        if (!session.running() && !session.frozen()) continue;
        if (steam_only && !key.starts_with("steam:") && !key.starts_with("shortcut:")) continue;
        auto game = trackedGame(key);
        auto name = game.name.empty() ? std::wstring(L"?") : game.name.get();
        list.push_back({key, std::move(game), std::move(name), session.frozen()});
    }
    std::sort(list.begin(), list.end(), [](const BlockingGame& a, const BlockingGame& b) { return a.name < b.name; });
    return list;
}

std::optional<std::wstring> Launcher::blockingGame(bool steam_only) const {
    const auto list = blockingGames(steam_only);
    return list.empty() ? std::nullopt : std::optional<std::wstring>(list.front().name);
}

void Launcher::askCloseBlockingGames(BlockedAction action, const Game& switch_game) {
    const bool steam_only = action != BlockedAction::update;
    blocking_games_ = blockingGames(steam_only);
    if (blocking_games_.empty()) return;
    blocked_action_ = action;
    blocked_switch_game_ = switch_game;
    prompt_kind_ = PromptKind::blocking_games;
    exit_prompt_ = 2; // Anuluj: safe default so accidental Enter never kills a game.
    std::string names;
    for (size_t i = 0; i < blocking_games_.size(); ++i) {
        if (i) names += ", ";
        names += text_encoding::utf8Lenient(blocking_games_[i].name);
    }
    diagnostics::log("info", std::string(action == BlockedAction::update ? "Update" : action == BlockedAction::steam_install ? "Steam install" : "Steam switch") +
                     " blocked by running game(s): " + names);
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::sameTile(const Game& tile, const std::string& key) const {
    if (key.empty() || !isGame(tile)) return false;
    if (gameKey(tile) == key) return true;
    if (tile.version_group.empty()) return false;
    const auto group = versions_.by_game.find(key);
    return group != versions_.by_game.end() && group->second == tile.version_group;
}

const GameSession* Launcher::tileSession(const Game& tile) const {
    if (game_sessions_.empty() || !isGame(tile)) return nullptr;
    if (const auto found = game_sessions_.find(gameKey(tile)); found != game_sessions_.end()) return &found->second;
    if (tile.version_group.empty()) return nullptr;
    for (const auto& [key, session] : game_sessions_) if (sameTile(tile, key)) return &session;
    return nullptr;
}

void Launcher::focusPlayedGame(const std::string& key) {
    if (key.empty() || categories_.empty() || scanning_ || library_transition_) return;
    refreshRecentGames(); // Its session puts it at the front of Recent.
    // An open editor or prompt keeps the view behind it; Home follows on the next start.
    if (exit_prompt_ || power_menu_ || gogInstallOpen() || installCardOpen() || customEditorOpen() || identifyOpen() || settingsOpen() ||
        artworkOpen() || cropOpen() || devicesOpen() || libraryDialogOpen() || gameOverlayOpen()) return;
    restore_pending_ = false; // The game wins over a startup bookmark still waiting for a store scan.
    cancelEnterHold(); cancelTabHold();
    dismissMenu(); closeQuick(); closeCategoryMenu(); closeFriends();
    menu_progress_ = quick_progress_ = category_menu_progress_ = friends_progress_ = 0;
    // The normal closing paths for libraries, details and nested views.
    for (int i = 0; i < 8 && screen_ != ScreenMode::shelves; ++i) back();
    if (screen_ != ScreenMode::shelves) return;
    if (desktop_mode_) {
        // The desktop window stays in its section; the game keeps (or regains) the selection there.
        desktop_menu_.reset(); desktop_downloads_open_ = false;
        rebuildCards(true);
        for (size_t i = 0; i < cards_.size(); ++i) if (sameTile(cards_[i].game, key)) { desktopFocus(i); break; }
        return;
    }
    const auto recent = std::find_if(categories_.begin(), categories_.end(), [](const Category& item) { return item.id == "recent"; });
    if (recent == categories_.end()) return;
    const auto category = static_cast<size_t>(recent - categories_.begin());
    const auto game = std::find_if(recent->games.begin(), recent->games.end(), [&](const Game& item) { return sameTile(item, key); });
    if (game == recent->games.end()) return;
    const auto position = static_cast<size_t>(game - recent->games.begin());
    const auto tile = [&](size_t begin, size_t end) -> std::optional<size_t> {
        for (size_t i = begin; i < end && i < cards_.size(); ++i) if (sameTile(cards_[i].game, key)) return i;
        return std::nullopt;
    };
    if (xmbActive()) {
        if (const auto found = tile(0, xmb_top_.size())) xmbFocus(*found, -1); // Recent opens the XMB tile row.
        else {
            for (size_t i = 0; i < xmb_top_.size(); ++i)
                if (xmb_top_[i].kind == GameKind::category && xmb_top_[i].app_id == category) {
                    const auto* games = xmbColumn(xmb_top_[i]);
                    int row = -1;
                    if (games) for (size_t r = 0; r < games->size(); ++r) if (sameTile((*games)[r], key)) { row = static_cast<int>(r); break; }
                    xmbFocus(i, row);
                    break;
                }
        }
    } else if (flixActive()) {
        const auto row = std::find_if(flix_rows_.begin(), flix_rows_.end(), [&](const FlixRow& item) { return item.category == category; });
        if (row != flix_rows_.end())
            if (const auto found = tile(row->begin, row->begin + row->count)) flixFocus(static_cast<size_t>(row - flix_rows_.begin()), *found - row->begin);
    } else if (metroActive()) {
        const auto page = std::find_if(metro_pages_.begin(), metro_pages_.end(), [&](const MetroPage& item) { return item.category == category; });
        if (page != metro_pages_.end())
            if (const auto found = tile(page->begin, page->begin + page->count)) metroFocus(*found);
    } else {
        categories_[category].selected = position;
        showCategory(category);
        if (const auto found = tile(0, cards_.size())) focusCard(*found);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

context_menu::Rows Launcher::menuRows() const {
    auto rows = gameMenuRows();
    rows.restricted = !profileAllows(profiles::Action::game_properties);
    rows.submenus = rows.full || rows.detail_options;
    rows.open = rows.submenus ? menu_group_ : -1;
    rows.update = rows.update && profileAllows(profiles::Action::install);
    return rows;
}

context_menu::Rows Launcher::gameMenuRows() const {
    if (!tile_menu_.empty()) { context_menu::Rows rows{}; rows.tile_actions = static_cast<int>(tile_menu_.size()); return rows; }
    if (cards_.empty()) return {};
    const auto& game = cards_[selected_].game;
    if (studioMenuTile(game)) { context_menu::Rows rows; rows.studio = true; return rows; }
    if (screen_ == ScreenMode::details) {
        context_menu::Rows rows{false, 0, false, true, !gameFolder(game).empty(), canExclude(game), !hideableCopies(game).empty(), canToggleSteamPrivate(game)};
        rows.uninstall = canUninstall(game); // Never while it runs.
        rows.update = !gameInUse(game) && gameUpdateAvailable(game);
        rows.launch = launchEditable(game);
        rows.compat = compatMenu(game);
        rows.extras = extrasAvailable(game);
        rows.shortcuts = shortcutAvailable(game, ShortcutPlace::desktop) || shortcutAvailable(game, ShortcutPlace::menu) ||
                         shortcutAvailable(game, ShortcutPlace::steam);
        rows.metadata = isGame(game) && game.kind != GameKind::catalog && !gameKey(game).empty(); // Not a store's offer.
        rows.sunshine = settings_.sunshine_enabled && rows.metadata && game.installed && !appEntry(game);
        rows.sunshine_added = rows.sunshine && settings_.sunshine_games.contains(gameKey(game));
        rows.saves = rows.metadata;
        rows.manual = menu_manual_;
        rows.merge = versions::linkable(game) && game.visibility == GameVisibility::public_game;
        // Zidentyfikuj grę… / ponownie… (an unidentified game also has Details' own button).
        rows.identify = rows.metadata && !steamArtwork(game);
        rows.manual = menu_manual_;
        rows.identified = rows.identify && !unidentifiedGame(game);
        rows.plugins = static_cast<int>(pluginContext(game).size());
        rows.remove = canRemoveFromLibrary(game) && !gameInUse(game); // Usuń z biblioteki, never while it runs.
        rows.recent = inRecent(game);
        return rows;
    }
    const auto state = sessionState(game);
    if (appEntry(game)) { // Open it, its place in the library and its picture; nothing about playing.
        context_menu::Rows rows;
        rows.full = rows.app = rows.metadata = rows.collections = rows.remove = true;
        rows.hide = !hideableCopies(game).empty();
        rows.favorite = favoritesShown();
        rows.favorited = rows.favorite && isFavorite(game);
        return rows;
    }
    context_menu::Rows rows{settings_.quick_resume && state == SessionState::running, static_cast<int>(pluginContext(game).size()), state != SessionState::none};
    rows.secondary_only = psfiveActive();
    rows.uninstall = canUninstall(game);
    rows.update = !gameInUse(game) && gameUpdateAvailable(game);
    rows.recent = inRecent(game) && state == SessionState::none; // A game in play keeps its place.
    // A game: every option at once (Details' "…" ones too), no Więcej opcji to go through.
    if (isGame(game) && game.kind != GameKind::catalog) {
        rows.full = true;
        rows.folder = !gameFolder(game).empty();
        rows.exclude = canExclude(game);
        rows.hide = !hideableCopies(game).empty();
        rows.steam_private = canToggleSteamPrivate(game);
        rows.launch = launchEditable(game);
        rows.compat = compatMenu(game);
        rows.extras = extrasAvailable(game);
        rows.shortcuts = shortcutAvailable(game, ShortcutPlace::desktop) || shortcutAvailable(game, ShortcutPlace::menu) ||
                         shortcutAvailable(game, ShortcutPlace::steam);
        rows.metadata = !gameKey(game).empty();
        rows.sunshine = settings_.sunshine_enabled && rows.metadata && game.installed;
        rows.sunshine_added = rows.sunshine && settings_.sunshine_games.contains(gameKey(game));
        rows.saves = rows.metadata;
        rows.manual = menu_manual_;
        rows.collections = rows.metadata;
        rows.merge = versions::linkable(game) && game.visibility == GameVisibility::public_game;
        rows.favorite = rows.metadata && favoritesShown();
        rows.favorited = rows.favorite && isFavorite(game);
        if (const auto* group = versions_.find(game); group && group->size() > 1) rows.versions = true;
        rows.identify = rows.metadata && !steamArtwork(game);
        rows.identified = rows.identify && !unidentifiedGame(game);
        rows.remove = canRemoveFromLibrary(game) && !gameInUse(game);
    }
    return rows;
}

Game Launcher::trackedGame(const std::string& key) const {
    std::lock_guard lock(game_activity_jobs_->mutex);
    const auto found = game_activity_jobs_->active.find(key);
    return found == game_activity_jobs_->active.end() ? Game{} : found->second.game;
}

std::shared_ptr<void> Launcher::trackedJob(const std::string& key) const {
    std::lock_guard lock(game_activity_jobs_->mutex);
    const auto found = game_activity_jobs_->active.find(key);
    return found == game_activity_jobs_->active.end() ? std::shared_ptr<void>{} : found->second.job;
}

std::vector<GameProcess> Launcher::sessionProcesses(const std::string& key, const Game& game) const {
    auto processes = quick_resume_.find(game);
    // Include processes inside the launch job tree so games started via .lnk shortcuts,
    // scripts, or external launchers (whose child .exe differs from the shortcut/wrapper path)
    // can be closed, switched to, and suspended reliably.
    if (const auto job = trackedJob(key)) {
        for (const auto& proc : launchJobProcesses(job)) {
            const bool dup = std::any_of(processes.begin(), processes.end(),
                                         [&](const GameProcess& p) { return p.pid == proc.pid; });
            if (!dup) processes.push_back(proc);
        }
    }
    return processes;
}

bool Launcher::freezeGame(const std::string& key, bool notify) {
    const auto session = game_sessions_.find(key);
    if (session == game_sessions_.end() || session->second.frozen() || !session->second.running()) return false;
    const auto game = trackedGame(key);
    auto processes = sessionProcesses(key, game);
    const auto fail = [&](const wchar_t* title, const wchar_t* reason) {
        if (notify) showNotification(NotificationKind::error, title, reason);
        return false;
    };
    if (processes.empty()) return fail(tr(L"Nie można wstrzymać gry"), tr(L"Nie znaleziono procesu gry"));
    overlay_pause_.reset(); // Held under the overlay: that ends first, one suspension at a time.
    // Write ahead: a storage failure cannot strand a newly suspended process,
    // and a crash between suspension and the final update still leaves its PID.
    FrozenGame pending{key, processes};
    if (!persistFrozenGames(&pending)) return false;
    const auto result = quick_resume_.suspend(processes);
    if (result != process_freeze::Result::ok) {
        persistFrozenGames(); // Remove the intent after rollback/exit.
        return fail(tr(L"Nie można wstrzymać gry"), result == process_freeze::Result::denied ?
            tr(L"Brak dostępu: gra działa jako administrator lub z ochroną anti-cheat") : tr(L"Gra została zamknięta"));
    }
    session->second.freeze(processes);
    trackSession(key, game, processes);
    // A process started between the scan and the suspension would keep running.
    auto late = sessionProcesses(key, game);
    std::erase_if(late, [&](const GameProcess& process) { return std::find(processes.begin(), processes.end(), process) != processes.end(); });
    if (!late.empty()) {
        pending.processes = processes;
        pending.processes.insert(pending.processes.end(), late.begin(), late.end());
        if (persistFrozenGames(&pending) && quick_resume_.suspend(late) == process_freeze::Result::ok)
            processes.insert(processes.end(), late.begin(), late.end());
    }
    session->second.freeze(processes);
    trackSession(key, game, std::move(processes));
    persistFrozenGames();
    std::erase(suspended_order_, key);
    coolingEnd(key);
    suspended_order_.push_back(key);
    frozen_trim_at_ = GetTickCount64() + 30000;
    moveSuspendedToDisk();
    warnCardFull();
    if (!anyActiveSession() && !pending_launch_) audio_.resumeMusic();
    if (!categories_.empty()) refreshRecentGames(); // Suspended games follow the running ones in Recent.
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::freezeOthers(const std::string& except) {
    std::vector<std::string> running;
    for (const auto& [key, session] : game_sessions_)
        if (key != except && !session.frozen() && session.running()) running.push_back(key);
    for (const auto& key : running) freezeGame(key, true);
}

void Launcher::resumeGame(const Game& game) {
    const auto key = gameKey(game);
    const auto session = game_sessions_.find(key);
    if (session == game_sessions_.end() || !session->second.frozen()) return;
    const auto processes = session->second.frozenProcesses();
    const auto result = quick_resume_.resume(processes);
    if (result == process_freeze::Result::denied) {
        showNotification(NotificationKind::error, tr(L"Nie można wznowić gry"), tr(L"Spróbuj ponownie"));
        return;
    }
    session->second.thaw();
    // Once resumed, path/registry telemetry also sees processes the game starts later.
    const auto tracked = trackedGame(key);
    const auto& observed = observable(tracked) ? tracked : game;
    trackSession(key, observed, observable(observed) ? std::vector<GameProcess>{} : processes);
    persistFrozenGames();
    if (!categories_.empty()) refreshRecentGames();
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (result == process_freeze::Result::gone) return; // The activity worker ends the session.
    audio_.stopMusic();
    // Focus first, then the others are suspended: a suspended game in front would leave the foreground
    // with a thread that answers nothing (and a game suspended while still in front keeps its grip on it).
    const bool focused = quick_resume_.focus(processes);
    if (settings_.quick_resume) freezeOthers(key);
    coolingStart(key);
    if (frozen_missed_devices_.erase(key) > 0 && runtime_started_)
        work_.start([processes] { process_freeze::notifyDevicesChanged(processes); });
    if (!focused) requestGameFocus(observed);
}

void Launcher::noteFrozenDevicesChanged() {
    for (const auto& [key, session] : game_sessions_)
        if (session.frozen()) frozen_missed_devices_.insert(key);
}

void Launcher::tickFrozenMemory() {
    if (!settings_.suspended_to_disk || !runtime_started_) return;
    const bool any_frozen = std::any_of(game_sessions_.begin(), game_sessions_.end(), [](const auto& entry) { return entry.second.frozen(); });
    if (!any_frozen) { frozen_trim_at_ = 0; return; }
    const ULONGLONG now = GetTickCount64();
    if (!frozen_trim_at_) { frozen_trim_at_ = now + 30000; return; }
    if (now < frozen_trim_at_) return;
    frozen_trim_at_ = now + 30000;
    moveSuspendedToDisk();
}

// Removing the session here bypasses the poller's normal end-of-game callback.
void Launcher::forgetClosedGame(const std::string& key, const Game& game, std::wstring_view reason) {
    const auto it = game_sessions_.find(key);
    if (it == game_sessions_.end()) return;
    const bool frozen = it->second.frozen();
    const bool played = it->second.running() || frozen;
    const auto ms = it->second.playedMs();
    game_sessions_.erase(it);
    launched_here_.erase(key);
    frozen_missed_devices_.erase(key);
    {
        std::lock_guard lock(game_activity_jobs_->mutex);
        game_activity_jobs_->active.erase(key);
        game_activity_jobs_->generation.fetch_add(1);
        game_activity_jobs_->wake.notify_one();
    }
    launchFlagsEnd(key, reason);
    if (frozen) persistFrozenGames();
    endRecompSession(key);
    if (played) finishPlayedGame(game, ms);
    updateAwake();
}

// "Zamknij grę": ends the game's processes at once, like quitting on a console.
// A suspended game cannot answer a close request, so there is no graceful path.
// A game launched through Aurelia is closed the same way: its processes, found under its folder,
// end here and Aurelia's `play` returns with them. Only when none is found yet does Aurelia stop
// the process it recorded (aureliaStop), and the game counts as closed when `play` returns.
void Launcher::closeGame(const Game& game) {
    const bool aurelia = aurelia_active_ && aurelia::validGame(game) && aurelia_playing_.contains(game.app_id);
    const auto key = gameKey(game);
    const auto session = game_sessions_.find(key);
    if (session == game_sessions_.end()) { if (aurelia) aureliaStop(game); return; }
    const bool frozen = session->second.frozen();
    auto tracked = trackedGame(key);
    if (!observable(tracked)) tracked = game;
    const auto processes = frozen ? session->second.frozenProcesses() : sessionProcesses(key, tracked);
    if (processes.empty() && aurelia && !frozen) { aureliaStop(game); return; }
    if (processes.empty()) {
        const auto job = trackedJob(key);
        const bool job_alive = job && readLaunchJob(job) == GameActivity::running;
        if (!frozen && (quick_resume_.protected_alive(tracked) || job_alive)) {
            showNotification(NotificationKind::error, tr(L"Nie można zamknąć gry"), tr(L"Brak dostępu: gra działa jako administrator lub z ochroną anti-cheat"));
            return;
        }
        // No live process (nor protected anti-cheat process) remains: clear the stale session so
        // updates and Play are never permanently deadlocked by a phantom running entry.
        diagnostics::log("info", "Cleared stale game session (no process found): " + text_encoding::utf8Lenient(tracked.name.empty() ? game.name : tracked.name));
        forgetClosedGame(key, tracked, L"Cleared stale session");
        if (!anyActiveSession() && !pending_launch_) audio_.resumeMusic();
        if (!categories_.empty()) refreshRecentGames();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (quick_resume_.terminate(processes) == process_freeze::Result::denied) {
        showNotification(NotificationKind::error, tr(L"Nie można zamknąć gry"), tr(L"Brak dostępu: gra działa jako administrator lub z ochroną anti-cheat"));
        return;
    }
    // An explicit close ends the session now, without the exit debounce.
    forgetClosedGame(key, tracked, L"Closed from Launchme");
    if (!anyActiveSession() && !pending_launch_) audio_.resumeMusic();
    if (!categories_.empty()) refreshRecentGames(); // No longer pinned to the front of Recent.
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// "Graj" on a game that already runs switches to it instead of starting it again. This holds
// whatever the experimental options say: a second copy of a running game is never started.
bool Launcher::switchToGame(const Game& game) {
    if (overlay_quiet_) overlay_pause_.reset(); // Held in front, it would not let the focus go to another.
    const auto state = sessionState(game);
    if (state == SessionState::frozen) { dismissMenu(); resumeGame(game); return true; }
    const auto key = gameKey(game);
    const auto session = game_sessions_.find(key);
    if (session == game_sessions_.end() || session->second.frozen()) return false;
    if (!session->second.running()) {
        // Dispatched, not seen yet (a client starting, Steam updating it). A second press within
        // that time is not a second start; after a while it is a deliberate retry.
        if (GetTickCount64() - session->second.startedAt() >= 20000) return false;
        dismissMenu();
        showNotification(NotificationKind::launch, game.name, tr(L"Gra się uruchamia…"));
        return true;
    }
    auto tracked = trackedGame(key);
    if (!observable(tracked)) tracked = game;
    const auto processes = sessionProcesses(key, tracked);
    const auto job = trackedJob(key);
    if (processes.empty() && !quick_resume_.protected_alive(tracked) && !(job && readLaunchJob(job) == GameActivity::running)) {
        // Stale session with no live process: clear it so Play launches the game instead of doing nothing.
        diagnostics::log("info", "Play cleared stale game session (no process found): " + text_encoding::utf8Lenient(tracked.name.empty() ? game.name : tracked.name));
        forgetClosedGame(key, tracked, L"Cleared stale session on Play");
        if (!categories_.empty()) refreshRecentGames();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return false;
    }
    dismissMenu();
    audio_.stopMusic();
    const bool focused = !processes.empty() && quick_resume_.focus(processes); // Before the others are suspended (resumeGame).
    if (settings_.quick_resume) freezeOthers(key);
    if (!focused) requestGameFocus(tracked);
    return true;
}

void Launcher::resumeFrozenGames() {
    bool resumed = false, denied = false;
    for (auto& [key, session] : game_sessions_) {
        if (!session.frozen()) continue;
        const auto processes = session.frozenProcesses();
        if (quick_resume_.resume(processes) == process_freeze::Result::denied) { denied = true; continue; }
        frozen_missed_devices_.erase(key);
        session.thaw();
        const auto tracked = trackedGame(key);
        trackSession(key, tracked, observable(tracked) ? std::vector<GameProcess>{} : processes);
        resumed = true;
    }
    persistFrozenGames();
    if (denied) showNotification(NotificationKind::error, tr(L"Nie można wznowić gry"), tr(L"Spróbuj ponownie"));
    if (resumed) { audio_.stopMusic(); if (!categories_.empty() && !closing_) refreshRecentGames(); InvalidateRect(hwnd_, nullptr, FALSE); }
}

bool Launcher::persistFrozenGames(const FrozenGame* pending) {
    std::vector<FrozenGame> frozen;
    for (const auto& [key, session] : game_sessions_)
        if (session.frozen() && (!pending || pending->key != key)) frozen.push_back({key, session.frozenProcesses()});
    if (pending) frozen.push_back(*pending);
    if (frozen_state_readable_ && quick_resume_.save(quickResumeFile(), frozen)) return true;
    showNotification(NotificationKind::error, tr(L"Nie można zapisać stanu wstrzymanych gier"), L"");
    return false;
}

// Games left suspended by an earlier launcher (exit prompt, crash) come back as
// suspended sessions. With the feature off they are resumed immediately.
void Launcher::restoreFrozenGames() {
    auto records = process_freeze::load(quickResumeFile());
    frozen_state_readable_ = records.has_value();
    if (!records) {
        showNotification(NotificationKind::error, tr(L"Nie można odczytać stanu wstrzymanych gier"), L"");
        return; // Do not replace an unreadable journal with an empty one.
    }
    bool denied = false;
    for (auto& record : *records) {
        if (!quick_resume_.alive(record.processes)) continue;
        if (!settings_.quick_resume) {
            if (quick_resume_.resume(record.processes) != process_freeze::Result::denied) continue;
            denied = true; // Retain both the durable record and a retryable session.
        }
        auto [session, inserted] = game_sessions_.try_emplace(record.key, GetTickCount64());
        if (!inserted) continue;
        session->second.freeze(record.processes);
        Game placeholder;
        placeholder.kind = GameKind::store; // Never observable: exact processes decide its end.
        trackSession(record.key, placeholder, std::move(record.processes));
    }
    persistFrozenGames();
    if (denied) showNotification(NotificationKind::error, tr(L"Nie można wznowić gry"), tr(L"Spróbuj ponownie"));
}

bool Launcher::requestClose() {
    // Zamknięcie okna chowa do zasobnika (tray.cpp): the window's ✕, Alt+F4 and the taskbar hide it;
    // Zamknij launchme (the icon's menu, the power menu) asked to quit.
    const bool quit = std::exchange(quit_requested_, false);
    if (!closing_ && !quit && closeToTray()) return true;
    stopLaunchAnimation();
    if (closing_) return !close_ready_;
    // A child does not leave Tryb TV for the computer behind it without a grown-up (nor by closing Launchme).
    if (!desktop_mode_ && !profiles_.sign_in.start && !profiles_.sign_in.leaving && !std::exchange(profiles_.leave_approved, false) &&
        profiles::allows(currentProfile(), profiles::Action::leave) == profiles::Answer::ask_pin) {
        leaveTray();
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        askAdministrator([this] { profiles_.leave_approved = quit_requested_ = true; PostMessageW(hwnd_, WM_CLOSE, 0, 0); });
        return true;
    }
    if (gameOverlayOpen()) overlayDashboard();
    if (exit_prompt_) return true;
    const auto frozen = std::count_if(game_sessions_.begin(), game_sessions_.end(), [](const auto& entry) { return entry.second.frozen(); });
    if (frozen && settings_.suspended_on_exit == 2) resumeFrozenGames();
    if (!frozen || settings_.suspended_on_exit) { beginClose(); return true; }
    stopScreensaver(false);
    dismissMenu(); closeQuick(); closeCategoryMenu(); closeFriends(); cancelEnterHold();
    // Closed from the taskbar while minimized (or from the tray while hidden): the question must be visible.
    leaveTray();
    if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
    prompt_kind_ = PromptKind::exit;
    exit_prompt_ = static_cast<int>(exit_prompt::Choice::resume);
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::beginClose() {
    if (closing_) return;
    closing_ = true;
    removeTrayIcon();
    close_started_ = last_frame_ = std::chrono::steady_clock::now();
    pending_launch_ = false;
    cancelBootVideo();
    cancelGameFocus();
    cancelEnterHold(); cancelTabHold(); pointerUp(true);
    controller_input_.stopRumble();
    dualsense_.dsx_server.stop();
    resetDualSenseGameOverrides();
    stopDualSenseBridge(); // The bridge reveals the Bluetooth pads it hid before launchme is gone.
    audio_.cancelPendingMusic(); audio_.stopMusic();
    POINT cursor{};
    if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(nullptr);
    if (!settings_.exit_animation) {
        exit_progress_ = 1.0f;
        close_ready_ = PostMessageW(hwnd_, WM_CLOSE, 0, 0) != FALSE;
        return;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::tickClose(std::chrono::steady_clock::time_point now) {
    if (close_ready_) return;
    exit_progress_ = std::clamp(std::chrono::duration<float>(now - close_started_).count(), 0.0f, 1.0f);
    audio_.update(std::clamp(std::chrono::duration<float>(now - last_frame_).count(), 0.0f, 0.05f));
    last_frame_ = now;
    // Present a fully black frame before allowing WM_CLOSE through. A minimized
    // window has no paint loop, so its exit still completes after the same second.
    if (exit_progress_ >= 1 && (exit_black_painted_ || IsIconic(hwnd_) || !IsWindowVisible(hwnd_))) {
        // Posted, never destroyed here: WM_DESTROY deletes this Launcher.
        close_ready_ = PostMessageW(hwnd_, WM_CLOSE, 0, 0) != FALSE;
    } else InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::exitPromptMove(int amount) {
    if (!exit_prompt_) return;
    const int next = std::clamp(*exit_prompt_ + amount, 0, exit_prompt::count - 1);
    if (next == *exit_prompt_) { navigationBoundary(); return; }
    exit_prompt_ = next;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::exitPromptAccept() {
    if (!exit_prompt_) return;
    const auto choice = static_cast<exit_prompt::Choice>(*exit_prompt_);
    exit_prompt_.reset();
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (prompt_kind_ == PromptKind::uninstall) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 uninstall, 1 open its folder first, 2 cancel.
        const auto game = std::exchange(uninstall_game_, Game{});
        const auto silent = std::exchange(uninstall_silent_, GameAction{});
        if (index == 0) { if (!askUninstallPrefix(game, silent)) uninstallManagedGame(game, silent); }
        else if (index == 1 && game.install_directory.is_absolute())
            execute_(hwnd_, GameAction{game.install_directory.wstring(), {}, {}, ActionKind::open_client});
        return;
    }
    if (prompt_kind_ == PromptKind::steam_game_save) {
        prompt_kind_ = PromptKind::exit;
#ifndef _WIN32
        steamGameAnswer(static_cast<int>(choice)); // 0 live from Steam's next start, 1 after Steam closes, 2 nothing.
#endif
        return;
    }
    if (prompt_kind_ == PromptKind::uninstall_prefix) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 the prefix goes too, 1 it stays, 2 nothing happens.
        const auto game = std::exchange(uninstall_game_, Game{});
        const auto silent = std::exchange(uninstall_silent_, GameAction{});
        const auto prefix = std::exchange(uninstall_prefix_, {});
        uninstall_prefix_users_.clear();
        if (index == 0) uninstallManagedGame(game, silent, prefix);
        else if (index == 1) uninstallManagedGame(game, silent);
        return;
    }
    if (prompt_kind_ == PromptKind::remove) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 remove it from the library, 1 its editor, 2 cancel.
        const auto game = std::exchange(remove_game_, Game{});
        if (index == 0) {
            if (gameInUse(game)) return;
            if (removeCustomGame(game.source_id)) showNotification(NotificationKind::launch, tr(L"Usunięto z biblioteki"), game.name);
            else showNotification(NotificationKind::error, tr(L"Nie udało się zapisać listy gier."), game.name);
        } else if (index == 1) openCustomEditor(game.source_id);
        return;
    }
    if (prompt_kind_ == PromptKind::forget_search) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 this one, 1 all of them, 2 cancel.
        if (index == 0 || index == 1) forgetSearch(index == 1);
        return;
    }
    if (prompt_kind_ == PromptKind::exclude) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 exclude it, 1 only hide it (Ctrl+H shows it), 2 cancel.
        const auto game = std::exchange(exclude_game_, Game{});
        auto selection = std::exchange(exclude_selection_, {});
        if (!selection.empty()) {
            if (index == 0) { desktop_marked_.clear(); excludeGames(selection); }
            else if (index == 1) desktopBatch(desktop_ui::Action::hide, selection);
        } else if (index == 0) excludeGame(game);
        else if (index == 1 && !hiddenInLauncher(game)) toggleHidden(game);
        return;
    }
    if (prompt_kind_ == PromptKind::blocking_games) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 close all & continue, 1 exclude & continue (or close only), 2 cancel.
        const auto list = std::exchange(blocking_games_, {});
        const auto action = blocked_action_;
        const auto switch_game = std::exchange(blocked_switch_game_, Game{});
        if (index == 2 || list.empty()) return;
        const bool steam_only = action != BlockedAction::update;
        const bool can_exclude = std::all_of(list.begin(), list.end(), [&](const BlockingGame& b) { return !b.frozen && canExclude(b.game); });
        const auto proceed = [&] {
            if (blockingGame(steam_only)) return;
            if (action == BlockedAction::update) updateAction(true);
            else if (action == BlockedAction::steam_install) steamInstallAccept();
            else if (action == BlockedAction::steam_switch && isGame(switch_game)) launchGame(switch_game);
        };
        if (index == 0) {
            for (const auto& item : list) closeGame(item.game);
            proceed();
        } else if (index == 1) {
            if (can_exclude) {
                for (const auto& item : list) excludeGame(item.game);
                proceed();
            } else {
                for (const auto& item : list) closeGame(item.game);
            }
        }
        return;
    }
    if (prompt_kind_ == PromptKind::delete_collection) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 delete it, 1 hide it on (or show it again on) the home screen, 2 cancel.
        const auto key = std::exchange(delete_collection_key_, std::string{});
        const auto found = std::find_if(settings_collections_.begin(), settings_collections_.end(),
                                        [&](const SteamCollection& c) { return collectionKey(account_, c) == key; });
        if (found == settings_collections_.end() || index == 2) return;
        const auto collection = *found;
        if (index == 0) {
            settings_state_.subcontrol = 0; // The next row's switch, not a trash it may not have.
            deleteCollection(collection);
            showNotification(NotificationKind::launch, tr(L"Usunięto kolekcję"), collection.name);
        } else {
            if (!settings_.hidden_collections.erase(key)) settings_.hidden_collections.insert(key);
            settingsChanged(true);
        }
        audio_.context();
        return;
    }
    if (prompt_kind_ == PromptKind::restore_saves) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 restore, 1 back up the current saves instead, 2 cancel.
        const auto game = std::exchange(restore_game_, Game{});
        if (index == 0) gameSaves(game, true, false);
        else if (index == 1) gameSaves(game, false, false);
        return;
    }
    if (prompt_kind_ == PromptKind::cloud_saves) {
        prompt_kind_ = PromptKind::exit;
        storeCloudAnswer(static_cast<int>(choice));
        return;
    }
    if (prompt_kind_ == PromptKind::steam_controller) {
        prompt_kind_ = PromptKind::exit;
        if (static_cast<int>(choice) == 0) {
            settings_.steam_controller = true;
            controller_input_.steamController(true);
        } else if (static_cast<int>(choice) == 2) settings_.steam_controller_prompt_dismissed = true;
        else return;
        settingsChanged();
        return;
    }
    if (prompt_kind_ == PromptKind::dualsense_bt) {
        prompt_kind_ = PromptKind::exit;
        dualSenseOfferAnswer(static_cast<int>(choice)); // 0 install or switch on, 1 later, 2 never ask again.
        return;
    }
    if (prompt_kind_ == PromptKind::fullscreen) {
        prompt_kind_ = PromptKind::exit;
        fullscreenAnswer(static_cast<int>(choice)); // 0 repair, 1 later, 2 never ask again.
        return;
    }
    if (prompt_kind_ == PromptKind::move_videos) {
        prompt_kind_ = PromptKind::exit;
        const int index = static_cast<int>(choice); // 0 move them, 1 leave them where they are, 2 cancel.
        if (index == 2) return;
        const auto from = video_move_from_, to = video_move_to_;
        settings_.video_folder = to == userConfigDirectory() / L"media" ? std::filesystem::path{} : to;
        settingsChanged(); audio_.context();
        if (index == 0) moveVideoFolder(from, to);
        return;
    }
    if (choice == exit_prompt::Choice::cancel) return;
    if (choice == exit_prompt::Choice::resume) resumeFrozenGames();
    // Suspended games stay listed in quick-resume.txt for the next launcher start.
    beginClose();
}

void Launcher::exitPromptKey(WPARAM key, bool repeated) {
    if (key == VK_UP || key == VK_LEFT || key == 'W' || key == 'A') exitPromptMove(-1);
    else if (key == VK_DOWN || key == VK_RIGHT || key == 'S' || key == 'D') exitPromptMove(1);
    else if ((key == VK_RETURN || key == VK_SPACE) && !repeated) exitPromptAccept();
    else if (key == VK_ESCAPE || key == VK_BACK) { exit_prompt_.reset(); prompt_kind_ = PromptKind::exit; InvalidateRect(hwnd_, nullptr, FALSE); }
}

void Launcher::exitPromptClick(float x, float y) {
    const auto view = renderer_.viewport();
    const exit_prompt::Layout layout{view.width, view.height, promptHasBody()};
    const int choice = layout.hit(x, y);
    if (choice >= 0) { exit_prompt_ = choice; exitPromptAccept(); }
    else if (!layout.panel().contains(x, y)) { exit_prompt_.reset(); prompt_kind_ = PromptKind::exit; InvalidateRect(hwnd_, nullptr, FALSE); }
}
