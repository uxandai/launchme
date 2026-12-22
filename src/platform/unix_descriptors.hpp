#pragma once
// Linux and macOS: descriptors that close in started programs. Linux makes them so in one call; macOS has no
// such calls (pipe2, accept4, SOCK_CLOEXEC, MSG_NOSIGNAL), so they are marked right after.
#ifndef _WIN32
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include <optional>

namespace unix_descriptors {
#ifdef MSG_NOSIGNAL
inline constexpr int no_signal = MSG_NOSIGNAL; // send(): a peer that hung up is an error, no SIGPIPE.
#else
inline constexpr int no_signal = 0; // macOS: SO_NOSIGPIPE on the socket, below.
#endif

#ifdef __APPLE__
inline int prepared(int fd, bool socket, bool nonblocking = false) {
    if (fd < 0) return fd;
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    if (nonblocking) ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    const int on = 1;
    if (socket) ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
    return fd;
}
inline bool pipe(int (&ends)[2]) {
    if (::pipe(ends) != 0) return false;
    for (const int end : ends) prepared(end, false);
    return true;
}
inline int socket(int domain, int type, int protocol, bool nonblocking = false) { return prepared(::socket(domain, type, protocol), true, nonblocking); }
inline int accept(int listener) { return prepared(::accept(listener, nullptr, nullptr), true); }
inline bool socketPair(int (&ends)[2]) {
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, ends) != 0) return false;
    for (const int end : ends) prepared(end, true);
    return true;
}
#else
inline bool pipe(int (&ends)[2]) { return ::pipe2(ends, O_CLOEXEC) == 0; }
inline int socket(int domain, int type, int protocol, bool nonblocking = false) {
    return ::socket(domain, type | SOCK_CLOEXEC | (nonblocking ? SOCK_NONBLOCK : 0), protocol);
}
inline int accept(int listener) { return ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC); }
inline bool socketPair(int (&ends)[2]) { return ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) == 0; }
#endif

// The process at the other end of a connected AF_UNIX socket.
struct Peer { uid_t user = 0; pid_t process = 0; };
inline std::optional<Peer> peer(int fd) {
#ifdef __APPLE__
    Peer result;
    gid_t group = 0;
    socklen_t size = sizeof(result.process);
    if (::getpeereid(fd, &result.user, &group) != 0 || ::getsockopt(fd, SOL_LOCAL, LOCAL_PEERPID, &result.process, &size) != 0) return {};
    return result;
#else
    ucred found{};
    socklen_t size = sizeof(found);
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &found, &size) != 0) return {};
    return Peer{found.uid, found.pid};
#endif
}

// A started program gets 0-2 and nothing else of the launcher's. Call after the actions for 0-2 are added, with
// the flags later given to posix_spawnattr_setflags. `kept`: which of 0-2 no action sets (they stay as they are).
inline int closeOthers(posix_spawn_file_actions_t& actions, [[maybe_unused]] short& flags, [[maybe_unused]] std::initializer_list<int> kept = {}) {
#ifdef __APPLE__
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
    for (const int fd : kept) if (const int error = posix_spawn_file_actions_addinherit_np(&actions, fd)) return error;
    return 0;
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 34)
    return posix_spawn_file_actions_addclosefrom_np(&actions, 3);
#else
    (void)actions;
    return 0;
#endif
}
}
#endif
