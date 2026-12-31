#include "recomp_channel.hpp"
#include "text_encoding.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace recomp_channel {
namespace {
HANDLE createPipe(const std::wstring& name, bool first) {
    DWORD open_mode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED;
    if (first) open_mode |= FILE_FLAG_FIRST_PIPE_INSTANCE;
    return CreateNamedPipeW(
        name.c_str(),
        open_mode,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        8,
        64 * 1024,
        64 * 1024,
        0,
        nullptr);
}

enum class ConnectState { failed, pending, connected };

ConnectState startConnect(HANDLE pipe, OVERLAPPED& ov, HANDLE event) {
    ResetEvent(event);
    ov = {};
    ov.hEvent = event;
    if (ConnectNamedPipe(pipe, &ov)) return ConnectState::connected;
    const DWORD err = GetLastError();
    if (err == ERROR_PIPE_CONNECTED) return ConnectState::connected;
    return err == ERROR_IO_PENDING ? ConnectState::pending : ConnectState::failed;
}
} // namespace

struct Server::Impl {
    std::wstring address;
    OnLine on_line;
    std::atomic_bool running{false};
    std::atomic_bool stop{false};
    HANDLE stop_event = nullptr;
    HANDLE write_event = nullptr;
    std::mutex mutex;
    std::deque<std::string> outgoing;
    std::thread thread;

    void closeEvents() {
        if (stop_event) { CloseHandle(stop_event); stop_event = nullptr; }
        if (write_event) { CloseHandle(write_event); write_event = nullptr; }
    }

    void run(HANDLE first_pipe) {
        HANDLE listen_pipe = first_pipe;
        HANDLE client_pipe = INVALID_HANDLE_VALUE;
        HANDLE conn_ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE read_ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE write_ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        OVERLAPPED conn_ov{}, read_ov{}, write_ov{};
        conn_ov.hEvent = conn_ev;
        read_ov.hEvent = read_ev;
        write_ov.hEvent = write_ev;

        bool conn_pending = false;
        bool read_pending = false;
        bool write_pending = false;
        std::vector<char> read_buf(8192);
        std::string line_buf;
        std::string active_write;
        size_t active_write_off = 0;

        const auto dropClient = [&] {
            if (client_pipe == INVALID_HANDLE_VALUE) return;
            CancelIoEx(client_pipe, nullptr);
            DisconnectNamedPipe(client_pipe);
            CloseHandle(client_pipe);
            client_pipe = INVALID_HANDLE_VALUE;
            read_pending = false;
            write_pending = false;
            line_buf.clear();
            active_write.clear();
            active_write_off = 0;
        };

        const auto acceptClient = [&] {
            dropClient();
            client_pipe = listen_pipe;
            listen_pipe = INVALID_HANDLE_VALUE;
            conn_pending = false;
            {
                std::lock_guard lock(mutex);
                outgoing.clear();
            }
        };

        const auto ensureListener = [&] {
            while (!stop.load() && listen_pipe == INVALID_HANDLE_VALUE) {
                listen_pipe = createPipe(address, false);
                if (listen_pipe == INVALID_HANDLE_VALUE) break;
                const auto state = startConnect(listen_pipe, conn_ov, conn_ev);
                if (state == ConnectState::connected) {
                    acceptClient();
                } else if (state == ConnectState::pending) {
                    conn_pending = true;
                    break;
                } else {
                    CloseHandle(listen_pipe);
                    listen_pipe = INVALID_HANDLE_VALUE;
                    break;
                }
            }
        };

        if (listen_pipe != INVALID_HANDLE_VALUE) {
            const auto state = startConnect(listen_pipe, conn_ov, conn_ev);
            if (state == ConnectState::connected) {
                acceptClient();
                ensureListener();
            } else if (state == ConnectState::pending) {
                conn_pending = true;
            } else {
                CloseHandle(listen_pipe);
                listen_pipe = INVALID_HANDLE_VALUE;
            }
        }

        const auto handleBytes = [&](DWORD got) {
            if (got == 0) { dropClient(); return; }
            if (line_buf.size() + got > max_line_bytes) {
                line_buf.clear();
                return;
            }
            line_buf.append(read_buf.data(), got);
            for (;;) {
                const auto nl = line_buf.find('\n');
                if (nl == std::string::npos) break;
                size_t len = nl;
                if (len > 0 && line_buf[len - 1] == '\r') --len;
                if (len > 0 && on_line) on_line(std::string_view(line_buf.data(), len));
                line_buf.erase(0, nl + 1);
            }
        };

        const auto armRead = [&] {
            while (!stop.load() && client_pipe != INVALID_HANDLE_VALUE && !read_pending) {
                ResetEvent(read_ev);
                read_ov = {};
                read_ov.hEvent = read_ev;
                DWORD got = 0;
                if (ReadFile(client_pipe, read_buf.data(), static_cast<DWORD>(read_buf.size()), &got, &read_ov)) {
                    handleBytes(got);
                } else {
                    const DWORD err = GetLastError();
                    if (err == ERROR_IO_PENDING) read_pending = true;
                    else dropClient();
                }
            }
        };

        const auto armWrite = [&] {
            while (!stop.load() && client_pipe != INVALID_HANDLE_VALUE && !write_pending) {
                if (active_write.empty()) {
                    std::lock_guard lock(mutex);
                    if (outgoing.empty()) { ResetEvent(write_event); return; }
                    active_write = std::move(outgoing.front());
                    outgoing.pop_front();
                    active_write_off = 0;
                    if (outgoing.empty()) ResetEvent(write_event);
                }
                ResetEvent(write_ev);
                write_ov = {};
                write_ov.hEvent = write_ev;
                DWORD written = 0;
                const auto* ptr = active_write.data() + active_write_off;
                const DWORD remain = static_cast<DWORD>(active_write.size() - active_write_off);
                if (WriteFile(client_pipe, ptr, remain, &written, &write_ov)) {
                    active_write_off += written;
                    if (active_write_off >= active_write.size()) {
                        active_write.clear();
                        active_write_off = 0;
                    }
                } else {
                    const DWORD err = GetLastError();
                    if (err == ERROR_IO_PENDING) write_pending = true;
                    else dropClient();
                }
            }
        };

        while (!stop.load()) {
            ensureListener();
            armRead();
            armWrite();

            HANDLE handles[5];
            int kind[5]; // 0=stop, 1=connect, 2=read, 3=write_done, 4=write_queued
            DWORD count = 0;
            handles[count] = stop_event; kind[count++] = 0;
            if (conn_pending) { handles[count] = conn_ev; kind[count++] = 1; }
            if (read_pending) { handles[count] = read_ev; kind[count++] = 2; }
            if (write_pending) { handles[count] = write_ev; kind[count++] = 3; }
            else if (client_pipe != INVALID_HANDLE_VALUE) { handles[count] = write_event; kind[count++] = 4; }

            const DWORD waited = WaitForMultipleObjects(count, handles, FALSE, 250);
            if (stop.load()) break;
            if (waited < WAIT_OBJECT_0 || waited >= WAIT_OBJECT_0 + count) continue;
            const int which = kind[waited - WAIT_OBJECT_0];
            if (which == 0) break;

            if (which == 1) {
                DWORD dummy = 0;
                const bool ok = GetOverlappedResult(listen_pipe, &conn_ov, &dummy, FALSE) != FALSE;
                conn_pending = false;
                if (ok) {
                    acceptClient();
                    ensureListener();
                } else {
                    CloseHandle(listen_pipe);
                    listen_pipe = INVALID_HANDLE_VALUE;
                }
            } else if (which == 2) {
                DWORD got = 0;
                const bool ok = GetOverlappedResult(client_pipe, &read_ov, &got, FALSE) != FALSE;
                read_pending = false;
                if (!ok) dropClient();
                else handleBytes(got);
            } else if (which == 3) {
                DWORD written = 0;
                const bool ok = GetOverlappedResult(client_pipe, &write_ov, &written, FALSE) != FALSE;
                write_pending = false;
                if (!ok) {
                    dropClient();
                } else {
                    active_write_off += written;
                    if (active_write_off >= active_write.size()) {
                        active_write.clear();
                        active_write_off = 0;
                    }
                }
            }
        }

        dropClient();
        if (listen_pipe != INVALID_HANDLE_VALUE) {
            CancelIoEx(listen_pipe, nullptr);
            CloseHandle(listen_pipe);
        }
        if (conn_ev) CloseHandle(conn_ev);
        if (read_ev) CloseHandle(read_ev);
        if (write_ev) CloseHandle(write_ev);
        running.store(false);
    }
};

Server::Server() : impl_(std::make_unique<Impl>()) {}
Server::~Server() { stop(); }

bool Server::start(std::string_view session_id, OnLine on_line) {
    stop();
    if (session_id.empty()) return false;
    impl_->address = L"\\\\.\\pipe\\launchme-rl-" + text_encoding::wideLenient(session_id);
    impl_->on_line = std::move(on_line);
    impl_->stop.store(false);
    impl_->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    impl_->write_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!impl_->stop_event || !impl_->write_event) {
        impl_->closeEvents();
        return false;
    }
    HANDLE first = createPipe(impl_->address, true);
    if (first == INVALID_HANDLE_VALUE) {
        impl_->closeEvents();
        impl_->address.clear();
        return false;
    }
    impl_->running.store(true);
    impl_->thread = std::thread([impl = impl_.get(), first] { impl->run(first); });
    return true;
}

void Server::stop() {
    if (!impl_) return;
    impl_->stop.store(true);
    if (impl_->stop_event) SetEvent(impl_->stop_event);
    if (impl_->thread.joinable()) impl_->thread.join();
    impl_->closeEvents();
    impl_->running.store(false);
    {
        std::lock_guard lock(impl_->mutex);
        impl_->outgoing.clear();
    }
}

void Server::send(std::string line) {
    if (!impl_ || !impl_->running.load() || line.empty()) return;
    if (line.back() != '\n') line.push_back('\n');
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->outgoing.size() < 256) impl_->outgoing.push_back(std::move(line));
    }
    if (impl_->write_event) SetEvent(impl_->write_event);
}

const std::wstring& Server::address() const { return impl_->address; }
bool Server::running() const { return impl_->running.load(); }
} // namespace recomp_channel
