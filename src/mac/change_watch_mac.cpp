#include "../platform/change_watch.hpp"

#include <CoreServices/CoreServices.h>
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <climits>
#include <cstdlib>
#include <list>
#include <mutex>
#include <string>
#include <utility>

namespace {
// Both ends close in started programs and never block.
void openPipe(int& read_end, int& write_end) {
    int ends[2]{-1, -1};
    if (::pipe(ends) != 0) return;
    for (const int end : ends) { ::fcntl(end, F_SETFD, FD_CLOEXEC); ::fcntl(end, F_SETFL, O_NONBLOCK); }
    read_end = ends[0];
    write_end = ends[1];
}
void drain(int fd) { char bytes[256]; while (::read(fd, bytes, sizeof(bytes)) > 0) {} }
void poke(int fd) { const char one = 1; [[maybe_unused]] const auto written = ::write(fd, &one, 1); } // Full: already signalled.
void closeEnd(int& fd) { if (fd >= 0) ::close(fd); fd = -1; }
}

WakeSignal::WakeSignal() { openPipe(event, signal_); }
WakeSignal::~WakeSignal() { closeEnd(event); closeEnd(signal_); }
void WakeSignal::wake() const { if (signal_ >= 0) poke(signal_); }

struct ChangeWatch::State {
    struct Source {
        State* owner = nullptr;
        std::string folder; // As FSEvents names it: without symbolic links.
        bool subtree = false;
        std::atomic_bool gone{false};
        timespec started{}; // Events of what was there before are late news.
        FSEventStreamRef stream = nullptr;
    };
    int changed = -1, signal = -1;
    dispatch_queue_t queue = nullptr;
    std::list<Source> sources; // Addresses are the callbacks' contexts.

    static void event(ConstFSEventStreamRef, void* context, size_t count, void* paths, const FSEventStreamEventFlags* flags, const FSEventStreamEventId*) {
        auto& source = *static_cast<Source*>(context);
        const auto* names = static_cast<const char* const*>(paths);
        for (size_t i = 0; i < count; ++i) {
            if (flags[i] & kFSEventStreamEventFlagRootChanged) {
                char now[PATH_MAX];
                if (!::realpath(source.folder.c_str(), now) || source.folder != now) source.gone.store(true);
                poke(source.owner->signal);
                return;
            }
            if (flags[i] & kFSEventStreamEventFlagHistoryDone) continue;
            if (!source.subtree) { // Only what lies in the folder itself.
                const std::string_view name(names[i]);
                const auto slash = name.rfind('/');
                if (name != source.folder && (slash == std::string_view::npos || name.substr(0, slash) != source.folder)) continue;
            }
            struct stat info{};
            if (::lstat(names[i], &info) == 0 && std::pair(info.st_ctimespec.tv_sec, info.st_ctimespec.tv_nsec) < std::pair(source.started.tv_sec, source.started.tv_nsec)) continue;
            poke(source.owner->signal);
            return;
        }
    }
    static void stop(Source& source) {
        if (!source.stream) return;
        FSEventStreamStop(source.stream);
        FSEventStreamInvalidate(source.stream);
        FSEventStreamRelease(source.stream);
        source.stream = nullptr;
    }
    void clear() {
        for (auto& source : sources) stop(source);
        if (queue) dispatch_sync_f(queue, nullptr, [](void*) {}); // A callback already running ends first.
        sources.clear();
    }
};

ChangeWatch::ChangeWatch() : state_(std::make_unique<State>()) {}
ChangeWatch::~ChangeWatch() {
    clear();
    if (state_->queue) dispatch_release(state_->queue);
    closeEnd(state_->changed);
    closeEnd(state_->signal);
}

bool ChangeWatch::directory(const std::filesystem::path& folder, bool subtree, uint32_t) {
    constexpr size_t max_sources = 63; // As elsewhere.
    std::error_code error;
    if (folder.empty() || size() >= max_sources || !std::filesystem::is_directory(folder, error)) return false;
    char resolved[PATH_MAX];
    if (!::realpath(folder.c_str(), resolved)) return false;
    auto& state = *state_;
    if (state.changed < 0) openPipe(state.changed, state.signal);
    if (!state.queue) state.queue = dispatch_queue_create("io.github.launchme.change-watch", DISPATCH_QUEUE_SERIAL);
    if (state.changed < 0 || !state.queue) return false;
    auto& source = state.sources.emplace_back();
    source.owner = &state;
    source.folder = resolved;
    source.subtree = subtree;
    ::clock_gettime(CLOCK_REALTIME, &source.started);
    FSEventStreamContext context{0, &source, nullptr, nullptr, nullptr};
    CFStringRef name = CFStringCreateWithFileSystemRepresentation(nullptr, resolved);
    CFArrayRef names = name ? CFArrayCreate(nullptr, reinterpret_cast<const void**>(&name), 1, &kCFTypeArrayCallBacks) : nullptr;
    if (names)
        source.stream = FSEventStreamCreate(nullptr, &State::event, &context, names, kFSEventStreamEventIdSinceNow, 0.05,
            kFSEventStreamCreateFlagNoDefer | kFSEventStreamCreateFlagWatchRoot | kFSEventStreamCreateFlagFileEvents);
    if (names) CFRelease(names);
    if (name) CFRelease(name);
    if (source.stream) FSEventStreamSetDispatchQueue(source.stream, state.queue);
    if (!source.stream || !FSEventStreamStart(source.stream)) {
        if (source.stream) { FSEventStreamInvalidate(source.stream); FSEventStreamRelease(source.stream); source.stream = nullptr; }
        state.sources.pop_back();
        return false;
    }
    return true;
}

void ChangeWatch::clear() {
    state_->clear();
    if (state_->changed >= 0) drain(state_->changed);
}
size_t ChangeWatch::size() const { return state_->sources.size(); }

ChangeWatch::Result ChangeWatch::wait(uint32_t timeout_ms) {
    pollfd items[2]{};
    nfds_t count = 0;
    const bool watching = !state_->sources.empty();
    if (watching) items[count++] = {state_->changed, POLLIN, 0};
    if (wake_ >= 0) items[count++] = {wake_, POLLIN, 0};
    if (!count) { Sleep(timeout_ms); return Result::timeout; }
    const int ready = ::poll(items, count, static_cast<int>(std::min<uint32_t>(timeout_ms, INT32_MAX)));
    if (ready == 0) return Result::timeout;
    if (ready < 0) { Sleep(timeout_ms); return Result::timeout; }
    if (watching && (items[0].revents & POLLIN)) { // Sources first: a pending wake stays for the next wait.
        drain(state_->changed);
        for (auto it = state_->sources.begin(); it != state_->sources.end();) {
            if (!it->gone.load()) { ++it; continue; }
            State::stop(*it);
            dispatch_sync_f(state_->queue, nullptr, [](void*) {});
            it = state_->sources.erase(it);
        }
        return Result::changed;
    }
    drain(wake_);
    return Result::woken;
}

bool ChangeWatch::settle(uint32_t quiet_ms, uint32_t limit_ms) {
    const auto start = GetTickCount64();
    while (GetTickCount64() - start < limit_ms) {
        const auto result = wait(quiet_ms);
        if (result == Result::timeout) return true;
        if (result == Result::woken) return false;
    }
    return true;
}
