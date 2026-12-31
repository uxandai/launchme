#include "recomp_channel.hpp"
#include "text_encoding.hpp"

#include <atomic>
#include <cerrno>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <filesystem>
#include <mutex>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace recomp_channel {
namespace {
void setNonBlocking(int fd) {
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}
} // namespace

struct Server::Impl {
    std::wstring address;
    std::string socket_path;
    OnLine on_line;
    std::atomic_bool running{false};
    std::atomic_bool stop{false};
    int listen_fd = -1;
    int wake_fd[2]{-1, -1};
    std::mutex mutex;
    std::deque<std::string> outgoing;
    std::thread thread;

    void wake() {
        if (wake_fd[1] >= 0) {
            const char b = 1;
            const auto ignored = ::write(wake_fd[1], &b, 1);
            (void)ignored;
        }
    }

    void closeWake() {
        for (int& fd : wake_fd) if (fd >= 0) { ::close(fd); fd = -1; }
    }

    void run() {
        int client_fd = -1;
        std::string line_buf;
        std::string active_write;
        size_t active_write_off = 0;
        char read_buf[8192];

        const auto dropClient = [&] {
            if (client_fd >= 0) { ::close(client_fd); client_fd = -1; }
            line_buf.clear();
            active_write.clear();
            active_write_off = 0;
        };

        while (!stop.load()) {
            bool want_write = !active_write.empty();
            if (!want_write && client_fd >= 0) {
                std::lock_guard lock(mutex);
                want_write = !outgoing.empty();
            }

            pollfd fds[3]{};
            nfds_t nfds = 0;
            fds[nfds++] = {wake_fd[0], POLLIN, 0};
            fds[nfds++] = {listen_fd, POLLIN, 0};
            if (client_fd >= 0) fds[nfds++] = {client_fd, static_cast<short>(POLLIN | (want_write ? POLLOUT : 0)), 0};

            const int rc = ::poll(fds, nfds, 250);
            if (stop.load()) break;
            if (rc <= 0) continue;

            if (fds[0].revents & POLLIN) {
                char drain[64];
                while (::read(wake_fd[0], drain, sizeof(drain)) > 0) {}
            }
            if (fds[1].revents & POLLIN) {
                const int accepted = ::accept(listen_fd, nullptr, nullptr);
                if (accepted >= 0) {
                    setNonBlocking(accepted);
                    dropClient();
                    client_fd = accepted;
                    std::lock_guard lock(mutex);
                    outgoing.clear();
                }
            }
            if (nfds == 3 && client_fd >= 0) {
                if (fds[2].revents & POLLIN) {
                    for (;;) {
                        const ssize_t got = ::read(client_fd, read_buf, sizeof(read_buf));
                        if (got > 0) {
                            if (line_buf.size() + static_cast<size_t>(got) > max_line_bytes) {
                                line_buf.clear();
                            } else {
                                line_buf.append(read_buf, static_cast<size_t>(got));
                                for (;;) {
                                    const auto nl = line_buf.find('\n');
                                    if (nl == std::string::npos) break;
                                    size_t len = nl;
                                    if (len > 0 && line_buf[len - 1] == '\r') --len;
                                    if (len > 0 && on_line) on_line(std::string_view(line_buf.data(), len));
                                    line_buf.erase(0, nl + 1);
                                }
                            }
                        } else if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                            dropClient();
                            break;
                        } else {
                            break;
                        }
                    }
                }
                if (client_fd >= 0 && (fds[2].revents & POLLOUT)) {
                    for (;;) {
                        if (active_write.empty()) {
                            std::lock_guard lock(mutex);
                            if (outgoing.empty()) break;
                            active_write = std::move(outgoing.front());
                            outgoing.pop_front();
                            active_write_off = 0;
                        }
                        const ssize_t put = ::send(client_fd, active_write.data() + active_write_off,
                                                   active_write.size() - active_write_off,
#ifdef MSG_NOSIGNAL
                                                   MSG_NOSIGNAL
#else
                                                   0
#endif
                        );
                        if (put > 0) {
                            active_write_off += static_cast<size_t>(put);
                            if (active_write_off >= active_write.size()) {
                                active_write.clear();
                                active_write_off = 0;
                            }
                        } else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                            break;
                        } else {
                            dropClient();
                            break;
                        }
                    }
                }
                if (client_fd >= 0 && (fds[2].revents & (POLLERR | POLLHUP | POLLNVAL))) dropClient();
            }
        }

        dropClient();
        if (listen_fd >= 0) { ::close(listen_fd); listen_fd = -1; }
        if (!socket_path.empty()) ::unlink(socket_path.c_str());
        running.store(false);
    }
};

Server::Server() : impl_(std::make_unique<Impl>()) {}
Server::~Server() { stop(); }

bool Server::start(std::string_view session_id, OnLine on_line) {
    stop();
    if (session_id.empty()) return false;
    std::error_code ec;
    auto base = std::filesystem::temp_directory_path(ec);
    if (ec || base.empty()) base = "/tmp";
    const std::string path = (base / ("launchme-rl-" + std::to_string(getpid()) + "-" + std::string(session_id) + ".sock")).string();
    sockaddr_un addr{};
    if (path.size() >= sizeof(addr.sun_path)) return false;

    if (::pipe(impl_->wake_fd) != 0) return false;
    setNonBlocking(impl_->wake_fd[0]);
    setNonBlocking(impl_->wake_fd[1]);

    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) { impl_->closeWake(); return false; }
    setNonBlocking(fd);
    ::unlink(path.c_str());
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(fd, 4) != 0) {
        ::close(fd);
        ::unlink(path.c_str());
        impl_->closeWake();
        return false;
    }
    ::chmod(path.c_str(), 0600);

    impl_->listen_fd = fd;
    impl_->socket_path = path;
    impl_->address = text_encoding::wideLenient(path);
    impl_->on_line = std::move(on_line);
    impl_->stop.store(false);
    impl_->running.store(true);
    impl_->thread = std::thread([impl = impl_.get()] { impl->run(); });
    return true;
}

void Server::stop() {
    if (!impl_) return;
    impl_->stop.store(true);
    impl_->wake();
    if (impl_->thread.joinable()) impl_->thread.join();
    if (impl_->listen_fd >= 0) { ::close(impl_->listen_fd); impl_->listen_fd = -1; }
    if (!impl_->socket_path.empty()) { ::unlink(impl_->socket_path.c_str()); impl_->socket_path.clear(); }
    impl_->closeWake();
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
    impl_->wake();
}

const std::wstring& Server::address() const { return impl_->address; }
bool Server::running() const { return impl_->running.load(); }
} // namespace recomp_channel
