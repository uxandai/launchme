// GameOverlayMonitor on Linux and macOS: the target is the running game found among the processes (no window: the
// foreground window is the display server's). Its frames come from what it was started with (game_hud.hpp): Metal's
// HUD in macOS' log, MangoHud's file on Linux. A game a store's client started has neither: `waiting`.
#include "game_overlay_monitor.hpp"
#include "game_hud.hpp"
#include "process_spawn.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <map>
#include <mutex>

namespace {
double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The frames of a game, wherever this system has them.
class Frames {
public:
#ifdef __APPLE__
    Frames() {
        int ends[2]{-1, -1};
        if (::pipe(ends)) return;
        ::fcntl(ends[0], F_SETFL, O_NONBLOCK); ::fcntl(ends[0], F_SETFD, FD_CLOEXEC); ::fcntl(ends[1], F_SETFD, FD_CLOEXEC);
        process_spawn::Options options;
        options.session = true; options.output = ends[1];
        // The system's own reader of its log; it needs an administrator's account.
        if (process_spawn::spawn({"/usr/bin/log", "stream", "--style", "compact", "--predicate", "eventMessage BEGINSWITH \"metal-HUD\""}, options, log_)) log_ = 0;
        ::close(ends[1]);
        input_ = ends[0];
    }
    ~Frames() {
        if (log_ > 0) process_spawn::killGroup(log_);
        if (input_ >= 0) ::close(input_);
    }
    game_fps::Reading read(const std::vector<GameProcess>& processes) {
        if (log_ <= 0 || input_ < 0) return {game_fps::Status::failed};
        char piece[16384];
        for (ssize_t count; (count = ::read(input_, piece, sizeof piece)) > 0;) rest_.append(piece, static_cast<size_t>(count));
        const double now = seconds();
        for (auto end = rest_.find('\n'); end != std::string::npos; end = rest_.find('\n')) {
            if (const auto frames = game_hud::metalFrames(std::string_view(rest_).substr(0, end)); frames && static_cast<pid_t>(frames->pid) != ::getpid()) {
                auto& one = games_[frames->pid];
                one.clock.add(one.history, frames->pid, *frames, now);
            }
            rest_.erase(0, end + 1);
        }
        std::erase_if(games_, [&](const auto& one) { return now - one.second.clock.arrived() > 60; });
        // The game's own process; failing that (a Wine loader under another name) the last one heard from.
        const One* best = nullptr;
        for (const auto& [pid, one] : games_) {
            if (now - one.clock.arrived() > 3) continue;
            const bool own = std::any_of(processes.begin(), processes.end(), [&, id = pid](const GameProcess& process) { return process.pid == id; });
            if (own) { best = &one; break; }
            if (!best || one.clock.arrived() > best->clock.arrived()) best = &one;
        }
        return best ? best->history.read(best->clock.now()) : game_fps::Reading{game_fps::Status::waiting};
    }
private:
    struct One { game_fps::History history; game_hud::MetalClock clock; };
    std::map<uint32_t, One> games_;
    pid_t log_ = 0;
    int input_ = -1;
    std::string rest_;
#else
    game_fps::Reading read(const std::vector<GameProcess>&) {
        // The file written to last; a new one is a new game (or its second renderer).
        std::error_code ec;
        std::filesystem::path newest;
        std::filesystem::file_time_type when{};
        for (std::filesystem::directory_iterator it(game_hud::framesFolder(), ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code own;
            if (it->path().extension() != ".csv" || it->path().stem().string().ends_with("_summary")) continue;
            if (const auto time = it->last_write_time(own); !own && (newest.empty() || time > when)) { newest = it->path(); when = time; }
        }
        if (newest.empty() || std::filesystem::file_time_type::clock::now() - when > std::chrono::seconds(3)) return {game_fps::Status::waiting};
        if (newest != file_) { file_ = newest; at_ = 0; lines_.restart(); history_.clear(); }
        std::ifstream input(file_, std::ios::binary);
        input.seekg(0, std::ios::end);
        const auto size = static_cast<long long>(input.tellg());
        if (size < at_) at_ = 0;
        if (size > at_) {
            std::string text(static_cast<size_t>(size - at_), '\0');
            input.seekg(at_); input.read(text.data(), static_cast<std::streamsize>(text.size()));
            lines_.feed(history_, std::string_view(text).substr(0, static_cast<size_t>(std::max<std::streamsize>(0, input.gcount()))));
            at_ = size;
        }
        // It is kept in memory: what has been read goes. MangoHud appends, so its next line starts the file again.
        if (at_ > 4 * 1024 * 1024) { std::filesystem::resize_file(file_, 0, ec); if (!ec) at_ = 0; }
        return history_.read(lines_.now());
    }
private:
    game_fps::History history_;
    game_hud::MangoLines lines_;
    std::filesystem::path file_;
    long long at_ = 0;
#endif
};
}

struct GameOverlayMonitor::State {
    mutable std::mutex mutex;
    std::condition_variable wake;
    bool started = false, stop = false, enabled = false, fps = false;
    std::shared_ptr<const std::vector<Game>> candidates = std::make_shared<const std::vector<Game>>();
    Snapshot value;
};
GameOverlayMonitor::GameOverlayMonitor() : state_(std::make_shared<State>()) {}
GameOverlayMonitor::~GameOverlayMonitor() { stop(); }
void GameOverlayMonitor::stop() {
    { std::lock_guard lock(state_->mutex); state_->stop = true; }
    state_->wake.notify_all();
}
void GameOverlayMonitor::started(std::optional<StartedGame>) {} // Games are known by their processes here, not by a window.
void GameOverlayMonitor::scaler(uint32_t) {} // lsfg-vk works inside the game.
void GameOverlayMonitor::configure(bool enabled, bool fps, HWND) {
    { std::lock_guard lock(state_->mutex); state_->enabled = enabled; state_->fps = fps; }
    state_->wake.notify_one();
}
void GameOverlayMonitor::candidates(std::vector<Game> games) {
    { std::lock_guard lock(state_->mutex); state_->candidates = std::make_shared<const std::vector<Game>>(std::move(games)); }
    state_->wake.notify_one();
}
GameOverlayMonitor::Snapshot GameOverlayMonitor::snapshot() const { std::lock_guard lock(state_->mutex); return state_->value; }
void GameOverlayMonitor::start(BackgroundWork& work) {
    { std::lock_guard lock(state_->mutex); if (state_->started) return; state_->started = true; }
    const auto shared = state_;
    const auto publish = [shared](std::optional<GameWindow> target, game_fps::Reading fps = {}) {
        std::lock_guard lock(shared->mutex);
        if (shared->value.target != target || shared->value.fps != fps) { shared->value.target = std::move(target); shared->value.fps = std::move(fps); ++shared->value.revision; }
    };
    work.start([shared, publish] {
        std::unique_ptr<Frames> frames;
        for (;;) {
            std::shared_ptr<const std::vector<Game>> games;
            bool fps = false;
            {
                std::unique_lock lock(shared->mutex);
                shared->wake.wait(lock, [&] { return shared->stop || shared->enabled; });
                if (shared->stop) break;
                games = shared->candidates; fps = shared->fps;
            }
            // The game started last: its newest process (a launcher stub's game outlives the stub).
            std::optional<GameWindow> target;
            std::vector<GameProcess> running;
            for (const auto index : findRunningGames(*games)) {
                auto processes = findGameProcesses((*games)[index]);
                if (processes.empty()) continue;
                const auto newest = *std::max_element(processes.begin(), processes.end(),
                    [](const GameProcess& a, const GameProcess& b) { return a.created < b.created; });
                if (!target || newest.created > target->process.created) {
                    target = GameWindow{nullptr, newest, gameKey((*games)[index])};
                    running = std::move(processes);
                }
            }
            if (fps && target && !frames) frames = std::make_unique<Frames>();
            if (!fps || !target) frames.reset();
            auto reading = frames ? frames->read(running) : game_fps::Reading{fps ? game_fps::Status::waiting : game_fps::Status::disabled};
            publish(std::move(target), std::move(reading));
            std::unique_lock lock(shared->mutex);
            shared->wake.wait_for(lock, std::chrono::seconds(1));
            if (shared->stop) break;
            if (!shared->enabled) { lock.unlock(); publish({}); }
        }
    }, [publish](std::exception_ptr) { publish({}); });
}
