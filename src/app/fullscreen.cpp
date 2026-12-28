// A game in true exclusive fullscreen (src/platform/fullscreen_compat.hpp): Guide and the frame counter are windows and
// cannot be seen over it. Said once per game, in the launcher when it is back in front, and on the game's page of the
// side panel for as long as it is so. When it is Windows that forces it on the game ("Disable fullscreen optimizations"),
// the player can switch that off here, and back: never by itself.
#include "launcher.hpp"

#include <algorithm>
#include <utility>

using fullscreen_compat::Answer;

// After each reading of the game in front.
void Launcher::fullscreenLook() {
    const auto& target = overlay_snapshot_.target;
    if (!target) return;
    auto& seen = fullscreen_games_.games[target->key];
    if (seen.pid != target->process.pid) {
        seen = {target->process.pid, overlay_backend_.program ? overlay_backend_.program(*target) : std::wstring{}};
    }
    if (overlay_snapshot_.exclusive == Answer::unknown) return;
    // Without the frames only a game Windows is told to run that way counts: no false alarm over one that works.
    const bool exclusive = overlay_snapshot_.exclusive == Answer::yes &&
                           (overlay_snapshot_.exclusive_traced || fullscreen_compat::repairable(fullscreen_games_.layers, seen.program));
    if (std::exchange(seen.exclusive, exclusive) == exclusive) return;
    if (exclusive) diagnostics::log("info", L"Exclusive fullscreen: " + libraryGameName(target->key));
    if (friends_open_ && panelSection() == side_panel::Section::game) drawerPageRepaint();
}

const launcher_state::FullscreenGames::Seen* Launcher::fullscreenSeen(const std::string& key) const {
    const auto found = fullscreen_games_.games.find(key);
    return found == fullscreen_games_.games.end() ? nullptr : &found->second;
}

// The notice in the launcher: a question where it can be repaired, else a word about it.
void Launcher::showFullscreenNotice() {
    auto& state = fullscreen_games_;
    const auto wanted = std::find_if(state.games.begin(), state.games.end(), [&](const auto& item) {
        return item.second.exclusive && !item.second.changed && !state.told.contains(item.first) && !settings_.fullscreen_told.contains(item.first);
    });
    if (wanted == state.games.end()) return;
    // Never over a game, a dialog, a menu, the screensaver or a launch; it waits until they are gone.
    if (!windowWatched() || pending_launch_ || topModal() != Modal::none || menu_open_ || quick_open_ || friends_open_ ||
        screensaverActive() || gameOverlayOpen() || scanning_ || startup_hold_ || closing_) return;
    const auto& key = wanted->first;
    state.told.insert(key);
    if (profileAllows(profiles::Action::settings) && fullscreen_compat::repairable(state.layers, wanted->second.program)) {
        state.asked = key;
        prompt_kind_ = PromptKind::fullscreen;
        exit_prompt_ = 0;
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    settings_.fullscreen_told.insert(key);
    settingsChanged();
    showNotification(NotificationKind::error, tr(L"Nakładka i licznik nie pokażą się w tej grze"), libraryGameName(key) + L" · " + tr(L"Ustaw w niej tryb bez ramek."));
}

void Launcher::fullscreenAnswer(int index) { // 0 repair, 1 later, 2 never ask again.
    const auto key = std::exchange(fullscreen_games_.asked, std::string{});
    if (key.empty() || index == 1) return;
    settings_.fullscreen_told.insert(key);
    settingsChanged();
    if (index == 0) fullscreenRepair(key);
}

void Launcher::fullscreenRepair(const std::string& key) {
    const auto found = fullscreen_games_.games.find(key);
    if (found == fullscreen_games_.games.end() || !profileMay(profiles::Action::settings)) return;
    const auto program = found->second.program;
    const auto before = fullscreen_compat::repair(fullscreen_games_.layers, program);
    if (!before) { showNotification(NotificationKind::error, tr(L"Nie udało się zmienić ustawienia Windows"), libraryGameName(key)); return; }
    found->second.changed = !found->second.changed; // Back as this run of the game has it: nothing to restart for.
    settings_.fullscreen_layers[program] = *before;
    settingsChanged();
    diagnostics::log("info", L"Fullscreen optimizations allowed again for " + program);
    showUndo(tr(L"Zmieniono ustawienie Windows"), libraryGameName(key) + L" · " + tr(L"Zadziała po ponownym uruchomieniu gry."),
             [this, key] { fullscreenRestore(key, false); });
}

// `notice`: said on its own; not after "Cofnij", which says so itself.
void Launcher::fullscreenRestore(const std::string& key, bool notice) {
    const auto found = fullscreen_games_.games.find(key);
    if (found == fullscreen_games_.games.end() || !profileMay(profiles::Action::settings)) return;
    const auto before = settings_.fullscreen_layers.find(found->second.program);
    if (before == settings_.fullscreen_layers.end()) return;
    if (!fullscreen_compat::restore(fullscreen_games_.layers, before->first, before->second)) {
        showNotification(NotificationKind::error, tr(L"Nie udało się zmienić ustawienia Windows"), libraryGameName(key));
        return;
    }
    found->second.changed = !found->second.changed; // Back as this run of the game has it: nothing to restart for.
    diagnostics::log("info", L"Fullscreen optimizations as they were for " + before->first);
    settings_.fullscreen_layers.erase(before);
    settingsChanged();
    if (notice) showNotification(NotificationKind::launch, tr(L"Przywrócono ustawienie Windows"), libraryGameName(key) + L" · " + tr(L"Zadziała po ponownym uruchomieniu gry."));
}

// Its rows on the game's page, under the game itself: what is wrong, and what can be done about it.
void Launcher::fullscreenRows(std::vector<drawer_page::Row>& rows, const std::string& key) const {
    using drawer_page::Id;
    using drawer_page::Kind;
    const auto* seen = fullscreenSeen(key);
    if (!seen) return;
    if (seen->exclusive) {
        drawer_page::Row note; note.id = Id::note; note.kind = Kind::note;
        note.text = seen->changed ? tr(L"Zmiana ustawienia Windows zadziała po ponownym uruchomieniu gry.") :
            tr(L"Gra działa w wyłącznym pełnym ekranie: nakładka i licznik się w niej nie pokażą. Ustaw w niej tryb bez ramek.");
        note.lines = seen->changed ? 2 : 3;
        rows.push_back(std::move(note));
    }
    if (!profileAllows(profiles::Action::settings) || seen->program.empty()) return;
    const auto action = [&](Id id, const wchar_t* title, const wchar_t* text, wchar_t icon) {
        drawer_page::Row row; row.id = id; row.kind = Kind::action; row.icon = icon;
        const bool asked = drawer_page_asked_ == id;
        row.title = asked ? tr(L"Na pewno? Naciśnij jeszcze raz") : title;
        row.text = text;
        rows.push_back(std::move(row));
    };
    if (seen->exclusive && fullscreen_compat::repairable(fullscreen_games_.layers, seen->program))
        action(Id::fullscreen_fix, tr(L"Napraw w Windows"), tr(L"Włącza optymalizacje pełnego ekranu."), 0xE90F);
    else if (settings_.fullscreen_layers.contains(seen->program))
        action(Id::fullscreen_restore, tr(L"Przywróć ustawienie Windows"), tr(L"Wyłącza optymalizacje pełnego ekranu."), 0xE777);
}

// The game's display changed its mode as Guide opened over it: Guide takes the new size and stays.
void Launcher::overlayRefit() {
    if (!overlay_target_ || !game_overlay_) return;
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromWindow(overlay_target_->window, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    const auto& rect = monitor.rcMonitor;
    SetWindowPos(game_overlay_->handle(), nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
    overlay_display_ = display_mode::query(overlay_target_->window).value_or(display_mode::Info{});
    invalidateGameOverlay();
}
