// Clips on Linux: gpu-screen-recorder (https://git.dec05eba.com/gpu-screen-recorder) keeps the last seconds in memory
// and writes them on SIGUSR1, naming the file on its output. It records the first display and what the computer plays.
#include "clip_recorder.hpp"
#ifndef __APPLE__
#include "process_spawn.hpp"
#include "../library/xdg_paths.hpp"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace clip_recorder {
namespace {

std::filesystem::path program() { return xdg_paths::findProgram({L"gpu-screen-recorder"}); }

class ReplayRecorder final : public Recorder {
public:
    explicit ReplayRecorder(const std::filesystem::path& program) {
        int ends[2]{-1, -1};
        if (::pipe2(ends, O_CLOEXEC)) return;
        std::error_code ec;
        folder_ = std::filesystem::temp_directory_path(ec) / ("launchme-clips-" + std::to_string(::getuid()));
        std::filesystem::create_directories(folder_, ec);
        process_spawn::Options options;
        options.session = true;
        options.output = ends[1];
        const auto seconds = std::to_string(clip_seconds), rate = std::to_string(frames_per_second);
        if (process_spawn::spawn({program.string(), "-w", "screen", "-c", "mp4", "-k", "h264", "-s", "1920x" + std::to_string(tallest), "-f", rate, "-r", seconds,
                                  "-bm", "cbr", "-q", "15000", "-a", "default_output", "-v", "no", "-o", folder_.string()}, options, child_)) child_ = 0;
        ::close(ends[1]);
        output_ = ends[0];
        ::fcntl(output_, F_SETFL, O_NONBLOCK);
        started_ = std::chrono::steady_clock::now();
    }
    ~ReplayRecorder() override {
        if (running()) {
            ::kill(child_, SIGINT); // Ends without a file.
            if (!process_spawn::waitExit(child_, std::chrono::seconds(3))) process_spawn::killGroup(child_);
        }
        if (output_ >= 0) ::close(output_);
    }
    State state() const override {
        if (!running()) return State::failed;
        return std::chrono::steady_clock::now() - started_ < std::chrono::seconds(2) ? State::starting : State::recording;
    }
    std::optional<std::filesystem::path> save(const std::filesystem::path& folder) override {
        if (state() != State::recording) return std::nullopt;
        read(); said_.clear();
        if (::kill(child_, SIGUSR1)) return std::nullopt;
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (std::chrono::steady_clock::now() < until && running()) {
            pollfd wait{output_, POLLIN, 0};
            ::poll(&wait, 1, 200);
            read();
            const auto end = said_.find('\n');
            if (end == std::string::npos) continue;
            const std::filesystem::path made = said_.substr(0, end);
            std::error_code ec;
            if (!made.is_absolute() || !std::filesystem::is_regular_file(made, ec)) return std::nullopt;
            std::filesystem::create_directories(folder, ec);
            const auto file = folder / (".launchme-clip-" + std::to_string(::getpid()) + ".mp4");
            std::filesystem::rename(made, file, ec);
            if (ec) { // Another disk.
                std::filesystem::copy_file(made, file, std::filesystem::copy_options::overwrite_existing, ec);
                std::error_code ignored;
                std::filesystem::remove(made, ignored);
                if (ec) return std::nullopt;
            }
            return file;
        }
        return std::nullopt;
    }
private:
    bool running() const {
        std::scoped_lock lock(mutex_);
        if (child_ > 0 && !ended_) ended_ = process_spawn::waitExit(child_, std::chrono::milliseconds(0)).has_value();
        return child_ > 0 && !ended_;
    }
    void read() {
        char piece[4096];
        for (ssize_t count; (count = ::read(output_, piece, sizeof piece)) > 0;) said_.append(piece, static_cast<size_t>(count));
    }
    std::filesystem::path folder_;
    pid_t child_ = 0;
    int output_ = -1;
    std::string said_;
    std::chrono::steady_clock::time_point started_;
    mutable std::mutex mutex_;
    mutable bool ended_ = false;
};

} // namespace

Support support() { return program().empty() ? Support::no_program : Support::ready; }

std::shared_ptr<Recorder> start(const Target&) {
    const auto found = program();
    if (found.empty()) return nullptr;
    return std::make_shared<ReplayRecorder>(found);
}

} // namespace clip_recorder
#else
namespace clip_recorder {
Support support() { return Support::not_offered; }
std::shared_ptr<Recorder> start(const Target&) { return nullptr; }
} // namespace clip_recorder
#endif
