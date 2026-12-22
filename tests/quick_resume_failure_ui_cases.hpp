#include "../src/platform/atomic_file.hpp"

int LauncherUiTest::quickResumeFailures(HWND window) {
    const Game game{4100, L"Recovery fixture"};
    const auto key = gameKey(game);
    const std::vector<GameProcess> processes{{4100, 7}};
    const std::vector<FrozenGame> journal{{key, processes}};
    int suspends = 0, resumes = 0;
    bool journal_before_suspend = true;
    QuickResumeBackend backend;
    backend.find = [&](const Game&) { return processes; };
    backend.suspend = [&](std::vector<GameProcess>& list) {
        ++suspends;
        const auto saved = process_freeze::load(userConfigDirectory() / L"quick-resume.txt");
        journal_before_suspend &= saved && saved->size() == 1 && (*saved)[0].key == key &&
            std::all_of(list.begin(), list.end(), [&](const GameProcess& process) {
                const auto& known = (*saved)[0].processes;
                return std::find(known.begin(), known.end(), process) != known.end();
            });
        return process_freeze::Result::ok;
    };
    backend.resume = [&](const std::vector<GameProcess>&) { ++resumes; return process_freeze::Result::denied; };
    backend.alive = [](const std::vector<GameProcess>&) { return true; };
    backend.focus = [](const std::vector<GameProcess>&) { return true; };
    const auto running = [&](Launcher& app) {
        app.hwnd_ = window; app.execute_ = fakeExecute; app.quick_resume_ = backend;
        app.settings_.quick_resume = true;
        app.game_sessions_.try_emplace(key, 0).first->second.observe(GameActivity::running, 1);
        app.trackSession(key, game, {});
    };
    Launcher app; running(app);
    const auto file = app.quickResumeFile();
    if (!process_freeze::save(file, {})) return 1510;
    app.quick_resume_.save = [](const auto&, const auto&) { return false; };
    if (app.freezeGame(key, true) || suspends || app.sessionState(game) != SessionState::running ||
        app.notifications_.empty() || std::filesystem::exists(file)) return 1511;

    // The write-ahead journal survives a failed final rewrite after suspension.
    int writes = 0;
    app.quick_resume_.save = [&](const auto& path, const auto& state) { return ++writes == 1 && process_freeze::save(path, state); };
    if (!app.freezeGame(key, true) || suspends != 1 || !journal_before_suspend ||
        app.sessionState(game) != SessionState::frozen || process_freeze::load(file) != journal || writes != 2) return 1512;

    // A fresh launcher with Quick Resume OFF must retain a denied recovery and
    // still offer Resume. Retrying it must not suspend other running sessions.
    Launcher restored; restored.hwnd_ = window; restored.execute_ = fakeExecute; restored.quick_resume_ = backend;
    restored.settings_.quick_resume = false;
    restored.restoreFrozenGames();
    if (resumes != 1 || restored.sessionState(game) != SessionState::frozen ||
        restored.actionLabel(game) != L"Wznów" || process_freeze::load(file) != journal || restored.notifications_.empty()) return 1513;
    restored.resumeFrozenGames();
    if (resumes != 2 || restored.sessionState(game) != SessionState::frozen || process_freeze::load(file) != journal) return 1514;
    Game other{4200, L"Other running game"};
    restored.game_sessions_.try_emplace(gameKey(other), 0).first->second.observe(GameActivity::running, 1);
    restored.trackSession(gameKey(other), other, {});
    restored.quick_resume_.resume = [&](const auto&) { ++resumes; return process_freeze::Result::ok; };
    restored.resumeGame(game);
    if (resumes != 3 || suspends != 1 || restored.game_sessions_.at(key).frozen() || std::filesystem::exists(file)) return 1515;

    // Late processes are journaled before suspension too; a failed write must
    // never let that second suspend call happen.
    Launcher late; running(late);
    int finds = 0;
    const std::vector<GameProcess> expanded{{4100, 7}, {4101, 8}};
    late.quick_resume_.find = [&](const Game&) { return ++finds == 1 ? processes : expanded; };
    if (!late.freezeGame(key, true) || suspends != 3 || !journal_before_suspend ||
        process_freeze::load(file) != std::vector<FrozenGame>{{key, expanded}}) return 1516;
    if (!process_freeze::save(file, {})) return 1517;
    Launcher late_failure; running(late_failure); finds = 0;
    late_failure.quick_resume_.find = late.quick_resume_.find;
    late_failure.quick_resume_.save = [&](const auto& path, const std::vector<FrozenGame>& state) {
        if (!state.empty() && state[0].processes.size() > 1) return false;
        return process_freeze::save(path, state);
    };
    if (!late_failure.freezeGame(key, true) || suspends != 4 || !journal_before_suspend ||
        process_freeze::load(file) != journal || late_failure.notifications_.empty()) return 1518;

    // An exited process can be forgotten; a failed read cannot. Mixed valid and
    // malformed records must preserve the whole original journal for recovery.
    Launcher gone; gone.hwnd_ = window; gone.quick_resume_ = backend; gone.settings_.quick_resume = false;
    gone.quick_resume_.resume = [](const auto&) { return process_freeze::Result::gone; };
    gone.restoreFrozenGames();
    if (!gone.game_sessions_.empty() || std::filesystem::exists(file)) return 1519;
    const auto corrupt = formatFrozenGames(journal) + "broken record\n";
    if (!atomic_file::write(file, corrupt)) return 1520;
    Launcher unreadable; running(unreadable);
    unreadable.restoreFrozenGames();
    if (unreadable.frozen_state_readable_ || unreadable.notifications_.empty() ||
        unreadable.freezeGame(key, true) || suspends != 4) return 1521;
    std::ifstream input(file, std::ios::binary);
    const std::string preserved{std::istreambuf_iterator<char>{input}, {}}; input.close();
    if (preserved != corrupt) return 1522;
    if (!process_freeze::save(file, {})) return 1523;

    // A game launched via a .lnk shortcut or wrapper launcher may not match findGameProcesses()
    // by its shortcut path, so closeGame() and switchToGame() must also include tracked LaunchJob
    // processes instead of clearing the session and leaving the game running.
#ifdef _WIN32 // Its game is a suspended copy of this test in a job object.
    {
        wchar_t self_exe[MAX_PATH]{};
        const DWORD self_len = GetModuleFileNameW(nullptr, self_exe, MAX_PATH);
        if (!self_len || self_len >= MAX_PATH) return 1524;
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        std::wstring cmd = std::wstring(L"\"") + self_exe + L"\"";
        if (!CreateProcessW(self_exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
            return 1525;
        auto cleanup_child = [&] {
            if (pi.hProcess) { TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 2000); CloseHandle(pi.hProcess); pi.hProcess = nullptr; }
            if (pi.hThread) { CloseHandle(pi.hThread); pi.hThread = nullptr; }
        };
        const auto job = ownLaunchJob(launchJob(pi.hProcess));
        if (!job) { cleanup_child(); return 1526; }

        Game lnk_game;
        lnk_game.kind = GameKind::nonsteam;
        lnk_game.source = GameSource::custom;
        lnk_game.source_id = "zelda-longshot-lnk";
        lnk_game.name = L"Zelda Ocarina of Time";
        lnk_game.executable = L"K:\\NonSteam\\Zelda\\Zelda.lnk";
        lnk_game.installed = true;
        lnk_game.play_action = {lnk_game.executable.wstring(), {}, {}, ActionKind::play};
        const auto lnk_key = gameKey(lnk_game);

        std::vector<GameProcess> focused_procs, terminated_procs;
        Launcher lnk_app;
        lnk_app.hwnd_ = window;
        lnk_app.execute_ = fakeExecute;
        lnk_app.quick_resume_ = backend;
        lnk_app.quick_resume_.find = [](const Game&) { return std::vector<GameProcess>{}; }; // .lnk never matches .exe path.
        lnk_app.quick_resume_.focus = [&](const std::vector<GameProcess>& p) { focused_procs = p; return true; };
        lnk_app.quick_resume_.terminate = [&](const std::vector<GameProcess>& p) { terminated_procs = p; return process_freeze::Result::ok; };
        lnk_app.game_sessions_.try_emplace(lnk_key, 0).first->second.observe(GameActivity::running, 1);
        lnk_app.trackSession(lnk_key, lnk_game, {}, job);

        const bool switched = lnk_app.switchToGame(lnk_game);
        const bool found_in_focus = std::any_of(focused_procs.begin(), focused_procs.end(),
                                                [&](const GameProcess& p) { return p.pid == pi.dwProcessId; });
        lnk_app.closeGame(lnk_game);
        const bool found_in_terminate = std::any_of(terminated_procs.begin(), terminated_procs.end(),
                                                    [&](const GameProcess& p) { return p.pid == pi.dwProcessId; });
        const bool session_cleared = !lnk_app.game_sessions_.contains(lnk_key);
        cleanup_child();
        if (!switched || !found_in_focus) return 1527;
        if (!found_in_terminate || !session_cleared) return 1528;
    }
#endif

    return 0;
}
