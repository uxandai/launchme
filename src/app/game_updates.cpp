// Downloads: a single entry for updates, a selectable list and one client hand-off per batch.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../ui/install_card.hpp"

#include <algorithm>
#include <unordered_set>

namespace {
bool clientOnly(const Game& game) {
    return game.source == GameSource::steam || (game.source == GameSource::battlenet && game.client_update_waiting);
}
}

std::vector<Game> Launcher::pendingGameUpdates() const {
    std::vector<Game> result;
    if (!profileAllows(profiles::Action::install)) return result;
    std::unordered_set<std::string> seen;
    const auto& ui = gog_install_ui_;
    if (ui.snapshot.busy()) seen.insert(gameKey(ui.game));
    for (const auto& game : install_queue_) seen.insert(gameKey(game));
    if (queue_starting_) seen.insert(*queue_starting_);
    // Use individual store copies before version grouping, after profile and visibility filtering.
    for (const auto& game : public_library_) {
        if (!game.installed || game.installation.active() || !gameUpdateAvailable(game) ||
            sessionState(game) != SessionState::none || !seen.insert(gameKey(game)).second) continue;
        result.push_back(game);
    }
    std::sort(result.begin(), result.end(), [](const Game& a, const Game& b) {
        const int cmp = _wcsicmp(a.name.c_str(), b.name.c_str());
        return cmp ? cmp < 0 : gameKey(a) < gameKey(b);
    });
    return result;
}

void Launcher::appendUpdates(std::vector<Game>& games, std::vector<downloads_ui::Row>& rows) const {
    using namespace downloads_ui;
    const auto& state = downloads_state_;
    auto pending = state.steam_prompt ? std::vector<Game>{} : pendingGameUpdates();
    if (pending.empty() && !state.updates) return;
    Game tile;
    tile.kind = GameKind::store;
    tile.source = GameSource::custom;
    tile.source_id = state.steam_prompt ? "updates:steam" : state.updates ? "updates:select" : "updates:summary";
    tile.name = state.steam_prompt ? tr(L"Uruchomić Steam ponownie?") : tr(L"Aktualizacje gier");
    Row header;
    header.update_card = true;
    header.pending = static_cast<int>(state.steam_prompt ? state.steam_count : pending.size());
    header.store = state.steam_prompt ? L"Steam" : tr(L"Pobierania");
    header.status = std::wstring(tr(L"Oczekujące")) + L" · " + std::to_wstring(header.pending);
    header.tone = 0x6655C9;
    if (state.steam_prompt) {
        header.amount = tr(L"Sprawdź kolejkę aktualizacji w kliencie Steam.");
        header.buttons = {{Act::steam_open, tr(L"Otwórz pobierania"), true},
                          {Act::steam_restart, tr(L"Restart Steam")}, {Act::leave_updates, tr(L"Pomiń")}};
    } else if (state.updates) {
        const auto count = std::count_if(pending.begin(), pending.end(), [&](const Game& g) { return state.picked.contains(gameKey(g)); });
        header.amount = std::wstring(tr(L"Wybrano")) + L"  " + std::to_wstring(count) + L" / " + std::to_wstring(pending.size());
        if (!pending.empty()) {
            header.buttons = {{Act::apply, tr(L"Aktualizuj wybrane"), count != 0}, {Act::all, tr(L"Aktualizuj wszystkie"), count == 0}};
        } else header.buttons = {{Act::leave_updates, tr(L"Wróć"), true}};
    } else {
        header.amount = tr(L"Wybierz gry lub zaktualizuj wszystkie.");
        header.buttons = {{Act::updates, tr(L"Wybierz gry"), true}};
    }
    // Preserve the live speed chart when the first row is an active transfer.
    const int pos = !rows.empty() && rows.front().moving ? 1 : 0;
    rows.insert(rows.begin() + pos, std::move(header));
    games.insert(games.begin() + pos, std::move(tile));
    if (!state.updates) return;
    for (auto& game : pending) {
        auto& row = rows.emplace_back();
        row.update_choice = true;
        row.checked = state.picked.contains(gameKey(game));
        row.store = sourceName(game.source);
        row.status = clientOnly(game) ? tr(L"Aktualizacja w kliencie sklepu") : tr(L"Dostępna aktualizacja");
        row.tone = install_card::tone(game.source);
        row.buttons.push_back({Act::mark, row.checked ? tr(L"Odznacz") : tr(L"Zaznacz"), row.checked});
        games.push_back(std::move(game));
    }
}

void Launcher::showUpdates(bool enabled, size_t steam) {
    auto& state = downloads_state_;
    state.updates = enabled;
    state.steam_prompt = steam != 0;
    state.steam_count = steam;
    state.picked.clear();
    state.confirm.clear();
    state.store = state.back = state.storage_focus = false;
    state.button = 0;
    state.scroll = desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    downloads_glide_.valid = false;
    refreshDownloads();
    selected_ = 0;
    state.scroll = 0;
    if (enabled && !steam && state.rows.size() > 1) selected_ = 1;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::updateAction(size_t index, downloads_ui::Act act) {
    using downloads_ui::Act;
    if (!profileMay(profiles::Action::install)) return;
    auto& state = downloads_state_;
    if (act == Act::updates) { showUpdates(true); return; }
    if (act == Act::leave_updates) { showUpdates(false); return; }
    if (act == Act::steam_open || act == Act::steam_restart) {
        if (state.steam_prompt) openSteamUpdates(act == Act::steam_restart);
        return;
    }
    if (act == Act::mark) {
        const auto key = gameKey(downloads_games_[index]);
        if (!state.picked.erase(key)) state.picked.insert(key);
        audio_.context();
        refreshDownloads();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (act != Act::apply && act != Act::all) return;
    size_t queued = 0, steam = 0;
    std::optional<Game> battle;
    const auto pending = pendingGameUpdates();
    for (const auto& game : pending) {
        const auto key = gameKey(game);
        if (act == Act::apply && !state.picked.contains(key)) continue;
        if (game.source == GameSource::steam) { ++steam; continue; }
        if (clientOnly(game)) { if (!battle) battle = game; continue; }
        install_queue_.push_back(game);
        queued_updates_.insert(key);
        ++queued;
    }
    if (!queued && !steam && !battle) {
        showNotification(NotificationKind::launch, tr(L"Aktualizacje gier"), tr(L"Najpierw zaznacz gry."));
        refreshDownloads();
        return;
    }
    showUpdates(steam != 0, steam);
    if (queued) showNotification(NotificationKind::download, tr(L"W kolejce aktualizacji"), std::to_wstring(queued));
    if (battle) openGameUpdate(*battle); // One hand-off for installations owned by the Battle.net client.
}

void Launcher::openSteamUpdates(bool restart) {
    if (updates_restarting_) return;
    if (restart) {
        if (auto blocked = blockingGame(true); blocked || steam_switch_pending_ || steamInstallWorking() || pending_launch_) {
            showNotification(NotificationKind::error, L"Steam", blocked ? *blocked : std::wstring(tr(L"Steam jest zajęty.")));
            return;
        }
        updates_restarting_ = true;
        showUpdates(false);
        showNotification(NotificationKind::launch, L"Steam", tr(L"Ponowne uruchamianie Steama…"));
        runOnWorker([restartClient = restart_for_updates_] { return restartClient(); },
            [](Launcher& app, std::optional<bool> result) {
                app.updates_restarting_ = false;
                if (result.value_or(false)) app.openSteamUpdates(false);
                else app.showNotification(NotificationKind::error, L"Steam", tr(L"Nie udało się ponownie uruchomić Steama."));
            });
        return;
    }
    if (downloadsOpen() && downloads_state_.steam_prompt) showUpdates(false);
    // Steam owns its update schedule. Do not write an install stub over an existing manifest.
    if (execute_(hwnd_, {L"steam://open/downloads", {}, {}, ActionKind::open_client}) <= 32)
        showNotification(NotificationKind::error, L"Steam", tr(L"Nie można otworzyć Steama."));
}
