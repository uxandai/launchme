// Settings → Tryb gry → Szybkie wznawianie, and what becomes of a suspended game's memory: Windows is asked to move it
// to its page file, so the next game has the RAM. The process itself stays: it survives the launcher's end and
// hibernation, not the computer's shutdown. And the game held still under the in-game overlay (platform/game_pause.hpp).
#include "launcher.hpp"
#include "../model/suspended_memory.hpp"
#include "../platform/page_file.hpp"
#include "../ui/downloads_view.hpp"

#include <algorithm>

using namespace settings_ui;

namespace {
std::wstring memoryText(uint64_t bytes) { return downloads_ui::formatStorageSize(bytes, i18n::language() != i18n::Language::en); }
}

// The oldest first; one restored from an earlier run is older than any suspended in this one.
std::vector<std::vector<GameProcess>> Launcher::suspendedGames() const {
    std::vector<std::pair<size_t, std::vector<GameProcess>>> found;
    for (const auto& [key, session] : game_sessions_) {
        if (!session.frozen()) continue;
        const auto at = std::find(suspended_order_.begin(), suspended_order_.end(), key);
        found.emplace_back(at == suspended_order_.end() ? 0 : static_cast<size_t>(at - suspended_order_.begin()) + 1, session.frozenProcesses());
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::vector<GameProcess>> result;
    for (auto& game : found) result.push_back(std::move(game.second));
    return result;
}

void Launcher::moveSuspendedToDisk() {
    if (!settings_.suspended_to_disk) return;
    auto games = suspendedGames();
    if (games.empty()) return;
    const uint64_t keep = static_cast<uint64_t>(settings_.suspended_ram_gb) << 30;
    const auto work = [games = std::move(games), keep, memory = quick_resume_.memory, trim = quick_resume_.trim] {
        std::vector<uint64_t> bytes;
        for (const auto& game : games) bytes.push_back(memory(game));
        for (const auto index : suspended_memory::toDisk(bytes, keep)) trim(games[index]);
    };
    if (!runtime_started_ || !work_.start(work)) work();
}

// A suspended game keeps what it holds on the graphics card, and nothing but closing it frees that. Nearly full: says which one.
void Launcher::warnCardFull() {
#if defined(_WIN32) || defined(__linux__)
    if (!runtime_started_) return;
    std::vector<std::wstring> names;
    std::vector<std::vector<GameProcess>> games;
    for (const auto& [key, session] : game_sessions_) if (session.frozen()) {
        names.push_back(trackedGame(key).name);
        games.push_back(session.frozenProcesses());
    }
    struct Found { std::wstring name; uint64_t bytes = 0; };
    runOnWorker([names = std::move(names), games = std::move(games), usage = quick_resume_.usage, card = quick_resume_.card] {
        const auto held = usage(games);
        const int worst = game_memory::worthClosing(held, card());
        return worst < 0 ? Found{} : Found{names[static_cast<size_t>(worst)], held[static_cast<size_t>(worst)].vram};
    }, [](Launcher& app, std::optional<Found> found) {
        if (!found || !found->bytes) return;
        app.showNotification(NotificationKind::error, tr(L"Pamięć karty graficznej jest prawie pełna"),
                             tr(L"Najwięcej zajmuje wstrzymana gra: ") + found->name + L" (" + memoryText(found->bytes) + L"). " + tr(L"Zamknij ją, jeśli następna będzie zwalniać."));
    });
#endif
}

// What the games of an open Przełącz grę hold, for its rows and cards; finding the processes of a running one takes a
// look at every process, so all of it is a worker's.
void Launcher::measureGames(const std::vector<Game>& games) {
#if defined(_WIN32) || defined(__linux__)
    const auto now = GetTickCount64();
    if (!runtime_started_ || game_memory_busy_ || now < next_game_memory_ || games.empty()) return;
    next_game_memory_ = now + 3000;
    struct Item { std::string key; Game game; std::vector<GameProcess> processes; LaunchJob job; };
    std::vector<Item> items;
    for (const auto& game : games) {
        Item item{gameKey(game), game, {}, {}};
        if (const auto session = game_sessions_.find(item.key); session != game_sessions_.end()) item.processes = session->second.frozenProcesses();
#ifdef __linux__
        if (item.processes.empty()) item.job = trackedJob(item.key);
#endif
        items.push_back(std::move(item));
    }
    game_memory_busy_ = true;
    using Result = std::map<std::string, game_memory::Usage>;
    runOnWorker([items = std::move(items), find = quick_resume_.find, usage = quick_resume_.usage]() mutable {
        std::vector<std::vector<GameProcess>> processes;
        for (auto& item : items) {
            auto& running = processes.emplace_back(item.processes.empty() ? find(item.game) : std::move(item.processes));
            if (item.job) {
                const auto session = launchJobProcesses(item.job);
                running.insert(running.end(), session.begin(), session.end()); // Linux measurements deduplicate PIDs.
            }
        }
        const auto measured = usage(processes);
        Result result;
        for (size_t i = 0; i < items.size() && i < measured.size(); ++i) result[items[i].key] = measured[i];
        return result;
    }, [](Launcher& app, std::optional<Result> result) {
        app.game_memory_busy_ = false;
        if (!result || *result == app.game_memory_) return;
        app.game_memory_ = std::move(*result);
#ifdef __linux__
        if (app.settingsOpen() && app.settings_state_.at(Page::quick_resume) && !app.settings_state_.editing) app.buildSettingsRows();
#endif
        app.invalidateGameOverlay();
    });
#else
    (void)games;
#endif
}

// " · 5,1 GB RAM · 3,4 GB VRAM"; nothing until it is known.
std::wstring Launcher::gameMemoryText(const std::string& key) const {
    const auto found = game_memory_.find(key);
    if (found == game_memory_.end()) return {};
    std::wstring text;
    if (found->second.ram) text += L" · " + memoryText(found->second.ram) + L" RAM";
    if (found->second.vram) text += L" · " + memoryText(found->second.vram) + L" VRAM";
    return text;
}

std::vector<Row> Launcher::quickResumeRows() const {
    std::vector<Row> rows;
    Row resume{Id::quick_resume, Control::toggle, tr(L"Szybkie wznawianie"),
               tr(L"Wstrzymaj grę w jej menu i wróć później, także po zamknięciu Launchme lub hibernacji. Wyłączenie komputera kończy wstrzymane gry, a gry online mogą się rozłączyć."),
               {}, settings_.quick_resume};
    resume.lines = 3;
#ifdef __linux__
    uint64_t bytes = 0;
    for (const auto& [key, session] : game_sessions_) {
        if (!session.frozen()) continue;
        const auto found = game_memory_.find(key);
        if (found == game_memory_.end() || !found->second.ram) { bytes = 0; break; }
        bytes += found->second.ram;
    }
    if (bytes) resume.description = tr(L"Wstrzymane gry zajmują teraz w RAM-ie: ") + memoryText(bytes);
#endif
    rows.push_back(std::move(resume));
    if (!settings_.quick_resume) return rows;
    static constexpr std::array<const wchar_t*, 3> exits{trKey(L"Pytaj"), trKey(L"Zostaw wstrzymane"), trKey(L"Wznów gry")};
    Row leaving{Id::suspended_on_exit, Control::choice, tr(L"Wstrzymane gry przy zamykaniu Launchme"), tr(L"Zostawione czekają, aż uruchomisz Launchme ponownie.")};
    for (const auto* name : exits) leaving.choices.push_back({tr(name)});
    leaving.choice = std::clamp(settings_.suspended_on_exit, 0, 2);
    leaving.value = leaving.choices[static_cast<size_t>(leaving.choice)].label;
    rows.push_back(std::move(leaving));
#ifdef _WIN32
    const auto suspended = suspendedGames();
    uint64_t bytes = 0;
    for (const auto& game : suspended) bytes += quick_resume_.memory(game);
    rows.push_back({Id::suspended_to_disk, Control::toggle, tr(L"Przenoś wstrzymane gry na dysk"),
                    suspended.empty() ? std::wstring(tr(L"Zwalnia RAM: Windows trzyma pamięć gry w pliku stronicowania. Powrót trwa trochę dłużej."))
                                  : tr(L"Wstrzymane gry zajmują teraz w RAM-ie: ") + memoryText(bytes),
                    {}, settings_.suspended_to_disk});
    if (!settings_.suspended_to_disk) return rows;
    Row keep{Id::suspended_ram_gb, Control::choice, tr(L"Ile zostawić w RAM-ie"), tr(L"Ponad ten rozmiar na dysk trafia gra wstrzymana najdawniej.")};
    for (const int gb : suspended_ram_sizes) {
        keep.choices.push_back({gb ? std::to_wstring(gb) + L" GB" : std::wstring(tr(L"Nic, wszystkie na dysk"))});
        if (gb == settings_.suspended_ram_gb) keep.choice = static_cast<int>(keep.choices.size()) - 1;
    }
    keep.value = keep.choices[static_cast<size_t>(keep.choice)].label;
    rows.push_back(std::move(keep));
    const auto file = page_file::query();
    rows.push_back({Id::page_file, Control::action, tr(L"Plik stronicowania Windows"),
                    file ? file->files + L" · " + memoryText(file->bytes) + L". " + tr(L"Miejsce i największy rozmiar ustawisz w Windows.")
                         : std::wstring(tr(L"Wyłączony w Windows: wstrzymane gry zostaną w RAM-ie.")),
                    tr(L"Zmień")});
#endif
    return rows;
}

bool Launcher::gamingSettingActivate(const Row& row) {
    if (row.id == Id::suspended_ram_gb) {
        settings_.suspended_ram_gb = suspended_ram_sizes[static_cast<size_t>(std::clamp(settings_state_.choice, 0, static_cast<int>(suspended_ram_sizes.size()) - 1))];
        settings_state_.editing = false;
        settingsChanged();
        moveSuspendedToDisk();
        return true;
    }
    if (row.id == Id::suspended_on_exit) {
        settings_.suspended_on_exit = std::clamp(settings_state_.choice, 0, 2);
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::suspended_to_disk) {
        settings_.suspended_to_disk = !settings_.suspended_to_disk;
        moveSuspendedToDisk();
    } else if (row.id == Id::overlay_pauses_game) settings_.overlay_pauses_game = !settings_.overlay_pauses_game;
    else if (row.id == Id::overlay_compat) settings_.overlay_compat = !settings_.overlay_compat; // From its next opening on.
    else if (row.id == Id::guide_home) settings_.guide_home = !settings_.guide_home;
    else if (row.id == Id::page_file || row.id == Id::game_bar_guide) {
        const bool file = row.id == Id::page_file; // The page file: Performance Options, its Advanced tab.
        if (execute_(hwnd_, GameAction{file ? L"SystemPropertiesPerformance.exe" : L"ms-settings:gaming-gamebar"}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie udało się otworzyć ustawień Windows."), row.title);
        return true;
    } else return false;
    settingsChanged();
    audio_.context();
    return true;
}

// Restart and shutdown end the suspended games; hibernation keeps them.
bool Launcher::warnSuspendedLost(power_menu::Item item) {
    if ((item != power_menu::Item::shutdown && item != power_menu::Item::restart) || suspendedGames().empty()) return false;
    const bool hibernate = std::find(power_items_.begin(), power_items_.end(), power_menu::Item::hibernate) != power_items_.end();
    showNotification(NotificationKind::error, tr(L"Wstrzymane gry zostaną zamknięte"),
                     hibernate ? tr(L"Hibernacja zachowa je do następnego włączenia.") : tr(L"Najpierw zapisz w nich postęp."));
    return true;
}

void Launcher::pauseUnderOverlay(const GameWindow& target) {
    overlay_pause_.reset();
    if (target.guarded) return;
    // Left with the focus it would play on with every press meant for the overlay: held whatever the setting says.
    if ((!settings_.overlay_pauses_game && !overlay_quiet_) || !overlay_backend_.pause) return;
    overlay_pause_ = overlay_backend_.pause({target.process, target.window, hwnd_, userConfigDirectory() / L"overlay-pause.txt",
                                             game_pause::rest_ms, overlay_quiet_});
}
