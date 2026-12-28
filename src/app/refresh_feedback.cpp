// "Odśwież" in Settings (Biblioteka's stores, Steam, Zapisy): the row says it is working from the moment it is pressed, a short
// notification tells what came of it, and a store busy with something else says with what.
#include "launcher.hpp"

#include <algorithm>

using settings_ui::Id;

namespace {
template<class State> bool signingIn(State state) {
    if constexpr (requires { State::verifying; }) if (state == State::verifying) return true;
    return state == State::preparing || state == State::signing_in;
}
}

bool Launcher::refreshRunning(Id id, GameSource source) const {
    switch (id) {
    case Id::save_refresh: return saves_.loading;
    case Id::gog_refresh: return gog_state_.state == gog::State::syncing;
    case Id::epic_refresh: return epic_state_.state == epic::State::syncing;
    case Id::amazon_refresh: return amazon_state_.state == amazon::State::syncing;
    case Id::xbox_refresh: return xbox_state_.state == xbox_account::State::syncing;
    case Id::itch_refresh: return itch_syncing_;
    // These also run by themselves now and then: only the player's own request shows.
    case Id::pc_refresh: return pc_scanning_ && refresh_asked_ && refresh_asked_->id == id && refresh_asked_->source == source;
    case Id::steam_sync:
        return refresh_asked_ && refresh_asked_->id == id && refresh_asked_->answers == steam_sync_answers_ && GetTickCount64() - refresh_asked_->at < 20000;
    default: return false;
    }
}

std::wstring Launcher::refreshLabel(Id id, GameSource source) const {
    return refreshRunning(id, source) ? tr(L"Odświeżanie…") : tr(L"Odśwież");
}

size_t Launcher::refreshCount(Id id, GameSource source) const {
    if (id == Id::save_refresh) {
        size_t count = 0;
        for (const auto& [title, game] : saves_.ludusavi) count += game.backups.size();
        for (const auto* own : {&saves_.games, &saves_.emulators}) for (const auto& [key, list] : *own) count += list.size();
        return count;
    }
    if (id == Id::gog_refresh) return gog_state_.games.size();
    if (id == Id::epic_refresh) return epic_state_.games.size();
    if (id == Id::amazon_refresh) return amazon_state_.games;
    if (id == Id::xbox_refresh) return xbox_state_.games;
    size_t count = 0;
    for (const auto* list : {&store_library_, &store_private_library_})
        count += static_cast<size_t>(std::count_if(list->begin(), list->end(), [&](const Game& game) { return game.source == source; }));
    return count;
}

// A row's "Odśwież" pressed: `start` begins the work.
void Launcher::refreshAsked(Id id, GameSource source, const std::function<void()>& start) {
    if (refreshRunning(id, source)) { navigationBoundary(); return; }
    refresh_asked_ = RefreshAsk{id, source, refreshCount(id, source), GetTickCount64(), steam_sync_answers_};
    start();
    audio_.context();
    if (!refreshRunning(id, source)) {
        // Not taken: the store is doing something else.
        refresh_asked_.reset();
        const bool signing = (id == Id::gog_refresh && signingIn(gog_state_.state)) || (id == Id::epic_refresh && signingIn(epic_state_.state)) ||
                             (id == Id::amazon_refresh && signingIn(amazon_state_.state)) || (id == Id::xbox_refresh && signingIn(xbox_state_.state));
        const bool account = id == Id::gog_refresh || id == Id::epic_refresh || id == Id::amazon_refresh || id == Id::xbox_refresh;
        if (account)
            showNotification(NotificationKind::error, sourceName(source),
                             signing ? tr(L"Trwa logowanie. Dokończ je lub anuluj, potem odśwież bibliotekę.")
                                     : tr(L"Trwa pobieranie lub instalacja gry. Odśwież bibliotekę, gdy się skończy."), 0, {NoticeTarget::Action::temporary});
    }
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::tickRefreshAsked() {
    if (!refresh_asked_ || refreshRunning(refresh_asked_->id, refresh_asked_->source)) return;
    const auto asked = *refresh_asked_;
    refresh_asked_.reset();
    std::wstring failed;
    if (asked.id == Id::gog_refresh && gog_state_.failure != gog::Failure::none) failed = gog::statusText(gog_state_);
    else if (asked.id == Id::epic_refresh && epic_state_.failure != epic::Failure::none) failed = epic::statusText(epic_state_);
    else if (asked.id == Id::amazon_refresh && amazon_state_.failure != amazon::Failure::none) failed = amazon::statusText(amazon_state_);
    else if (asked.id == Id::xbox_refresh && xbox_state_.failure != xbox_account::Failure::none) failed = xbox_account::statusText(xbox_state_);
    else if (asked.id == Id::steam_sync && !steam_sync_error_.empty()) failed = steamSyncStatus();
    std::wstring told = failed;
    if (failed.empty() && asked.id == Id::steam_sync) told = steamSyncStatus();
    else if (failed.empty()) {
        const auto count = refreshCount(asked.id, asked.source);
        told = (asked.id == Id::save_refresh ? tr(L"Kopie: ") : tr(L"Gry: ")) + std::to_wstring(count) + L" · ";
        if (count == asked.count) told += tr(L"bez nowych");
        else told += (count > asked.count ? L"+" : L"\u2212") + std::to_wstring(count > asked.count ? count - asked.count : asked.count - count);
    }
    showNotification(failed.empty() ? NotificationKind::download : NotificationKind::error,
                     asked.id == Id::save_refresh ? std::wstring(tr(L"Zapisy")) : std::wstring(sourceName(asked.source)), told, 0, {NoticeTarget::Action::temporary});
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
