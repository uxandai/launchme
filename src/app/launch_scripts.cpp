// Opcje uruchamiania → Skrypty (LibraryState::launch_scripts): a game's commands before its launch,
// after its start and after its exit, run hidden by src/platform/launch_scripts.hpp on a worker. The
// launch waits for the script before it (at most two minutes, then it goes on and leaves the script
// running); the others are not waited for. A failed script says so in a toast; with "Zapisuj logi" its
// outcome and output's last line go to the game's log. "Testuj" in the panel runs one now.
#include "launcher.hpp"
#include "../platform/diagnostics.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <chrono>
#include <cwctype>

namespace {
using launch_scripts::Phase;
constexpr std::chrono::milliseconds before_timeout = std::chrono::minutes(2), after_timeout = std::chrono::minutes(2), test_timeout = std::chrono::seconds(60);

const std::wstring& command(const LibraryState::LaunchScripts& scripts, Phase phase) {
    return phase == Phase::before ? scripts.before : phase == Phase::started ? scripts.started : scripts.exited;
}
const wchar_t* phaseTitle(Phase phase) {
    return phase == Phase::before ? tr(L"Skrypt przed uruchomieniem") : phase == Phase::started ? tr(L"Skrypt po uruchomieniu") : tr(L"Skrypt po wyjściu");
}
// What the run ended with, for the panel's note, a toast and the game's log.
std::wstring outcome(const launch_scripts::Result& result, std::chrono::milliseconds timeout) {
    const auto line = launch_scripts::lastLine(result.output);
    if (!result.started) return tr(L"Nie udało się uruchomić skryptu");
    if (!result.finished)
        return std::wstring(tr(L"Skrypt nadal działa; Launchme przestał czekać po ")) +
               std::to_wstring(std::chrono::duration_cast<std::chrono::seconds>(timeout).count()) + L" s";
    std::wstring text = result.exit_code == 0 ? std::wstring(tr(L"Skrypt zakończony (kod 0)")) :
                        std::wstring(tr(L"Skrypt zakończony z kodem ")) + std::to_wstring(result.exit_code);
    if (!line.empty()) text += L": " + line;
    return text;
}
}

const LibraryState::LaunchScripts* Launcher::launchScripts(const std::string& key) const {
    const auto found = library_state_.launch_scripts.find(key);
    return found == library_state_.launch_scripts.end() ? nullptr : &found->second;
}

void Launcher::setLaunchScripts(const std::string& key, LibraryState::LaunchScripts scripts) {
    if (key.empty()) return;
    const auto* current = launchScripts(key);
    if (current ? *current == scripts : scripts.empty()) return;
    if (scripts.empty()) library_state_.launch_scripts.erase(key);
    else library_state_.launch_scripts[key] = std::move(scripts);
    library_state_dirty_ = true;
    saveLibraryPreferences();
}

bool Launcher::runLaunchScript(const std::string& key, const std::wstring& name, Phase phase, std::function<void(Launcher&)> then) {
    const auto* scripts = launchScripts(key);
    const std::wstring text = scripts ? command(*scripts, phase) : std::wstring{};
    if (text.empty()) { if (then) then(*this); return false; } // An empty field runs nothing.
    launchFlagsNote(key, std::wstring(L"Script ") + text_encoding::wideLenient(launch_scripts::phaseName(phase)) + L": " + text);
    launch_scripts::Context context{phase, name, key};
    const auto timeout = phase == Phase::before ? before_timeout : after_timeout;
    const auto alive = alive_;
    const auto window = hwnd_;
    auto deliver = [alive, window, key, name, phase, timeout, then](launch_scripts::Result result) {
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [key, name, phase, timeout, then, result = std::move(result)](Launcher& app) {
            const auto text = outcome(result, timeout);
            app.launchFlagsNote(key, std::wstring(L"Script ") + text_encoding::wideLenient(launch_scripts::phaseName(phase)) + L": " + text);
            if (!result.ok()) {
                diagnostics::log("warning", std::wstring(L"Launch script (") + text_encoding::wideLenient(launch_scripts::phaseName(phase)) + L") of " + name + L": " + text);
                if (!result.started || result.finished) app.showNotification(NotificationKind::error, std::wstring(phaseTitle(phase)) + L" · " + name, text);
            }
            if (then) then(app);
        };
        if (PostMessageW(window, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    };
    auto runner = launch_script_run_;
    const bool started = work_.start([text, context, timeout, alive, runner, deliver] {
        deliver(runner ? runner(text, context) : launch_scripts::run(text, context, timeout, [alive] { return !alive->load(); }));
    });
    if (!started) { if (then) then(*this); return false; }
    return true;
}

bool Launcher::launchScriptBefore(const Game& game, std::function<void(Launcher&)> then) {
    const auto key = gameKey(game);
    const auto* scripts = launchScripts(key);
    if (!scripts || scripts->before.empty()) return false;
    launch_script_wait_ = true;
    showNotification(NotificationKind::launch, game.name, tr(L"Skrypt przed uruchomieniem…"));
    if (!runLaunchScript(key, game.name, Phase::before, [then = std::move(then)](Launcher& app) {
            app.launch_script_wait_ = false;
            if (then) then(app);
        })) launch_script_wait_ = false;
    return true;
}

void Launcher::launchScriptsStarted(const Game& game) {
    const auto key = gameKey(game);
    gpuProfileStarted(key, game.name);
    coolingStart(key);
    gamePowerStarted(key);
    const auto* scripts = launchScripts(key);
    if (!scripts) return;
    if (!scripts->exited.empty()) script_sessions_[key] = game.name;
    runLaunchScript(key, game.name, Phase::started);
}

void Launcher::launchScriptsEnded(const std::string& key) {
    gpuProfileEnded(key);
    coolingEnd(key);
    gamePowerEnded(key);
    const auto found = script_sessions_.find(key);
    if (found == script_sessions_.end()) return;
    const auto name = found->second;
    script_sessions_.erase(found);
    runLaunchScript(key, name, Phase::exited);
}

// ---- The graphics card's profile ---------------------------------------------------------------------
namespace {
constexpr auto gpu_timeout = std::chrono::seconds(10);
}

void Launcher::gpuProfilesFind() {
    if (std::exchange(gpu_looked_, true)) return;
    const auto alive = alive_;
    const auto window = hwnd_;
    auto runner = launch_script_run_;
    work_.start([alive, window, runner, find = gpu_find_] {
        const auto tool = find();
        auto choices = gpu_profiles::fixedList(tool.kind);
        if (const auto command = gpu_profiles::listCommand(tool); !command.empty()) {
            const auto result = runner ? runner(command, {}) : launch_scripts::run(command, {}, gpu_timeout, [alive] { return !alive->load(); });
            if (result.ok()) choices = gpu_profiles::parseList(result.output); // Without its service: none.
        }
        if (!alive->load() || choices.empty()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [tool, choices = std::move(choices)](Launcher& app) {
            app.gpu_tool_ = tool; app.gpu_choices_ = choices;
            auto& panel = app.cooling_;
            if (panel.initialized && tool.kind == gpu_profiles::Kind::afterburner) {
                if (const auto saved = app.library_state_.gpu_profiles.find(panel.key); saved != app.library_state_.gpu_profiles.end()) {
                    panel.remember = true;
                    panel.draft.gpu = panel.applied.gpu = saved->second;
                }
            }
            if (app.drawer_page_.page == drawer_page::Page::power) app.drawerPageRepaint();
            if (app.custom_editor_.open) { app.launchChoicesGpu(app.custom_editor_); InvalidateRect(app.hwnd_, nullptr, FALSE); }
        };
        if (PostMessageW(window, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

void Launcher::gpuProfileStarted(const std::string& key, const std::wstring& name) {
    const auto found = library_state_.gpu_profiles.find(key);
    if (found == library_state_.gpu_profiles.end() || gpu_sessions_.contains(key)) return;
    // Another game's profile is on: what was there before it comes back after both.
    std::string back = found->second.after;
    if (back.empty() && !gpu_sessions_.empty()) back = gpu_sessions_.begin()->second.back;
    gpu_sessions_[key] = {name, back};
    launchFlagsNote(key, L"Graphics card profile: " + text_encoding::wide(found->second.during));
    const auto alive = alive_;
    const auto window = hwnd_;
    auto runner = launch_script_run_;
    const auto during = found->second.during;
    work_.start([alive, window, runner, key, name, during, back, find = gpu_find_] {
        const auto run = [&](const std::wstring& command) {
            return runner ? runner(command, {}) : launch_scripts::run(command, {}, gpu_timeout, [alive] { return !alive->load(); });
        };
        const auto tool = find();
        std::string before;
        if (const auto command = gpu_profiles::currentCommand(tool); back.empty() && !command.empty())
            if (const auto result = run(command); result.ok())
                if (const auto names = gpu_profiles::parseList(result.output); !names.empty()) before = names.front();
        const auto command = gpu_profiles::applyCommand(tool, during);
        const bool done = !command.empty() && run(command).ok();
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [key, name, before, back, done](Launcher& app) {
            if (const auto session = app.gpu_sessions_.find(key); session != app.gpu_sessions_.end()) {
                if (!done) app.gpu_sessions_.erase(session);
                else if (session->second.back.empty()) session->second.back = before;
            } else if (done) app.gpuProfileBack(back.empty() ? before : back); // The game was gone before its profile was on.
            if (!done) app.showNotification(NotificationKind::error, tr(L"Nie włączono profilu karty graficznej"), name);
        };
        if (PostMessageW(window, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

void Launcher::gpuProfileEnded(const std::string& key) {
    const auto found = gpu_sessions_.find(key);
    if (found == gpu_sessions_.end()) return;
    const auto back = found->second.back;
    gpu_sessions_.erase(found);
    gpuProfileBack(back);
}

void Launcher::gpuProfileBack(const std::string& back) {
    if (back.empty() || !gpu_sessions_.empty()) return; // Another game still runs with its own.
    const auto alive = alive_;
    auto runner = launch_script_run_;
    work_.start([alive, runner, back, find = gpu_find_] {
        const auto command = gpu_profiles::applyCommand(find(), back);
        if (command.empty()) return;
        const auto result = runner ? runner(command, {}) : launch_scripts::run(command, {}, gpu_timeout, [alive] { return !alive->load(); });
        if (!result.ok()) diagnostics::log("warning", "The graphics card's profile did not come back after the game");
    });
}

std::wstring Launcher::gpuProfileLabel(int choice) const {
    if (choice <= 0 || choice > static_cast<int>(gpu_choices_.size())) return tr(L"Bez zmian");
    const auto name = text_encoding::wide(gpu_choices_[static_cast<size_t>(choice) - 1]);
    return gpu_tool_.kind == gpu_profiles::Kind::afterburner ? std::wstring(tr(L"Profil")) + L" " + name : name;
}

void Launcher::customEditorTab(custom_game_ui::Tab tab) {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.tabs()) return;
    if (tab == custom_game_ui::Tab::general && !ui.general_offered) return;
    if (tab == custom_game_ui::Tab::artwork && !ui.artwork_offered) return;
    if (tab == custom_game_ui::Tab::mods && !ui.mods_offered) return;
    if (tab == custom_game_ui::Tab::extras && !ui.nfc_offered && ui.extra_rows.empty()) return;
    if (tab == custom_game_ui::Tab::music && !ui.music_offered) return;
    if (tab == custom_game_ui::Tab::variables && !ui.vars_offered) return;
    if (tab == custom_game_ui::Tab::changes && !ui.changes_offered) return;
    const auto item = ui.tabItemOf(tab);
    if (ui.tab == tab && ui.focus == item) return;
    const bool changed = ui.tab != tab;
    if (changed) {
        if (nfc_.pairing) nfc_.pairing = ui.nfc_pairing = false;
        ui.note.clear(); // It was about the page left.
        ui.confirm_discard = ui.note_failed = false;
        audio_.navigate();
    } else {
        audio_.navigate();
    }
    ui.tab = tab;
    ui.focus = item;
    ui.selected = ui.confirm_remove = ui.meta_confirm_restore = false;
    if (changed) {
        ui.flow_scroll = 0;
        ui.var_row = 0;
        if (tab == custom_game_ui::Tab::variables || tab == custom_game_ui::Tab::changes) varsShow(); // A Steam game's options are Steam's.
        ui.change_row = 0;
        changesRefresh();
        if (tab == custom_game_ui::Tab::mods) modsPanelRefresh(true);
        if (tab == custom_game_ui::Tab::extras) { propsRefreshExtras(); nfcPanelRefresh(); }
        if (tab != custom_game_ui::Tab::music) musicTabStop(); // A track listened to stops with its tab.
        else musicTabLoad();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::customEditorTestScript(int field) {
    auto& ui = custom_editor_;
    if (!ui.open || !custom_game_ui::scriptField(field) || ui.testing) return;
    std::wstring text = ui.fields[static_cast<size_t>(field)];
    while (!text.empty() && iswspace(text.back())) text.pop_back();
    while (!text.empty() && iswspace(text.front())) text.erase(text.begin());
    ui.error.clear();
    if (text.empty()) {
        ui.note = tr(L"Pole jest puste: nic się nie uruchomi");
        ui.note_failed = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const auto phase = static_cast<Phase>(field - custom_game_ui::before_field);
    launch_scripts::Context context{phase, ui.title.empty() ? ui.fields[custom_game_ui::name_field] : ui.title,
                                    ui.flags_key.empty() ? gameKey(customEditorGame()) : ui.flags_key}; // A new game: the key it will have.
    ui.testing = true;
    ui.note = tr(L"Testowanie skryptu…");
    ui.note_failed = false;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
    const auto generation = ++script_test_generation_;
    const auto alive = alive_;
    const auto window = hwnd_;
    auto runner = launch_script_run_;
    const auto deliver = [alive, window, generation](launch_scripts::Result result) {
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, result = std::move(result)](Launcher& app) {
            auto& editor = app.custom_editor_;
            if (generation != app.script_test_generation_ || !editor.open) return; // Closed or another test meanwhile.
            editor.testing = false;
            editor.note = outcome(result, test_timeout);
            editor.note_failed = !result.ok() && !(result.started && !result.finished);
            app.audio_.context();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        };
        if (PostMessageW(window, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    };
    if (!work_.start([text, context, alive, runner, deliver] {
            deliver(runner ? runner(text, context) : launch_scripts::run(text, context, test_timeout, [alive] { return !alive->load(); }));
        })) {
        ui.testing = false;
        ui.note = tr(L"Nie udało się uruchomić skryptu");
        ui.note_failed = true;
    }
}
