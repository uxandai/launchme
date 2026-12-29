#include "discord_presence.hpp"
#include "json.hpp"

#include <algorithm>
#include <filesystem>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace discord_presence {
namespace {
uint32_t number(const unsigned char* at) { return at[0] | at[1] << 8 | at[2] << 16 | static_cast<uint32_t>(at[3]) << 24; }

// Discord takes 2 to 128 characters; a cut never leaves half of one.
std::string named(std::string_view name) {
    std::string text(name.substr(0, 120));
    if (name.size() > text.size()) {
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
        if (!text.empty() && static_cast<unsigned char>(text.back()) >= 0xC0) text.pop_back();
        text += "…";
    }
    while (text.size() < 2) text += ' ';
    return text;
}

uint32_t processId() {
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return static_cast<uint32_t>(getpid());
#endif
}

// A whole packet out of a transport that reads exactly `size` bytes, or fails.
template <class Exactly> std::optional<Packet> readPacket(const Exactly& exactly) {
    unsigned char head[8];
    if (!exactly(head, sizeof(head))) return std::nullopt;
    const uint32_t size = number(head + 4);
    if (size > max_body) return std::nullopt;
    Packet packet{static_cast<Op>(number(head)), std::string(size, '\0')};
    if (size && !exactly(packet.body.data(), size)) return std::nullopt;
    return packet;
}

#ifdef _WIN32
class Local final : public Channel {
public:
    explicit Local(HANDLE pipe) : pipe_(pipe), event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~Local() override { CloseHandle(pipe_); if (event_) CloseHandle(event_); }
    bool write(std::string_view bytes) override {
        const auto until = GetTickCount64() + 2000;
        for (size_t done = 0; done < bytes.size();) {
            const DWORD count = transfer(true, const_cast<char*>(bytes.data() + done), static_cast<DWORD>(bytes.size() - done), until);
            if (!count) return false;
            done += count;
        }
        return true;
    }
    std::optional<Packet> read(std::chrono::milliseconds wait) override {
        const auto until = GetTickCount64() + static_cast<ULONGLONG>(wait.count());
        return readPacket([&](void* to, size_t size) {
            for (size_t done = 0; done < size;) {
                const DWORD count = transfer(false, static_cast<char*>(to) + done, static_cast<DWORD>(size - done), until);
                if (!count) return false;
                done += count;
            }
            return true;
        });
    }
private:
    DWORD transfer(bool out, void* data, DWORD size, ULONGLONG until) {
        if (!event_) return 0;
        OVERLAPPED state{}; state.hEvent = event_;
        ResetEvent(event_);
        const BOOL done = out ? WriteFile(pipe_, data, size, nullptr, &state) : ReadFile(pipe_, data, size, nullptr, &state);
        if (!done && GetLastError() != ERROR_IO_PENDING) return 0;
        const auto now = GetTickCount64();
        if (WaitForSingleObject(event_, now < until ? static_cast<DWORD>(until - now) : 0) != WAIT_OBJECT_0) CancelIoEx(pipe_, &state);
        DWORD count = 0; // Waits for a cancelled transfer too: `state` and the buffer stay valid until it is over.
        return GetOverlappedResult(pipe_, &state, &count, TRUE) ? count : 0;
    }
    HANDLE pipe_, event_;
};
#else
class Local final : public Channel {
public:
    explicit Local(int socket) : socket_(socket) {}
    ~Local() override { ::close(socket_); }
    bool write(std::string_view bytes) override {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL | MSG_DONTWAIT;
#else
        constexpr int flags = MSG_DONTWAIT; // macOS: SO_NOSIGPIPE, set when it was opened.
#endif
        for (size_t done = 0; done < bytes.size();) {
            if (!ready(POLLOUT, until)) return false;
            const auto count = ::send(socket_, bytes.data() + done, bytes.size() - done, flags);
            if (count > 0) done += static_cast<size_t>(count);
            else if (count < 0 && errno != EINTR && errno != EAGAIN) return false;
        }
        return true;
    }
    std::optional<Packet> read(std::chrono::milliseconds wait) override {
        const auto until = std::chrono::steady_clock::now() + wait;
        return readPacket([&](void* to, size_t size) {
            for (size_t done = 0; done < size;) {
                if (!ready(POLLIN, until)) return false;
                const auto count = ::recv(socket_, static_cast<char*>(to) + done, size - done, MSG_DONTWAIT);
                if (count > 0) done += static_cast<size_t>(count);
                else if (count == 0 || (errno != EINTR && errno != EAGAIN)) return false;
            }
            return true;
        });
    }
private:
    bool ready(short events, std::chrono::steady_clock::time_point until) const {
        for (;;) {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
            pollfd one{socket_, events, 0};
            const int found = ::poll(&one, 1, static_cast<int>(std::max<long long>(left, 0)));
            if (found > 0) return true;
            if (found == 0 || errno != EINTR) return false;
        }
    }
    int socket_;
};
#endif
} // namespace

std::string pack(Op op, std::string_view body) {
    std::string out;
    out.reserve(body.size() + 8);
    for (const uint32_t value : {static_cast<uint32_t>(op), static_cast<uint32_t>(body.size())})
        for (int shift = 0; shift < 32; shift += 8) out += static_cast<char>(value >> shift & 0xFF);
    return out.append(body);
}

std::string handshake(std::string_view application) { return "{\"v\":1,\"client_id\":" + json::quote(application) + "}"; }

std::string activityCommand(const Activity& activity, uint32_t process, uint64_t nonce) {
    // status_display_type 2: friends' lists name the game (details) and not Launchme.
    return "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"" + std::to_string(nonce) + "\",\"args\":{\"pid\":" + std::to_string(process) +
           ",\"activity\":{\"type\":0,\"status_display_type\":2,\"details\":" + json::quote(named(activity.game)) +
           ",\"timestamps\":{\"start\":" + std::to_string(activity.started) + "}}}}";
}

std::unique_ptr<Channel> openLocal() {
#ifdef _WIN32
    for (int index = 0; index < 10; ++index) {
        // Whoever holds the pipe may know who asks, never act as them.
        const auto pipe = CreateFileW((L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(index)).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) return std::make_unique<Local>(pipe);
    }
#else
    std::filesystem::path runtime = "/tmp";
    for (const char* name : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"})
        if (const char* value = std::getenv(name); value && *value) { runtime = value; break; }
    for (const auto& folder : {runtime, runtime / "app" / "com.discordapp.Discord", runtime / "app" / "com.discordapp.DiscordCanary", runtime / "snap.discord"})
        for (int index = 0; index < 10; ++index) {
            const auto path = (folder / ("discord-ipc-" + std::to_string(index))).string();
            sockaddr_un address{};
            if (path.size() >= sizeof(address.sun_path)) continue;
            address.sun_family = AF_UNIX;
            std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
            const int one = ::socket(AF_UNIX, SOCK_STREAM, 0);
            if (one < 0) continue;
#ifdef SO_NOSIGPIPE
            const int on = 1; ::setsockopt(one, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
            if (::connect(one, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0) return std::make_unique<Local>(one);
            ::close(one);
        }
#endif
    return nullptr;
}

Presence::Presence(std::string application, Open open, Pace pace)
    : application_(std::move(application)), open_(std::move(open)), pace_(pace), thread_([this] { run(); }) {}

Presence::~Presence() {
    { std::lock_guard lock(mutex_); stop_ = true; }
    wake_.notify_all();
    thread_.join();
}

void Presence::show(std::optional<Activity> activity) {
    {
        std::lock_guard lock(mutex_);
        if (wanted_ == activity) return;
        wanted_ = std::move(activity);
    }
    wake_.notify_all();
}

bool Presence::connect(std::unique_ptr<Channel>& channel) const {
    channel = open_();
    if (channel && channel->write(pack(Op::handshake, handshake(application_))))
        if (const auto answer = channel->read(pace_.answer); answer && answer->op == Op::frame) return true; // READY.
    channel.reset();
    return false;
}

void Presence::run() {
    std::unique_ptr<Channel> channel;
    std::optional<Activity> shown;
    uint64_t nonce = 0;
    std::unique_lock lock(mutex_);
    while (!stop_) {
        if (!wanted_) { // Discord drops the activity with its connection.
            if (channel) { lock.unlock(); channel.reset(); lock.lock(); }
            shown.reset();
            wake_.wait(lock, [&] { return stop_ || wanted_; });
            continue;
        }
        const auto target = *wanted_;
        const auto changed = [&] { return stop_ || wanted_ != target; };
        lock.unlock();
        bool good = channel || connect(channel);
        if (good && shown != target) {
            // Hidden while the connection was made: it is not sent.
            lock.lock(); const bool still = !changed(); lock.unlock();
            if (!still) { lock.lock(); continue; }
            good = channel->write(pack(Op::frame, activityCommand(target, processId(), ++nonce)));
            const auto answer = good ? channel->read(pace_.answer) : std::nullopt;
            good = answer && answer->op != Op::close;
            if (good && answer->op == Op::ping) good = channel->write(pack(Op::pong, answer->body));
            if (good) shown = target;
        } else if (good) {
            // Resting: a closed Discord, or one that asks whether anybody is here.
            if (const auto packet = channel->read(std::chrono::milliseconds(0)); packet && packet->op == Op::ping) good = channel->write(pack(Op::pong, packet->body));
            else if (packet && packet->op == Op::close) good = false;
            else if (!packet) good = channel->write(pack(Op::ping, "{}"));
        }
        if (!good) { channel.reset(); shown.reset(); }
        lock.lock();
        // Discord takes five updates in twenty seconds. A game to hide does not wait for that.
        if (shown) wake_.wait_for(lock, pace_.between, [&] { return stop_ || !wanted_; });
        wake_.wait_for(lock, pace_.retry, changed);
    }
}
} // namespace discord_presence
