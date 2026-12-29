#include "game_overlay_monitor.hpp"
#include <PresentMonTraceConsumer.hpp>
#include <TraceSession.hpp>
#include <dxgi.h>
#include <shellapi.h>

namespace {
double qpcSeconds() {
    LARGE_INTEGER now{}, frequency{};
    QueryPerformanceCounter(&now); QueryPerformanceFrequency(&frequency);
    return static_cast<double>(now.QuadPart) / frequency.QuadPart;
}
// Both the ETW session and its consumer outlive ProcessTrace. Only this worker
// starts/stops them; no caller waits for ETW on the window thread.
class Capture {
public:
    // scaler: what covers the game with its own picture. The game's frames then never reach the screen, so following
    // them there finds none, or only lost ones: both are counted as they are handed over.
    explicit Capture(uint32_t pid, uint32_t scaler) : pid_(pid), scaler_(scaler) {
        consumer_.mFilteredProcessIds = true;
        consumer_.mTrackDisplay = !scaler;
        consumer_.AddTrackedProcessForFiltering(pid);
        if (scaler) consumer_.AddTrackedProcessForFiltering(scaler);
        const auto name = L"Launchme-FPS-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        error_ = session_.Start(&consumer_, nullptr, nullptr, name.c_str());
        if (error_ != ERROR_SUCCESS) return;
        try {
            thread_ = std::thread([this, handle = session_.mTraceHandle] {
                try {
                    auto trace = handle;
                    const auto status = ProcessTrace(&trace, 1, nullptr, nullptr);
                    if (status != ERROR_SUCCESS && status != ERROR_CANCELLED) failed_ = true;
                } catch (...) { failed_ = true; }
            });
        } catch (...) { session_.Stop(); error_ = ERROR_NOT_ENOUGH_MEMORY; }
    }
    ~Capture() { session_.Stop(); if (thread_.joinable()) thread_.join(); }
    uint32_t scaler() const { return scaler_; }
    // `look`: how the frames that came since the last call got to the screen.
    game_fps::Reading read(game_fps::History& history, fullscreen_compat::Look& look) {
        look.trace = fullscreen_compat::Trace::absent;
        if (error_ != ERROR_SUCCESS) return {error_ == ERROR_ACCESS_DENIED || error_ == ERROR_PRIVILEGE_NOT_HELD ?
            game_fps::Status::denied : game_fps::Status::failed};
        if (failed_) return {game_fps::Status::failed};
        look.trace = fullscreen_compat::Trace::waiting;
        std::vector<std::shared_ptr<PresentEvent>> presents, lost;
        std::vector<ProcessEvent> processes;
        consumer_.DequeuePresentEvents(presents);
        consumer_.DequeueLostPresentEvents(lost);
        consumer_.DequeueProcessEvents(processes);
        ULONG events = 0, buffers = 0;
        if (session_.CheckLostReports(&events, &buffers) != ERROR_SUCCESS) return {game_fps::Status::failed};
        const bool discontinuity = events != lost_events_ || buffers != lost_buffers_ ||
            std::any_of(lost.begin(), lost.end(), [&](const auto& present) { return present->ProcessId == pid_; });
        lost_events_ = events; lost_buffers_ = buffers;
        if (discontinuity && !scaler_) { history.clear(); return {game_fps::Status::collecting}; }
        const double frequency = static_cast<double>(session_.mTimestampFrequency.QuadPart);
        if (frequency <= 0) return {game_fps::Status::failed};
        // Displayed presents only: dropped/test/failed presents do not inflate FPS.
        for (const auto& p : presents) {
            if (p->IsLost || (p->PresentFlags & DXGI_PRESENT_TEST)) continue;
            if (scaler_) {
                if (p->ProcessId == scaler_) shown_.present(p->SwapChainAddress, p->PresentStartTime / frequency);
                else if (p->ProcessId == pid_) history.present(p->SwapChainAddress, p->PresentStartTime / frequency);
                continue;
            }
            if (p->ProcessId == pid_ && !p->IsLost && p->FinalState == PresentResult::Presented && p->ScreenTime) {
                history.present(p->SwapChainAddress, p->ScreenTime / frequency);
                if (p->PresentMode == PresentMode::Unknown) continue;
                const bool legacy = p->PresentMode == PresentMode::Hardware_Legacy_Flip || p->PresentMode == PresentMode::Hardware_Legacy_Copy_To_Front_Buffer;
                ++(legacy ? look.legacy : look.other);
                look.trace = fullscreen_compat::Trace::read;
            }
        }
        const auto now = qpcSeconds();
        auto reading = history.read(now);
        if (const auto shown = shown_.read(now); scaler_ && shown.status == game_fps::Status::ready) reading.shown = shown.fps;
        return reading;
    }
private:
    PMTraceConsumer consumer_;
    uint32_t pid_ = 0, scaler_ = 0;
    game_fps::History shown_; // The scaler's.
    TraceSession session_;
    ULONG error_ = ERROR_SUCCESS, lost_events_ = 0, lost_buffers_ = 0;
    std::atomic_bool failed_{false};
    std::thread thread_;
};
}

struct GameOverlayMonitor::State {
    mutable std::mutex mutex;
    std::condition_variable wake;
    bool started = false, stop = false, enabled = false, fps = false;
    HWND retained = nullptr;
    uint32_t scaler = 0;
    std::shared_ptr<const StartedGame> started_game;
    std::shared_ptr<const std::vector<Game>> candidates = std::make_shared<const std::vector<Game>>();
    Snapshot value;
};
GameOverlayMonitor::GameOverlayMonitor() : state_(std::make_shared<State>()) {}
GameOverlayMonitor::~GameOverlayMonitor() { stop(); }
void GameOverlayMonitor::stop() {
    { std::lock_guard lock(state_->mutex); state_->stop = true; }
    state_->wake.notify_all();
}
void GameOverlayMonitor::configure(bool enabled, bool fps, HWND retained) {
    { std::lock_guard lock(state_->mutex); state_->enabled = enabled; state_->fps = fps; state_->retained = retained; }
    state_->wake.notify_one();
}
void GameOverlayMonitor::candidates(std::vector<Game> games) {
    { std::lock_guard lock(state_->mutex); state_->candidates = std::make_shared<const std::vector<Game>>(std::move(games)); }
    state_->wake.notify_one();
}
void GameOverlayMonitor::started(std::optional<StartedGame> game) {
    std::lock_guard lock(state_->mutex);
    state_->started_game = game ? std::make_shared<const StartedGame>(std::move(*game)) : nullptr;
}
void GameOverlayMonitor::scaler(uint32_t pid) { std::lock_guard lock(state_->mutex); state_->scaler = pid; }
GameOverlayMonitor::Snapshot GameOverlayMonitor::snapshot() const { std::lock_guard lock(state_->mutex); return state_->value; }
void GameOverlayMonitor::start(BackgroundWork& work) {
    { std::lock_guard lock(state_->mutex); if (state_->started) return; state_->started = true; }
    const auto shared = state_;
    using fullscreen_compat::Answer;
    using fullscreen_compat::Trace;
    const auto publish = [shared](std::optional<GameWindow> target, game_fps::Reading fps, Answer exclusive = Answer::unknown, bool traced = true) {
        std::lock_guard lock(shared->mutex);
        if (shared->value.target != target || shared->value.fps != fps || shared->value.exclusive != exclusive || shared->value.exclusive_traced != traced) {
            shared->value.target = std::move(target); shared->value.fps = fps; shared->value.exclusive = exclusive; shared->value.exclusive_traced = traced; ++shared->value.revision;
        }
    };
    work.start([shared, publish] {
        std::unique_ptr<Capture> capture;
        game_fps::History history;
        std::optional<GameWindow> target;
        std::shared_ptr<const std::vector<Game>> candidates;
        HWND last_window = nullptr;
        uint64_t probe = 0;
        fullscreen_compat::Watch fullscreen;
        bool refused = false; // Windows gives no trace: what the shell says is all there is.
        for (;;) {
            bool enabled = false, fps = false;
            HWND retained = nullptr;
            uint32_t scaler = 0;
            std::shared_ptr<const std::vector<Game>> games;
            std::shared_ptr<const StartedGame> started_game;
            {
                std::unique_lock lock(shared->mutex);
                if (!shared->enabled && !capture) shared->wake.wait(lock, [&] { return shared->stop || shared->enabled; });
                if (shared->stop) break;
                enabled = shared->enabled; fps = shared->fps; retained = shared->retained; scaler = shared->scaler; games = shared->candidates; started_game = shared->started_game;
            }
            const auto foreground = GetForegroundWindow();
            DWORD foreground_pid = 0;
            GetWindowThreadProcessId(foreground, &foreground_pid);
            const auto window = retained && foreground_pid == GetCurrentProcessId() ? retained : foreground;
            auto next = target;
            if (!enabled) next.reset();
            else if (window != last_window || games != candidates || GetTickCount64() >= probe) {
                next = findWindowGame(window, *games);
                std::wstring why;
                if (!next && started_game) next = findStartedGameWindow(window, *started_game, &why);
                // Taken before, it stays the game's while it is in front: a session may end for want of a process to follow.
                DWORD pid = 0;
                if (!next && target && target->window == window && GetWindowThreadProcessId(window, &pid) && pid == target->process.pid) next = target;
                std::lock_guard lock(shared->mutex);
                if (!why.empty() && !next && shared->value.stranger != why) { shared->value.stranger = std::move(why); ++shared->value.revision; }
                last_window = window; candidates = games; probe = GetTickCount64() + 1000;
            }
            if (next != target) { fullscreen.clear(); refused = false; }
            // Exclusive fullscreen is judged while the game itself is in front: under Guide it has already lost the
            // display, and what was found before stays. Its frames are traced for that moment even with the counter off.
            const bool in_front = next && foreground == next->window;
            QUERY_USER_NOTIFICATION_STATE shell{};
            fullscreen_compat::Look look;
            look.shell = in_front && SUCCEEDED(SHQueryUserNotificationState(&shell)) && shell == QUNS_RUNNING_D3D_FULL_SCREEN;
            const bool trace = fps || (in_front && !refused && fullscreen.wantsTrace(look.shell, GetTickCount64()));
            if (next != target || !trace) { capture.reset(); history.clear(); }
            target = next;
            if (capture && capture->scaler() != scaler) capture.reset(); // The frames so far stay.
            if (enabled && trace && target && !capture) capture = std::make_unique<Capture>(target->process.pid, scaler);
            auto reading = game_fps::Reading{!fps ? game_fps::Status::disabled : game_fps::Status::waiting};
            look.trace = refused ? Trace::absent : Trace::waiting;
            if (capture) {
                const auto measured = capture->read(history, look); // Keep the drawer live while Guide is open.
                refused = look.trace == Trace::absent;
                if (fps) reading = measured;
            }
            if (in_front) fullscreen.look(look, GetTickCount64());
            publish(target, reading, fullscreen.answer(), !refused);
            std::unique_lock lock(shared->mutex);
            shared->wake.wait_for(lock, std::chrono::milliseconds(250));
            if (shared->stop) break;
        }
    }, [publish](std::exception_ptr) { publish({}, {game_fps::Status::failed}); });
}
