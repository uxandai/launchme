#include "launcher.hpp"
#include "../ui/install_card.hpp"
#include "../platform/text_encoding.hpp"
#include <algorithm>
#include <shlobj.h>

void Launcher::initializeEpic() {
    const auto root = userConfigDirectory();
    epic_service_ = epic::makeService(epic::makeBackend(), epic::makeVault(root / L"accounts" / L"epic.session"), epic::makeRunner(root),
        [root] { return epic::prepareConfig(root / L"accounts" / L"epic-client.bin"); });
    epic_service_->submit(epic::Command::restore);
    std::lock_guard lock(store_gateway_->mutex); store_gateway_->epic = epic_service_.get(); // Plugins' store requests.
}
void Launcher::epicCommand(epic::Command command, std::string account) {
    if (!epic_service_) return;
    if (command == epic::Command::connect && epic_service_->busy()) {
        showNotification(NotificationKind::error, L"Epic Games", tr(L"Najpierw dokończ lub anuluj bieżące pobieranie."));
        return;
    }
    if (command == epic::Command::sync && (epic_service_->busy() || epic_state_.state == epic::State::preparing ||
        epic_state_.state == epic::State::signing_in || epic_state_.state == epic::State::verifying)) return;
    if (command == epic::Command::connect && (gog_state_.state == gog::State::preparing || gog_state_.state == gog::State::signing_in || gog_state_.state == gog::State::verifying)) gogCommand(gog::Command::cancel);
    if (command == epic::Command::complete) {
        epic_service_->submit(command, std::move(settings_secret_input_)); settings_secret_input_.clear();
        settings_state_.editing = false; epic_state_.state = epic::State::verifying;
    } else {
        epic_service_->submit(command, std::wstring(account.begin(), account.end()));
        if (command == epic::Command::connect) {
            epic_enable_on_connect_ = true;
            epic_state_.state = epic::State::preparing;
            epic_state_.failure = epic::Failure::none;
        } else if (command == epic::Command::logout) {
            epic_enable_on_connect_ = false;
            clearSecretInput();
            settings_state_.editing = false;
            if (!account.empty() && epic_state_.accounts.size() > 1) {
                // Keep the remaining accounts visible until the vault confirms the removal.
                epic_launch_pending_ = false;
                epic_state_.state = epic::State::syncing;
                buildSettingsRows();
                return;
            }
            resetStoreUpdates(GameSource::epic);
            epic_state_ = {}; epic_launch_pending_ = false;
            if (gog_install_ui_.game.source == GameSource::epic) { gog_install_ui_.snapshot.state = gog::InstallState::none; applyGogInstallProgress(); gog_install_ui_ = {}; }
            for (auto* games : {&store_library_, &store_private_library_})
                std::erase_if(*games, [](const Game& game) { return game.source == GameSource::epic && !game.account_id.empty(); });
            restore_pending_ = false; library_state_.bookmark.reset(); library_state_dirty_ = true;
            const auto epic_game = [](const Game& g) { return g.source == GameSource::epic && !g.account_id.empty(); };
            closeEditorsFor(epic_game);
            if (screen_ == ScreenMode::details && !detail_games_.empty() && epic_game(detail_games_[0])) { suspendDetails(); showCategory(0); }
            if (pending_game_.source == GameSource::epic) pending_launch_ = false;
            {
                std::lock_guard lock(jobs_->mutex); ++jobs_->generation;
                jobs_->jobs.clear(); jobs_->secondary.clear(); jobs_->prefetch.clear(); jobs_->requested.clear();
            }
            pc_token_->fetch_add(1); buildShelves();
            if (screen_ == ScreenMode::search) updateSearch();
            else if (screen_ == ScreenMode::library || screen_ == ScreenMode::shelves) rebuildCards(false);
            refreshPcLibraries();
        } else if (command == epic::Command::sync) epic_state_.state = epic::State::syncing;
        else if (command == epic::Command::cancel) {
            epic_enable_on_connect_ = false;
            clearSecretInput();
            settings_state_.editing = false; epic_state_.state = epic_state_.account.empty() ? epic::State::disconnected : epic::State::offline;
        }
    }
    buildSettingsRows();
}
void Launcher::pollEpic() {
    if (!epic_service_) return;
    if (auto next = epic_service_->take()) {
        const bool changed = !epic_initial_ready_ || next->account != epic_state_.account || next->synced_at != epic_state_.synced_at || next->games.size() != epic_state_.games.size() ||
            next->accounts != epic_state_.accounts || next->owners != epic_state_.owners;
        epic_initial_ready_ = true;
        if (epic_state_.state == epic::State::signing_in && next->state != epic::State::signing_in && editingSecret() && settings_rows_[settings_state_.row()].id == settings_ui::Id::epic_callback) {
            clearSecretInput(); settings_state_.editing = false;
        }
        if (epic_state_.account != next->account || epic_state_.owners != next->owners) resetStoreUpdates(GameSource::epic);
        epic_state_ = std::move(*next);
        const bool open_callback = !epic_state_.browser_url.empty();
        if (open_callback) {
            const auto url = std::move(epic_state_.browser_url); epic_state_.browser_url.clear();
            if (execute_(hwnd_, {url, {}, {}, ActionKind::open_client}) <= 32) {
                epicCommand(epic::Command::cancel); showNotification(NotificationKind::error, L"Epic Games", tr(L"Nie można otworzyć przeglądarki."));
            }
        }
        if (epic_enable_on_connect_ && !epic_state_.account.empty() &&
            (epic_state_.state == epic::State::connected || epic_state_.state == epic::State::syncing)) {
            epic_enable_on_connect_ = false;
            if (settings_.enabled_pc_sources.insert("epic").second) settingsChanged(true);
        }
        if (changed) { pc_token_->fetch_add(1); refreshPcLibraries(); giveawayOwned(); }
        if (settingsOpen()) {
            buildSettingsRows();
            if (open_callback && epic_state_.state == epic::State::signing_in && settings_state_.category == static_cast<int>(settings_ui::Category::library) && settings_state_.platform() == GameSource::epic) {
                const auto row = std::find_if(settings_rows_.begin(), settings_rows_.end(), [](const auto& r) { return r.id == settings_ui::Id::epic_callback; });
                if (row != settings_rows_.end()) {
                    settings_state_.selected[settings_state_.category] = static_cast<int>(row - settings_rows_.begin());
                    settings_state_.editing = settings_state_.options = true; clearSecretInput(); settings_secret_selected_ = true; ensureSettingVisible();
                }
            }
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    takeEpicExtras();
    if (auto next = epic_service_->takeInstall(); next && gog_install_ui_.game.source == GameSource::epic) {
        if (next->product.empty()) { gog_install_ui_.snapshot.state = gog::InstallState::none; applyGogInstallProgress(); gog_install_ui_ = {}; }
        else if (next->product == gog_install_ui_.game.source_id) {
            const auto previous_state = gog_install_ui_.snapshot.state;
            next->choices = std::move(gog_install_ui_.snapshot.choices); // The service does not know them.
            gog_install_ui_.snapshot = std::move(*next); applyGogInstallProgress();
            const auto& status = gog_install_ui_.snapshot;
            if (status.state == gog::InstallState::completed) {
                markCompletedInstall(gog_install_ui_.game); storeUpdateInstalled(gog_install_ui_.game);
                if (previous_state != gog::InstallState::completed) downloadFinished(gog_install_ui_.game.name, &gog_install_ui_.game);
            }
            if (!status.busy()) { pc_token_->fetch_add(1); refreshPcLibraries(); }
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (auto result = epic_service_->takeLaunch()) {
        const bool requested = epic_launch_pending_; epic_launch_pending_ = false;
        const auto choice = std::exchange(launch_set_now_, {});
        if (!requested) return;
#ifndef _WIN32
        // Epic's Windows game: in its own prefix, with the options from its Proton / Wine page.
        if (result->action && compatGame(result->game)) result->action.compat = launch_options_store::compatLaunch(result->game);
#endif
        if (const auto* set = launchSet(choice.key, choice.index); set && result->action && choice.key == gameKey(result->game) && !set->options.empty())
            result->action.arguments += L" " + set->options; // Wersje.
        // Opcje uruchamiania's switches; the action's arguments hold Epic's token: not logged.
        if (result->action) launchFlagsBegin(result->game, nullptr);
        if (result->action && execute_(hwnd_, result->action) > 32) {
            if (settings_.launch_animation) startLaunchAnimation(result->game);
            else audio_.launch();
            audio_.stopMusic(); beginGameSession(result->game);
            if (settings_.quick_resume) freezeOthers(gameKey(result->game));
        } else {
            launchFlagsEnd(gameKey(result->game), L"Not started");
            showNotification(NotificationKind::error, L"Epic Games", tr(L"Nie udało się uruchomić gry. Sprawdź połączenie i konto Epic."));
        }
        SecureZeroMemory(result->action.arguments.data(), result->action.arguments.size() * sizeof(wchar_t));
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}
bool Launcher::chooseEpicAccount(Game& game, library_manager_ui::EpicPick pick, bool via_steam) {
    if (game.source != GameSource::epic || epic_state_.accounts.empty()) return false;
    const auto pref = settings_.epic_launch_accounts.find(game.source_id);
    const auto id = epic_state_.resolve(game, pref == settings_.epic_launch_accounts.end() ? std::string{} : pref->second);
    if (!id.empty()) { game.epic_player = id; return false; }
    const auto owners = epic_state_.owners.find(game.source_id);
    if (!game.epic_player.empty() || owners == epic_state_.owners.end() || owners->second.empty()) {
        showNotification(NotificationKind::error, game.name, tr(L"Połącz konto Epic w Ustawieniach → Biblioteka."));
        return true;
    }
    auto& ui = library_dialog_;
    ui = {}; ui.open = true; ui.page = library_manager_ui::Page::pick_set;
    ui.game = game; ui.account = account_; ui.epic_pick = pick; ui.epic_via_steam = via_steam;
    ui.title = std::wstring(tr(L"Konto Epic")) + L"  ·  " + game.name;
    for (const auto& owner : owners->second) ui.rows.push_back({epic_state_.accountLabel(owner), {}, owner});
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); cancelEnterHold();
    audio_.drawer(); InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}
void Launcher::epicAccountChosen() {
    using library_manager_ui::EpicPick;
    auto& ui = library_dialog_;
    Game game = ui.game;
    game.epic_player = ui.rows[ui.focus].key;
    const auto pick = ui.epic_pick;
    const bool via_steam = ui.epic_via_steam;
    ui = {};
    mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
    InvalidateRect(hwnd_, nullptr, FALSE);
    switch (pick) {
    case EpicPick::launch: launchGame(game, via_steam); break;
    case EpicPick::install: openEpicInstall(game); break;
    case EpicPick::extras: openExtras(game); break;
    case EpicPick::saves: storeCloudActivate(game); break;
    default: break;
    }
}
void Launcher::openEpicInstall(const Game& original) {
    Game game = original;
    if (game.giveaway_ends) { claimGiveaway(game); return; } // Not owned yet.
    if (!epic_service_ || epic_state_.account.empty()) return;
    const bool same = gog_install_ui_.game.source == GameSource::epic && gog_install_ui_.game.source_id == game.source_id;
    if (same && gog_install_ui_.snapshot.busy()) game.epic_player = gog_install_ui_.game.epic_player;
    if (chooseEpicAccount(game, library_manager_ui::EpicPick::install)) return;
    if ((gog_install_ui_.snapshot.busy() && gog_install_ui_.game.source != GameSource::epic) ||
        (gog_service_ && gog_service_->installBusy()) || (epic_service_->busy() && !same)) {
        queueInstall(game); return; // Its turn comes (install_queue.cpp).
    }
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); cancelEnterHold();
    if (!same || gog_install_ui_.game.epic_player != game.epic_player) {
        gog_install_ui_ = {}; gog_install_ui_.game = game;
        PWSTR path = nullptr; std::filesystem::path root = userConfigDirectory();
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &path))) { root = path; CoTaskMemFree(path); }
        auto& request = gog_install_ui_.request; request.product = game.source_id;
        request.install_directory = root / L"Games" / (L"Epic-" + text_encoding::wide(game.source_id));
        request.owner_window = reinterpret_cast<uintptr_t>(hwnd_);
        gog_install_ui_.snapshot.product = game.source_id; gog_install_ui_.snapshot.state = gog::InstallState::ready;
        if constexpr (hostGameSystem() == GameSystem::mac) // The game's own macOS build first; without one Legendary takes Windows'.
            gog_install_ui_.snapshot.choices = {{"mac", tr(L"macOS, a gdy jej nie ma: Windows"), {}, 0, GameSystem::mac}, {"windows", {}, {}, 0, GameSystem::windows}};
        if (!game.epic_partner.empty()) { gog_install_ui_.snapshot.state = gog::InstallState::error; gog_install_ui_.snapshot.error = gog::InstallError::unavailable; }
        gog_install_ui_.row = install_card::action; // Everything has its default: one press installs.
        askEpicExtras();
    }
    gog_install_ui_.open = true; InvalidateRect(hwnd_, nullptr, FALSE);
}
// What of the game in the dialog is optional: Legendary answers in a few seconds, meanwhile everything else works.
void Launcher::askEpicExtras() {
    auto& ui = gog_install_ui_;
    if (!epic_service_ || ui.game.source != GameSource::epic || !ui.game.epic_partner.empty() || ui.snapshot.busy()) return;
    ui.extras = {}; ui.extras_before = {}; ui.asked = gog_install_ui::State::Asked::waiting;
    epic_service_->askExtras(ui.game, gog_install_ui::system(ui));
}
void Launcher::takeEpicExtras() {
    using Asked = gog_install_ui::State::Asked;
    auto answer = epic_service_->takeExtras();
    auto& ui = gog_install_ui_;
    if (answer && answer->extras && ui.asked == Asked::known && ui.game.source == GameSource::epic && answer->product == ui.game.source_id && answer->system == gog_install_ui::system(ui)) {
        // The same list with its DLC's sizes; the player may have switched something already.
        for (const auto& item : answer->extras->items) for (auto& shown : ui.extras.items)
            if (shown.id == item.id && !shown.disk) { shown.disk = item.disk; shown.download = item.download; }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!answer || ui.asked != Asked::waiting || ui.game.source != GameSource::epic || answer->product != ui.game.source_id || answer->system != gog_install_ui::system(ui)) return;
    if (answer->extras) {
        ui.extras = std::move(*answer->extras);
        ui.extras_before = epic::extrasChoice(ui.extras);
        ui.asked = Asked::known;
        if (ui.extras_only) {
            ui.first = 0;
            ui.row = ui.extras.items.empty() ? install_card::close : install_card::extra0;
        }
    } else if (!ui.extras_retried && ui.open && !ui.snapshot.busy()) { ui.extras_retried = true; askEpicExtras(); } // A sync went first.
    else ui.asked = Asked::failed;
    InvalidateRect(hwnd_, nullptr, FALSE);
}
// Dodatki gry…: the parts of an installed game, to add and to take away.
bool Launcher::extrasAvailable(const Game& game) const {
    if (!game.extras || !game.installed || !profileAllows(profiles::Action::install)) return false;
    return game.source == GameSource::epic ? game.epic_managed && epic_service_ && !epic_state_.account.empty() :
        game.source == GameSource::gog && gog_service_ && !gog_state_.account.empty();
}
void Launcher::openExtras(const Game& original) {
    Game game = original;
    if (!extrasAvailable(game)) return;
    if (gog_install_ui_.snapshot.busy() || (epic_service_ && epic_service_->busy()) || (gog_service_ && gog_service_->installBusy())) {
        showNotification(NotificationKind::error, game.name, tr(L"Najpierw dokończ lub anuluj bieżące pobieranie.")); return;
    }
    if (game.source == GameSource::gog) { openGogExtras(game); return; }
    if (chooseEpicAccount(game, library_manager_ui::EpicPick::extras)) return;
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); cancelEnterHold();
    auto& ui = gog_install_ui_;
    ui = {}; ui.game = game;
    ui.request.product = game.source_id; ui.request.install_directory = game.install_directory;
    ui.request.owner_window = reinterpret_cast<uintptr_t>(hwnd_);
    ui.snapshot.product = game.source_id; ui.snapshot.state = gog::InstallState::ready;
    if constexpr (hostGameSystem() == GameSystem::mac) // The build that is installed.
        ui.snapshot.choices = {{"installed", {}, {}, 0, game.executable.wstring().find(L".app/") != std::wstring::npos ? GameSystem::mac : GameSystem::windows}};
    ui.extras_only = ui.picking = true;
    ui.row = install_card::close;
    askEpicExtras();
    ui.open = true; InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::epicInstallAccept() {
    if (!epic_service_ || !profileMay(profiles::Action::install)) return;
    auto& ui = gog_install_ui_;
    if (!ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::completed) {
        // The player's own choice; without one an update keeps the game's parts as they are.
        const bool known = ui.asked == gog_install_ui::State::Asked::known;
        ui.request.extras.reset();
        if (known && (!ui.extras.installed || gog_install_ui::extrasChanged(ui))) ui.request.extras = epic::extrasChoice(ui.extras);
        ui.request.extras_only = ui.extras_only && !ui.extras.outdated;
        if (ui.extras_only && !ui.request.extras) return;
        ui.picking = false;
    }
    if (ui.snapshot.state == gog::InstallState::installing) return;
    if (ui.snapshot.busy()) epic_service_->cancelOperation();
    else if (ui.snapshot.state == gog::InstallState::completed) gogInstallKey(VK_ESCAPE, false);
    else if (ui.request.system = gog_install_ui::system(ui); ui.game.epic_partner.empty() && epic_service_->install(ui.game, ui.request)) {
        downloadQueued(ui.game.name);
        ui.snapshot.state = gog::InstallState::loading; ui.snapshot.error = gog::InstallError::none;
    }
}
void Launcher::startEpicGame(const Game& game) {
    if (!epic_service_ || epic_state_.account.empty()) { showNotification(NotificationKind::error, L"Epic Games", tr(L"Połącz konto Epic w Ustawieniach → Biblioteka.")); return; }
    if (epic_launch_pending_ || !epic_service_->launch(game)) { showNotification(NotificationKind::error, L"Epic Games", tr(L"Najpierw dokończ lub anuluj bieżące pobieranie.")); return; }
    epic_launch_pending_ = true; dismissMenu();
}
