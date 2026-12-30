#include "lan_transfer.hpp"
#include "lan_transfer_crypto.hpp"
#include "remote_server.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/password_crypto.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <WinSock2.h>
#include <WS2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace lan_transfer {
namespace {
using Clock = std::chrono::steady_clock;

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket invalid_socket = INVALID_SOCKET;
void closeSocket(Socket s) { if (s != invalid_socket) closesocket(s); }
int pollSockets(WSAPOLLFD* fds, unsigned long count, int timeout_ms) { return WSAPoll(fds, count, timeout_ms); }
constexpr int send_flags = 0;
bool wouldBlock() {
    const int e = WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS;
}
struct SocketScope {
    bool ok = false;
    SocketScope() { WSADATA data{}; ok = WSAStartup(MAKEWORD(2, 2), &data) == 0; }
    ~SocketScope() { if (ok) WSACleanup(); }
};
#else
using Socket = int;
constexpr Socket invalid_socket = -1;
void closeSocket(Socket s) { if (s != invalid_socket) ::close(s); }
using WSAPOLLFD = pollfd;
int pollSockets(pollfd* fds, nfds_t count, int timeout_ms) { return ::poll(fds, count, timeout_ms); }
#ifdef MSG_NOSIGNAL
constexpr int send_flags = MSG_NOSIGNAL;
#else
constexpr int send_flags = 0;
#endif
bool wouldBlock() { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS; }
struct SocketScope { bool ok = true; };
#endif

struct OwnedSocket {
    Socket fd = invalid_socket;
    OwnedSocket() = default;
    explicit OwnedSocket(Socket s) : fd(s) {}
    ~OwnedSocket() { reset(); }
    OwnedSocket(const OwnedSocket&) = delete;
    OwnedSocket& operator=(const OwnedSocket&) = delete;
    OwnedSocket(OwnedSocket&& other) noexcept : fd(other.fd) { other.fd = invalid_socket; }
    OwnedSocket& operator=(OwnedSocket&& other) noexcept {
        if (this != &other) { reset(); fd = other.fd; other.fd = invalid_socket; }
        return *this;
    }
    void reset() { if (fd != invalid_socket) { closeSocket(fd); fd = invalid_socket; } }
    explicit operator bool() const { return fd != invalid_socket; }
};

void setNonBlocking(Socket s, bool enable) {
#ifdef _WIN32
    u_long mode = enable ? 1u : 0u;
    ioctlsocket(s, FIONBIO, &mode);
#else
    const int flags = fcntl(s, F_GETFL, 0);
    if (flags >= 0) fcntl(s, F_SETFL, enable ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK));
#endif
}

// Protocol constants ("LMLAN1").
constexpr char proto_magic[6] = {'L', 'M', 'L', 'A', 'N', '1'};
constexpr size_t max_frame_payload = 128 * 1024;
constexpr size_t zip_chunk_size = 64 * 1024;
constexpr int io_timeout_ms = 15000;

enum FrameType : uint8_t {
    frame_hello = 0x01,
    frame_challenge = 0x02,
    frame_auth = 0x03,
    frame_accept = 0x04,
    frame_reject = 0x05,
    frame_encrypted = 0x20,
};

enum InnerType : uint8_t {
    inner_preparing = 0x10,
    inner_meta = 0x11,
    inner_chunk = 0x12,
    inner_finish = 0x13,
    inner_done = 0x14,
    inner_abort = 0x15,
};

enum RejectReason : uint8_t {
    reject_bad_pin = 1,
    reject_locked = 2,
    reject_expired = 3,
    reject_not_lan = 4,
    reject_protocol = 5,
};

void putU16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}
void putU32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFFu));
}
void putU64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFFu));
}
uint16_t getU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8)); }
uint32_t getU32(const uint8_t* p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(p[i]) << (8 * i);
    return v;
}
uint64_t getU64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(p[i]) << (8 * i);
    return v;
}

bool cancelled(const std::function<bool()>& fn) { return fn && fn(); }

bool sendExact(Socket s, const uint8_t* data, size_t len, int timeout_ms, const std::function<bool()>& cancel) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    size_t sent = 0;
    while (sent < len) {
        if (cancelled(cancel)) return false;
        const auto now = Clock::now();
        if (now >= deadline) return false;
        const int wait = static_cast<int>(std::min<int64_t>(100, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()));
        WSAPOLLFD pfd{};
        pfd.fd = s;
        pfd.events = POLLOUT;
        const int ready = pollSockets(&pfd, 1, std::max(1, wait));
        if (ready < 0) {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            return false;
        }
        if (ready == 0) continue;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return false;
        const int n = static_cast<int>(::send(s, reinterpret_cast<const char*>(data + sent), static_cast<int>(len - sent), send_flags));
        if (n > 0) sent += static_cast<size_t>(n);
        else if (n == 0 || !wouldBlock()) return false;
    }
    return true;
}

bool recvExact(Socket s, uint8_t* data, size_t len, int timeout_ms, const std::function<bool()>& cancel) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    size_t got = 0;
    while (got < len) {
        if (cancelled(cancel)) return false;
        const auto now = Clock::now();
        if (now >= deadline) return false;
        const int wait = static_cast<int>(std::min<int64_t>(100, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()));
        WSAPOLLFD pfd{};
        pfd.fd = s;
        pfd.events = POLLIN;
        const int ready = pollSockets(&pfd, 1, std::max(1, wait));
        if (ready < 0) {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            return false;
        }
        if (ready == 0) continue;
        const int n = static_cast<int>(::recv(s, reinterpret_cast<char*>(data + got), static_cast<int>(len - got), 0));
        if (n > 0) got += static_cast<size_t>(n);
        else if (n == 0) return false;
        else if (!wouldBlock()) return false;
    }
    return true;
}

bool sendFrame(Socket s, uint8_t type, std::span<const uint8_t> payload, int timeout_ms, const std::function<bool()>& cancel) {
    if (payload.size() > max_frame_payload) return false;
    uint8_t head[5]{};
    head[0] = type;
    const auto len = static_cast<uint32_t>(payload.size());
    for (int i = 0; i < 4; ++i) head[1 + i] = static_cast<uint8_t>((len >> (8 * i)) & 0xFFu);
    if (!sendExact(s, head, sizeof(head), timeout_ms, cancel)) return false;
    return payload.empty() || sendExact(s, payload.data(), payload.size(), timeout_ms, cancel);
}

bool recvFrame(Socket s, uint8_t& type, std::vector<uint8_t>& payload, int timeout_ms, const std::function<bool()>& cancel) {
    uint8_t head[5]{};
    if (!recvExact(s, head, sizeof(head), timeout_ms, cancel)) return false;
    type = head[0];
    const uint32_t len = getU32(head + 1);
    if (len > max_frame_payload) return false;
    payload.resize(len);
    return len == 0 || recvExact(s, payload.data(), len, timeout_ms, cancel);
}

bool sendEncrypted(Socket s, const crypto::SessionKeys& keys, uint8_t direction, uint64_t& counter,
                   uint8_t inner_type, std::span<const uint8_t> body, int timeout_ms, const std::function<bool()>& cancel) {
    std::string plain;
    plain.resize(1 + body.size());
    plain[0] = static_cast<char>(inner_type);
    if (!body.empty()) std::memcpy(plain.data() + 1, body.data(), body.size());
    const auto nonce = crypto::chunkNonce(direction, counter++);
    const auto cipher = password_crypto::aesGcmEncrypt(keys.enc_key.data(), nonce.data(), plain);
    if (!cipher) return false;
    return sendFrame(s, frame_encrypted,
                     std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(cipher->data()), cipher->size()),
                     timeout_ms, cancel);
}

bool recvEncrypted(Socket s, const crypto::SessionKeys& keys, uint8_t direction, uint64_t& counter,
                   uint8_t& inner_type, std::vector<uint8_t>& body, int timeout_ms, const std::function<bool()>& cancel) {
    uint8_t frame_type = 0;
    std::vector<uint8_t> cipher;
    if (!recvFrame(s, frame_type, cipher, timeout_ms, cancel) || frame_type != frame_encrypted) return false;
    const auto nonce = crypto::chunkNonce(direction, counter++);
    const auto plain = password_crypto::aesGcmDecrypt(keys.enc_key.data(), nonce.data(),
                                                      std::string_view(reinterpret_cast<const char*>(cipher.data()), cipher.size()));
    if (!plain || plain->empty()) return false;
    inner_type = static_cast<uint8_t>((*plain)[0]);
    body.assign(reinterpret_cast<const uint8_t*>(plain->data() + 1),
                reinterpret_cast<const uint8_t*>(plain->data() + plain->size()));
    return true;
}

std::string trimAscii(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.remove_suffix(1);
    return std::string(s);
}

std::string clampName(std::string_view name) {
    std::string out = trimAscii(name);
    if (out.size() > 120) out.resize(120);
    return out;
}

bool isValidPin(std::string_view pin) {
    if (pin.size() != 6) return false;
    for (char c : pin) if (c < '0' || c > '9') return false;
    return true;
}

void removeQuiet(const std::filesystem::path& path) {
    if (path.empty()) return;
    std::error_code ec;
    std::filesystem::remove(path, ec);
}
} // namespace

bool isPrivateLanIpv4(uint32_t ip, bool allow_loopback) {
    if ((ip & 0xFFFF0000u) == 0xC0A80000u) return true; // 192.168.0.0/16
    if ((ip & 0xFF000000u) == 0x0A000000u) return true; // 10.0.0.0/8
    if ((ip & 0xFFF00000u) == 0xAC100000u) return true; // 172.16.0.0/12
    if (allow_loopback && (ip & 0xFF000000u) == 0x7F000000u) return true; // 127.0.0.0/8 (tests only)
    return false;
}

std::optional<Endpoint> parseLanEndpoint(std::string_view text, uint16_t fallback_port, bool allow_loopback) {
    std::string trimmed = trimAscii(text);
    if (trimmed.empty()) return std::nullopt;
    std::string host = trimmed;
    uint16_t port = fallback_port;
    if (const auto colon = trimmed.rfind(':'); colon != std::string::npos) {
        host = trimmed.substr(0, colon);
        const std::string port_text = trimmed.substr(colon + 1);
        if (port_text.empty() || port_text.size() > 5) return std::nullopt;
        uint32_t parsed = 0;
        for (char c : port_text) {
            if (c < '0' || c > '9') return std::nullopt;
            parsed = parsed * 10u + static_cast<uint32_t>(c - '0');
        }
        if (parsed == 0 || parsed > 65535u) return std::nullopt;
        port = static_cast<uint16_t>(parsed);
    }
    in_addr addr{};
    if (inet_pton(AF_INET, host.c_str(), &addr) != 1) return std::nullopt;
    const uint32_t ipv4 = ntohl(addr.s_addr);
    if (!isPrivateLanIpv4(ipv4, allow_loopback)) return std::nullopt;
    char normalized[INET_ADDRSTRLEN]{};
    if (!inet_ntop(AF_INET, &addr, normalized, sizeof(normalized))) return std::nullopt;
    return Endpoint{normalized, ipv4, port};
}

std::vector<std::wstring> localLanAddresses() {
    std::vector<std::wstring> out;
    for (const auto& entry : remote::addresses()) {
        if (entry.kind != remote::Address::Kind::local) continue;
        if (std::find(out.begin(), out.end(), entry.ip) == out.end()) out.push_back(entry.ip);
    }
    // Prefer 192.168.* first since home routers / Wi-Fi / Steam Deck usually live there.
    std::stable_sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) {
        const bool a192 = a.starts_with(L"192.168.");
        const bool b192 = b.starts_with(L"192.168.");
        if (a192 != b192) return a192;
        const bool a10 = a.starts_with(L"10.");
        const bool b10 = b.starts_with(L"10.");
        if (a10 != b10) return a10;
        return false;
    });
    return out;
}

std::string localDeviceName() {
    char host[128]{};
    std::string name = gethostname(host, sizeof(host) - 1) == 0 ? std::string(host) : std::string("Launchme");
    if (const auto dot = name.find('.'); dot != std::string::npos && dot > 0) name.resize(dot);
#ifdef _WIN32
    name += " (Windows)";
#elif defined(__APPLE__)
    name += " (macOS)";
#else
    name += " (Linux)";
#endif
    return clampName(name);
}

ReceiveResult receive(const ReceiveRequest& input) {
    ReceiveResult result;
    SocketScope sockets;
    if (!sockets.ok) { result.error = tr(L"Nie udało się uruchomić gniazda sieciowego."); return result; }
    if (input.output_zip.empty()) { result.error = tr(L"Brak ścieżki docelowej pliku."); return result; }

    auto pin = crypto::randomPin();
    if (!pin) { result.error = tr(L"Nie udało się wygenerować kodu PIN."); return result; }

    OwnedSocket listener(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!listener) { result.error = tr(L"Nie udało się utworzyć gniazda sieciowego."); return result; }
    const int reuse = 1;
    setsockopt(listener.fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    setNonBlocking(listener.fd, true);

    sockaddr_in bind_addr{};
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_port = htons(input.port);
    bind_addr.sin_addr.s_addr = input.loopback_only ? htonl(INADDR_LOOPBACK) : htonl(INADDR_ANY);
    if (::bind(listener.fd, reinterpret_cast<const sockaddr*>(&bind_addr), sizeof(bind_addr)) != 0 ||
        ::listen(listener.fd, 4) != 0) {
        result.error = tr(L"Nie udało się otworzyć portu sieci lokalnej. Może być już używany.");
        return result;
    }
    sockaddr_in bound{};
#ifdef _WIN32
    int bound_len = sizeof(bound);
#else
    socklen_t bound_len = sizeof(bound);
#endif
    if (getsockname(listener.fd, reinterpret_cast<sockaddr*>(&bound), &bound_len) != 0) {
        result.error = tr(L"Nie udało się odczytać portu nasłuchu.");
        return result;
    }
    const uint16_t bound_port = ntohs(bound.sin_port);
    const auto ips = input.loopback_only ? std::vector<std::wstring>{L"127.0.0.1"} : localLanAddresses();
    const std::wstring main_ip = ips.empty() ? std::wstring(L"127.0.0.1") : ips.front();
    std::vector<std::wstring> extra_ips;
    if (ips.size() > 1) extra_ips.assign(ips.begin() + 1, ips.end());

    const int timeout_sec = std::max(1, input.timeout_seconds);
    const auto deadline = Clock::now() + std::chrono::seconds(timeout_sec);
    const std::string receiver_name = clampName(input.device_name.empty() ? localDeviceName() : input.device_name);

    int attempts_left = max_pin_attempts;
    int last_reported_sec = -1;
    const auto reportListening = [&](bool force) {
        if (!input.on_progress) return;
        const auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        const int sec = std::max(0, static_cast<int>((rem_ms + 999) / 1000));
        if (!force && sec == last_reported_sec) return;
        last_reported_sec = sec;
        ReceiveProgress p;
        p.phase = ReceiveProgress::Phase::listening;
        p.ip = main_ip;
        p.extra_ips = extra_ips;
        p.port = bound_port;
        p.pin = text_encoding::wideLenient(*pin);
        p.seconds_left = sec;
        p.attempts_left = attempts_left;
        input.on_progress(p);
    };
    reportListening(true);

    // Wait for a valid authenticated sender within the 60s pairing window and 3-attempt limit.
    OwnedSocket peer_sock;
    std::optional<crypto::SessionKeys> session_keys;
    std::wstring peer_name;

    while (!session_keys) {
        if (cancelled(input.cancel)) {
            result.cancelled = true;
            crypto::wipe(*pin);
            return result;
        }
        if (Clock::now() >= deadline) {
            result.expired = true;
            result.error = tr(L"Czas oczekiwania na PIN minął (60 s). Spróbuj ponownie.");
            crypto::wipe(*pin);
            return result;
        }
        reportListening(false);

        WSAPOLLFD pfd{};
        pfd.fd = listener.fd;
        pfd.events = POLLIN;
        const int ready = pollSockets(&pfd, 1, 100);
        if (ready <= 0) continue;

        sockaddr_in peer_addr{};
#ifdef _WIN32
        int peer_len = sizeof(peer_addr);
#else
        socklen_t peer_len = sizeof(peer_addr);
#endif
        OwnedSocket client(::accept(listener.fd, reinterpret_cast<sockaddr*>(&peer_addr), &peer_len));
        if (!client) continue;
        setNonBlocking(client.fd, true);
        const int nodelay = 1;
        setsockopt(client.fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));

        // Enforce private LAN IPv4 on the accepted socket.
        const uint32_t peer_ip = ntohl(peer_addr.sin_addr.s_addr);
        if (!isPrivateLanIpv4(peer_ip, input.loopback_only)) {
            const uint8_t rej[2] = {reject_not_lan, 0};
            sendFrame(client.fd, frame_reject, rej, 2000, input.cancel);
            continue;
        }

        // 1. Read HELLO.
        uint8_t type = 0;
        std::vector<uint8_t> payload;
        if (!recvFrame(client.fd, type, payload, 5000, input.cancel) || type != frame_hello ||
            payload.size() < sizeof(proto_magic) + crypto::pubkey_size + crypto::nonce_size + 2 ||
            std::memcmp(payload.data(), proto_magic, sizeof(proto_magic)) != 0) {
            const uint8_t rej[2] = {reject_protocol, static_cast<uint8_t>(attempts_left)};
            sendFrame(client.fd, frame_reject, rej, 2000, input.cancel);
            continue;
        }
        std::array<uint8_t, crypto::pubkey_size> client_pub{};
        std::array<uint8_t, crypto::nonce_size> client_nonce{};
        size_t off = sizeof(proto_magic);
        std::memcpy(client_pub.data(), payload.data() + off, crypto::pubkey_size); off += crypto::pubkey_size;
        std::memcpy(client_nonce.data(), payload.data() + off, crypto::nonce_size); off += crypto::nonce_size;
        const uint16_t name_len = getU16(payload.data() + off); off += 2;
        if (off + name_len != payload.size() || name_len > 128) continue;
        const std::string sender_utf8(reinterpret_cast<const char*>(payload.data() + off), name_len);

        // 2. Generate ephemeral server P-256 key pair + nonce and compute shared secret.
        auto server_kp = crypto::generateKeyPair();
        std::array<uint8_t, crypto::nonce_size> server_nonce{};
        if (!server_kp || !crypto::randomBytes(server_nonce)) {
            result.error = tr(L"Błąd szyfrowania po stronie odbiorcy.");
            crypto::wipe(*pin);
            return result;
        }
        auto shared = crypto::sharedSecret(*server_kp, client_pub);
        if (!shared) {
            const uint8_t rej[2] = {reject_protocol, static_cast<uint8_t>(attempts_left)};
            sendFrame(client.fd, frame_reject, rej, 2000, input.cancel);
            continue;
        }
        auto keys = crypto::deriveSessionKeys(*shared, client_nonce, server_nonce, *pin);
        crypto::wipe(shared->data(), shared->size());
        if (!keys) continue;

        // 3. Send CHALLENGE.
        std::vector<uint8_t> challenge;
        challenge.reserve(crypto::pubkey_size + crypto::nonce_size + 2 + receiver_name.size());
        challenge.insert(challenge.end(), server_kp->pub.begin(), server_kp->pub.end());
        challenge.insert(challenge.end(), server_nonce.begin(), server_nonce.end());
        putU16(challenge, static_cast<uint16_t>(receiver_name.size()));
        challenge.insert(challenge.end(), reinterpret_cast<const uint8_t*>(receiver_name.data()),
                         reinterpret_cast<const uint8_t*>(receiver_name.data() + receiver_name.size()));
        if (!sendFrame(client.fd, frame_challenge, challenge, 5000, input.cancel)) continue;

        // 4. Read AUTH and verify client MAC in constant time.
        if (!recvFrame(client.fd, type, payload, 5000, input.cancel) || type != frame_auth || payload.size() != crypto::mac_size) continue;
        const auto expected_client = crypto::handshakeMac(keys->auth_key, "LMLAN1-CLIENT",
                                                          client_pub, server_kp->pub, client_nonce, server_nonce);
        if (!expected_client || !crypto::constantTimeEqual(*expected_client, payload)) {
            --attempts_left;
            const uint8_t rej[2] = {attempts_left <= 0 ? reject_locked : reject_bad_pin,
                                    static_cast<uint8_t>(std::max(0, attempts_left))};
            sendFrame(client.fd, frame_reject, rej, 2000, input.cancel);
            reportListening(true);
            if (attempts_left <= 0) {
                result.locked = true;
                result.error = tr(L"Przekroczono limit 3 błędnych prób PIN. Sesja została zamknięta.");
                crypto::wipe(*pin);
                return result;
            }
            continue;
        }

        // 5. Mutual auth passed: send ACCEPT and immediately close the listener (one-shot!).
        const auto server_mac = crypto::handshakeMac(keys->auth_key, "LMLAN1-SERVER",
                                                     client_pub, server_kp->pub, client_nonce, server_nonce);
        if (!server_mac || !sendFrame(client.fd, frame_accept, *server_mac, 5000, input.cancel)) continue;

        listener.reset();
        crypto::wipe(*pin);
        peer_sock = std::move(client);
        session_keys = std::move(keys);
        peer_name = text_encoding::wideLenient(sender_utf8.empty() ? "Launchme" : sender_utf8);
    }

    // Receive encrypted stream: PREPARING heartbeats -> META -> CHUNK* -> FINISH -> send DONE.
    uint64_t recv_counter = 0;
    uint64_t send_counter = 0;
    uint64_t expected_bytes = 0;
    uint64_t received_bytes = 0;
    bool got_meta = false;

    std::error_code ec;
    std::filesystem::create_directories(input.output_zip.parent_path(), ec);
    removeQuiet(input.output_zip);
    std::ofstream file;

    auto last_report = Clock::now() - std::chrono::seconds(1);
    const auto reportTransfer = [&](ReceiveProgress::Phase phase, uint64_t done, uint64_t total, bool force) {
        if (!input.on_progress) return;
        const auto now = Clock::now();
        if (!force && now - last_report < std::chrono::milliseconds(100)) return;
        last_report = now;
        ReceiveProgress p;
        p.phase = phase;
        p.peer_name = peer_name;
        p.done = done;
        p.total = total;
        input.on_progress(p);
    };
    reportTransfer(ReceiveProgress::Phase::preparing, 0, 0, true);

    while (true) {
        if (cancelled(input.cancel)) {
            sendEncrypted(peer_sock.fd, *session_keys, 2, send_counter, inner_abort, {}, 1000, nullptr);
            file.close();
            removeQuiet(input.output_zip);
            result.cancelled = true;
            return result;
        }
        uint8_t inner_type = 0;
        std::vector<uint8_t> body;
        if (!recvEncrypted(peer_sock.fd, *session_keys, 1, recv_counter, inner_type, body, io_timeout_ms, input.cancel)) {
            file.close();
            removeQuiet(input.output_zip);
            if (cancelled(input.cancel)) { result.cancelled = true; return result; }
            result.error = tr(L"Połączenie zostało przerwane w trakcie przesyłania.");
            return result;
        }
        if (inner_type == inner_abort) {
            file.close();
            removeQuiet(input.output_zip);
            result.cancelled = true;
            result.error = tr(L"Nadawca anulował przesyłanie.");
            return result;
        }
        if (inner_type == inner_preparing && !got_meta) {
            if (body.size() == 16) reportTransfer(ReceiveProgress::Phase::preparing, getU64(body.data()), getU64(body.data() + 8), false);
            continue;
        }
        if (inner_type == inner_meta && !got_meta) {
            if (body.size() != 8) {
                file.close(); removeQuiet(input.output_zip);
                result.error = tr(L"Nieprawidłowy nagłówek przesyłki.");
                return result;
            }
            expected_bytes = getU64(body.data());
            if (expected_bytes == 0 || expected_bytes > max_transfer_bytes) {
                file.close(); removeQuiet(input.output_zip);
                result.error = tr(L"Przesyłka przekracza dopuszczalny rozmiar.");
                return result;
            }
            file.open(input.output_zip, std::ios::binary | std::ios::trunc);
            if (!file) {
                removeQuiet(input.output_zip);
                result.error = tr(L"Nie udało się zapisać pliku tymczasowego.");
                return result;
            }
            got_meta = true;
            reportTransfer(ReceiveProgress::Phase::receiving, 0, expected_bytes, true);
            continue;
        }
        if (inner_type == inner_chunk && got_meta) {
            if (received_bytes + body.size() > expected_bytes) {
                file.close(); removeQuiet(input.output_zip);
                result.error = tr(L"Odebrano więcej danych niż zadeklarowano.");
                return result;
            }
            if (!body.empty()) {
                file.write(reinterpret_cast<const char*>(body.data()), static_cast<std::streamsize>(body.size()));
                if (!file) {
                    file.close(); removeQuiet(input.output_zip);
                    result.error = tr(L"Błąd zapisu na dysk.");
                    return result;
                }
                received_bytes += body.size();
                reportTransfer(ReceiveProgress::Phase::receiving, received_bytes, expected_bytes, false);
            }
            continue;
        }
        if (inner_type == inner_finish && got_meta) {
            file.close();
            if (received_bytes != expected_bytes) {
                removeQuiet(input.output_zip);
                result.error = tr(L"Plik dotarł niekompletny.");
                return result;
            }
            reportTransfer(ReceiveProgress::Phase::receiving, received_bytes, expected_bytes, true);
            break;
        }
        file.close();
        removeQuiet(input.output_zip);
        result.error = tr(L"Nieoczekiwana ramka protokołu.");
        return result;
    }

    // Verify the received ZIP is a valid Launchme backup before acknowledging.
    std::wstring inspect_error;
    auto manifest = profile_transfer::inspect(input.output_zip, inspect_error);
    if (!manifest) {
        removeQuiet(input.output_zip);
        const std::string err_utf8 = text_encoding::utf8Lenient(inspect_error);
        std::vector<uint8_t> done_body(1 + err_utf8.size());
        done_body[0] = 0;
        if (!err_utf8.empty()) std::memcpy(done_body.data() + 1, err_utf8.data(), err_utf8.size());
        sendEncrypted(peer_sock.fd, *session_keys, 2, send_counter, inner_done, done_body, 3000, nullptr);
        result.error = inspect_error.empty() ? tr(L"Odebrany plik nie jest poprawną kopią Launchme.") : inspect_error;
        return result;
    }

    const uint8_t ok_flag = 1;
    sendEncrypted(peer_sock.fd, *session_keys, 2, send_counter, inner_done, std::span<const uint8_t>(&ok_flag, 1), 3000, nullptr);
    result.ok = true;
    result.zip = input.output_zip;
    result.zip_secret = session_keys->zip_secret;
    result.manifest = std::move(manifest);
    result.peer_name = std::move(peer_name);
    result.bytes = received_bytes;
    return result;
}

SendResult send(const SendRequest& input) {
    SendResult result;
    SocketScope sockets;
    if (!sockets.ok) { result.error = tr(L"Nie udało się uruchomić gniazda sieciowego."); return result; }

    const auto endpoint = parseLanEndpoint(input.target, default_port, input.allow_loopback);
    if (!endpoint) {
        result.error = tr(L"Dozwolone są tylko prywatne adresy IP sieci lokalnej (np. 192.168.x.x).");
        return result;
    }
    const std::string pin = trimAscii(input.pin);
    if (!isValidPin(pin)) {
        result.error = tr(L"Kod PIN musi składać się z 6 cyfr.");
        return result;
    }
    if (input.parts.empty()) {
        result.error = tr(L"Wybierz przynajmniej jedną kategorię do wysłania.");
        return result;
    }

    const auto report = [&](SendProgress::Phase phase, const std::wstring& peer, uint64_t done, uint64_t total) {
        if (!input.on_progress) return;
        input.on_progress(SendProgress{phase, peer, done, total});
    };
    report(SendProgress::Phase::connecting, {}, 0, 0);

    OwnedSocket sock(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!sock) { result.error = tr(L"Nie udało się utworzyć gniazda sieciowego."); return result; }
    setNonBlocking(sock.fd, true);
    const int nodelay = 1;
    setsockopt(sock.fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(endpoint->port);
    addr.sin_addr.s_addr = htonl(endpoint->ipv4);
    const int rc = ::connect(sock.fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    if (rc != 0) {
        if (!wouldBlock()) {
            result.error = tr(L"Nie udało się połączyć z podanym adresem IP.");
            return result;
        }
        const auto deadline = Clock::now() + std::chrono::seconds(8);
        bool connected = false;
        while (Clock::now() < deadline) {
            if (cancelled(input.cancel)) { result.cancelled = true; return result; }
            WSAPOLLFD pfd{};
            pfd.fd = sock.fd;
            pfd.events = POLLOUT;
            const int ready = pollSockets(&pfd, 1, 100);
            if (ready > 0) {
                int so_err = 0;
#ifdef _WIN32
                int err_len = sizeof(so_err);
                getsockopt(sock.fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &err_len);
#else
                socklen_t err_len = sizeof(so_err);
                getsockopt(sock.fd, SOL_SOCKET, SO_ERROR, &so_err, &err_len);
#endif
                connected = so_err == 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) == 0;
                break;
            }
            if (ready < 0) break;
        }
        if (!connected) {
            result.error = tr(L"Nie udało się połączyć z drugim komputerem. Sprawdź IP i czy odbieranie jest włączone.");
            return result;
        }
    }

    // 1. Generate ephemeral P-256 keypair + client nonce, send HELLO.
    auto client_kp = crypto::generateKeyPair();
    std::array<uint8_t, crypto::nonce_size> client_nonce{};
    if (!client_kp || !crypto::randomBytes(client_nonce)) {
        result.error = tr(L"Błąd szyfrowania po stronie nadawcy.");
        return result;
    }
    const std::string sender_name = clampName(input.device_name.empty() ? localDeviceName() : input.device_name);
    std::vector<uint8_t> hello;
    hello.reserve(sizeof(proto_magic) + crypto::pubkey_size + crypto::nonce_size + 2 + sender_name.size());
    hello.insert(hello.end(), reinterpret_cast<const uint8_t*>(proto_magic), reinterpret_cast<const uint8_t*>(proto_magic + sizeof(proto_magic)));
    hello.insert(hello.end(), client_kp->pub.begin(), client_kp->pub.end());
    hello.insert(hello.end(), client_nonce.begin(), client_nonce.end());
    putU16(hello, static_cast<uint16_t>(sender_name.size()));
    hello.insert(hello.end(), reinterpret_cast<const uint8_t*>(sender_name.data()),
                 reinterpret_cast<const uint8_t*>(sender_name.data() + sender_name.size()));
    if (!sendFrame(sock.fd, frame_hello, hello, 5000, input.cancel)) {
        if (cancelled(input.cancel)) { result.cancelled = true; return result; }
        result.error = tr(L"Połączenie zostało przerwane przed uwierzytelnieniem.");
        return result;
    }

    // 2. Read CHALLENGE (or early REJECT).
    uint8_t type = 0;
    std::vector<uint8_t> payload;
    if (!recvFrame(sock.fd, type, payload, 5000, input.cancel)) {
        if (cancelled(input.cancel)) { result.cancelled = true; return result; }
        result.error = tr(L"Brak odpowiedzi z drugiego komputera.");
        return result;
    }
    if (type == frame_reject) {
        const uint8_t reason = payload.empty() ? reject_protocol : payload[0];
        result.error = reason == reject_not_lan ? tr(L"Odbiorca odrzucił połączenie spoza sieci lokalnej.")
                                                : tr(L"Odbiorca odrzucił połączenie.");
        return result;
    }
    if (type != frame_challenge || payload.size() < crypto::pubkey_size + crypto::nonce_size + 2) {
        result.error = tr(L"Nieprawidłowa odpowiedź odbiorcy.");
        return result;
    }
    std::array<uint8_t, crypto::pubkey_size> server_pub{};
    std::array<uint8_t, crypto::nonce_size> server_nonce{};
    size_t off = 0;
    std::memcpy(server_pub.data(), payload.data() + off, crypto::pubkey_size); off += crypto::pubkey_size;
    std::memcpy(server_nonce.data(), payload.data() + off, crypto::nonce_size); off += crypto::nonce_size;
    const uint16_t name_len = getU16(payload.data() + off); off += 2;
    if (off + name_len != payload.size() || name_len > 128) {
        result.error = tr(L"Nieprawidłowa odpowiedź odbiorcy.");
        return result;
    }
    const std::wstring receiver_name = text_encoding::wideLenient(
        name_len ? std::string(reinterpret_cast<const char*>(payload.data() + off), name_len) : std::string("Launchme"));

    // 3. Derive keys with PIN and send AUTH.
    auto shared = crypto::sharedSecret(*client_kp, server_pub);
    if (!shared) { result.error = tr(L"Błąd uzgadniania klucza szyfrowania."); return result; }
    auto keys = crypto::deriveSessionKeys(*shared, client_nonce, server_nonce, pin);
    crypto::wipe(shared->data(), shared->size());
    if (!keys) { result.error = tr(L"Błąd szyfrowania sesji."); return result; }

    const auto client_mac = crypto::handshakeMac(keys->auth_key, "LMLAN1-CLIENT",
                                                 client_kp->pub, server_pub, client_nonce, server_nonce);
    if (!client_mac || !sendFrame(sock.fd, frame_auth, *client_mac, 5000, input.cancel)) {
        if (cancelled(input.cancel)) { result.cancelled = true; return result; }
        result.error = tr(L"Połączenie zostało przerwane podczas sprawdzania PIN-u.");
        return result;
    }

    // 4. Read ACCEPT or REJECT and verify server MAC in constant time.
    if (!recvFrame(sock.fd, type, payload, 5000, input.cancel)) {
        if (cancelled(input.cancel)) { result.cancelled = true; return result; }
        result.error = tr(L"Brak potwierdzenia PIN-u od odbiorcy.");
        return result;
    }
    if (type == frame_reject) {
        const uint8_t reason = payload.empty() ? reject_bad_pin : payload[0];
        const uint8_t left = payload.size() >= 2 ? payload[1] : 0;
        if (reason == reject_locked || left == 0)
            result.error = tr(L"Nieprawidłowy PIN. Przekroczono limit 3 prób — uruchom odbieranie ponownie.");
        else
            result.error = tr(L"Nieprawidłowy PIN. Pozostałe próby: ") + std::to_wstring(left);
        return result;
    }
    const auto expected_server = crypto::handshakeMac(keys->auth_key, "LMLAN1-SERVER",
                                                      client_kp->pub, server_pub, client_nonce, server_nonce);
    if (type != frame_accept || payload.size() != crypto::mac_size || !expected_server ||
        !crypto::constantTimeEqual(*expected_server, payload)) {
        result.error = tr(L"Weryfikacja tożsamości odbiorcy nie powiodła się.");
        return result;
    }

    // 5. Mutual authentication succeeded! Export selected parts to a temp folder while heartbeating PREPARING.
    uint64_t send_counter = 0;
    uint64_t recv_counter = 0;
    auto last_beat = Clock::now() - std::chrono::seconds(2);
    auto last_ui = Clock::now() - std::chrono::seconds(1);
    bool heartbeat_failed = false;

    const auto sendPreparing = [&](uint64_t done, uint64_t total, bool force) {
        const auto now = Clock::now();
        if (force || now - last_ui >= std::chrono::milliseconds(100)) {
            last_ui = now;
            report(SendProgress::Phase::exporting, receiver_name, done, total);
        }
        if (force || now - last_beat >= std::chrono::milliseconds(1000)) {
            last_beat = now;
            std::vector<uint8_t> body;
            body.reserve(16);
            putU64(body, done);
            putU64(body, total);
            if (!sendEncrypted(sock.fd, *keys, 1, send_counter, inner_preparing, body, 5000, input.cancel))
                heartbeat_failed = true;
        }
    };
    sendPreparing(0, 0, true);

    std::array<uint8_t, 8> tag_bytes{};
    crypto::randomBytes(tag_bytes);
    std::wstring scratch_name = L"lan-send-";
    for (uint8_t b : tag_bytes) {
        static constexpr wchar_t hex[] = L"0123456789abcdef";
        scratch_name.push_back(hex[b >> 4]);
        scratch_name.push_back(hex[b & 0x0F]);
    }
    const auto scratch_dir = input.config / scratch_name;
    struct ScratchGuard {
        std::filesystem::path dir;
        ~ScratchGuard() { std::error_code ec; std::filesystem::remove_all(dir, ec); }
    } scratch_guard{scratch_dir};
    {
        std::error_code ec;
        std::filesystem::create_directories(scratch_dir, ec);
    }

    profile_transfer::ExportInput exp;
    exp.config = input.config;
    exp.folder = scratch_dir;
    exp.parts = input.parts;
    exp.password = keys->zip_secret;
    exp.settings = input.settings;
    exp.library = input.library;
    exp.app_version = input.app_version;
    exp.progress = [&](uint64_t done, uint64_t total) { sendPreparing(done, total, false); };
    exp.cancel = [&] { return cancelled(input.cancel) || heartbeat_failed; };

    const auto exported = profile_transfer::exportProfile(exp);
    crypto::wipe(exp.password);
    if (!exported.ok) {
        sendEncrypted(sock.fd, *keys, 1, send_counter, inner_abort, {}, 1000, nullptr);
        result.cancelled = exported.cancelled && !heartbeat_failed;
        if (!result.cancelled) result.error = heartbeat_failed ? tr(L"Odbiorca rozłączył się podczas przygotowywania danych.") : exported.error;
        return result;
    }

    std::error_code ec;
    const uint64_t zip_size = std::filesystem::file_size(exported.path, ec);
    if (ec || zip_size == 0 || zip_size > max_transfer_bytes) {
        sendEncrypted(sock.fd, *keys, 1, send_counter, inner_abort, {}, 1000, nullptr);
        result.error = tr(L"Rozmiar paczki przekracza dopuszczalny limit (2 GB).");
        return result;
    }

    // 6. Send META and stream encrypted ZIP chunks.
    std::vector<uint8_t> meta_body;
    putU64(meta_body, zip_size);
    if (!sendEncrypted(sock.fd, *keys, 1, send_counter, inner_meta, meta_body, io_timeout_ms, input.cancel)) {
        if (cancelled(input.cancel)) { result.cancelled = true; return result; }
        result.error = tr(L"Połączenie zostało przerwane przed wysłaniem danych.");
        return result;
    }

    std::ifstream file(exported.path, std::ios::binary);
    if (!file) {
        sendEncrypted(sock.fd, *keys, 1, send_counter, inner_abort, {}, 1000, nullptr);
        result.error = tr(L"Nie udało się odczytać przygotowanej paczki.");
        return result;
    }

    std::vector<uint8_t> buf(zip_chunk_size);
    uint64_t sent_bytes = 0;
    last_ui = Clock::now() - std::chrono::seconds(1);
    report(SendProgress::Phase::sending, receiver_name, 0, zip_size);
    while (sent_bytes < zip_size) {
        if (cancelled(input.cancel)) {
            sendEncrypted(sock.fd, *keys, 1, send_counter, inner_abort, {}, 1000, nullptr);
            result.cancelled = true;
            return result;
        }
        const size_t want = static_cast<size_t>(std::min<uint64_t>(zip_chunk_size, zip_size - sent_bytes));
        file.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(want));
        const auto got = static_cast<size_t>(file.gcount());
        if (got == 0) {
            sendEncrypted(sock.fd, *keys, 1, send_counter, inner_abort, {}, 1000, nullptr);
            result.error = tr(L"Błąd odczytu przygotowanej paczki.");
            return result;
        }
        if (!sendEncrypted(sock.fd, *keys, 1, send_counter, inner_chunk, std::span<const uint8_t>(buf.data(), got), io_timeout_ms, input.cancel)) {
            if (cancelled(input.cancel)) { result.cancelled = true; return result; }
            result.error = tr(L"Połączenie zostało przerwane w trakcie wysyłania.");
            return result;
        }
        sent_bytes += got;
        const auto now = Clock::now();
        if (sent_bytes == zip_size || now - last_ui >= std::chrono::milliseconds(100)) {
            last_ui = now;
            report(SendProgress::Phase::sending, receiver_name, sent_bytes, zip_size);
        }
    }
    file.close();

    if (!sendEncrypted(sock.fd, *keys, 1, send_counter, inner_finish, {}, io_timeout_ms, input.cancel)) {
        if (cancelled(input.cancel)) { result.cancelled = true; return result; }
        result.error = tr(L"Połączenie zostało przerwane przy zamykaniu transferu.");
        return result;
    }

    // 7. Wait for DONE acknowledgment from receiver after it inspects the ZIP.
    uint8_t done_type = 0;
    std::vector<uint8_t> done_body;
    if (!recvEncrypted(sock.fd, *keys, 2, recv_counter, done_type, done_body, io_timeout_ms, input.cancel) ||
        done_type != inner_done || done_body.empty()) {
        if (cancelled(input.cancel)) { result.cancelled = true; return result; }
        result.error = tr(L"Brak potwierdzenia odbioru od drugiego komputera.");
        return result;
    }
    if (done_body[0] != 1) {
        const std::string err(reinterpret_cast<const char*>(done_body.data() + 1), done_body.size() - 1);
        result.error = err.empty() ? tr(L"Odbiorca odrzucił przesłaną kopię.") : text_encoding::wideLenient(err);
        return result;
    }

    result.ok = true;
    result.peer_name = receiver_name;
    result.bytes = sent_bytes;
    return result;
}
} // namespace lan_transfer
