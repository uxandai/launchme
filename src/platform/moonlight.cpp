#include "moonlight.hpp"
#include "command_line.hpp"
#include "text_encoding.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <cwctype>
#include <sstream>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace moonlight {
namespace {

bool fileExists(const std::filesystem::path& p) {
    std::error_code ec;
    return !p.empty() && std::filesystem::is_regular_file(p, ec);
}

std::wstring envPath(const wchar_t* name) {
#ifdef _WIN32
    wchar_t buf[32768]{};
    const DWORD n = GetEnvironmentVariableW(name, buf, static_cast<DWORD>(std::size(buf)));
    return n && n < std::size(buf) ? std::wstring(buf, n) : std::wstring{};
#else
    const auto utf8_name = text_encoding::utf8Lenient(name);
    const char* v = std::getenv(utf8_name.c_str());
    return v ? text_encoding::wideLenient(v) : std::wstring{};
#endif
}

int hexNibble(wchar_t c) {
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return 10 + (c - L'a');
    if (c >= L'A' && c <= L'F') return 10 + (c - L'A');
    return -1;
}

} // namespace

ClientInfo detectClient(const std::wstring& custom_path) {
    if (!custom_path.empty()) {
        std::filesystem::path p(custom_path);
        if (fileExists(p)) return {std::move(p), {}};
    }
#ifdef _WIN32
    std::vector<std::filesystem::path> candidates;
    if (const auto pf = envPath(L"ProgramFiles"); !pf.empty()) {
        candidates.push_back(std::filesystem::path(pf) / L"Moonlight Game Streaming" / L"Moonlight.exe");
        candidates.push_back(std::filesystem::path(pf) / L"Moonlight" / L"Moonlight.exe");
    }
    if (const auto pfx86 = envPath(L"ProgramFiles(x86)"); !pfx86.empty()) {
        candidates.push_back(std::filesystem::path(pfx86) / L"Moonlight Game Streaming" / L"Moonlight.exe");
    }
    if (const auto local = envPath(L"LOCALAPPDATA"); !local.empty()) {
        candidates.push_back(std::filesystem::path(local) / L"Programs" / L"Moonlight Game Streaming" / L"Moonlight.exe");
    }
    if (const auto profile = envPath(L"USERPROFILE"); !profile.empty()) {
        candidates.push_back(std::filesystem::path(profile) / L"scoop" / L"apps" / L"moonlight" / L"current" / L"Moonlight.exe");
    }
    for (const auto& c : candidates) {
        if (fileExists(c)) return {c, {}};
    }
    wchar_t found[MAX_PATH * 4]{};
    if (SearchPathW(nullptr, L"Moonlight.exe", nullptr, static_cast<DWORD>(std::size(found)), found, nullptr) > 0) {
        return {std::filesystem::path(found), {}};
    }
#else
    for (const auto& c : {std::filesystem::path("/usr/bin/moonlight"),
                          std::filesystem::path("/usr/local/bin/moonlight"),
                          std::filesystem::path("/usr/bin/moonlight-qt")}) {
        if (fileExists(c)) return {c, {}};
    }
    if (fileExists("/var/lib/flatpak/app/com.moonlight_stream.Moonlight") ||
        fileExists("/usr/bin/flatpak")) {
        const auto home = envPath(L"HOME");
        const bool user_flatpak = !home.empty() && std::filesystem::exists(std::filesystem::path(home) / ".local/share/flatpak/app/com.moonlight_stream.Moonlight");
        const bool sys_flatpak = std::filesystem::exists("/var/lib/flatpak/app/com.moonlight_stream.Moonlight");
        if (user_flatpak || sys_flatpak) {
            return {std::filesystem::path("/usr/bin/flatpak"), {L"run", L"com.moonlight_stream.Moonlight"}};
        }
    }
#endif
    return {};
}

std::wstring normalizeHost(std::wstring_view address_or_url) {
    while (!address_or_url.empty() && std::iswspace(address_or_url.front())) address_or_url.remove_prefix(1);
    while (!address_or_url.empty() && std::iswspace(address_or_url.back())) address_or_url.remove_suffix(1);
    if (const auto scheme = address_or_url.find(L"://"); scheme != std::wstring_view::npos) {
        address_or_url.remove_prefix(scheme + 3);
    }
    if (const auto slash = address_or_url.find(L'/'); slash != std::wstring_view::npos) {
        address_or_url = address_or_url.substr(0, slash);
    }
    if (const auto at = address_or_url.rfind(L'@'); at != std::wstring_view::npos) {
        address_or_url.remove_prefix(at + 1);
    }
    // Strip port unless bracketed IPv6 without trailing port.
    if (!address_or_url.empty() && address_or_url.front() == L'[') {
        if (const auto close = address_or_url.find(L']'); close != std::wstring_view::npos) {
            address_or_url = address_or_url.substr(1, close - 1);
        }
    } else if (const auto colon = address_or_url.rfind(L':'); colon != std::wstring_view::npos && address_or_url.find(L':') == colon) {
        address_or_url = address_or_url.substr(0, colon);
    }
    return std::wstring(address_or_url);
}

std::vector<std::wstring> buildStreamArgs(const std::wstring& host, const std::wstring& app_name,
                                          const StreamSettings& s,
                                          const std::vector<std::wstring>& prefix_args) {
    std::vector<std::wstring> args = prefix_args;
    args.push_back(L"stream");
    if (s.width > 0 && s.height > 0) {
        args.push_back(L"--width");
        args.push_back(std::to_wstring(s.width));
        args.push_back(L"--height");
        args.push_back(std::to_wstring(s.height));
    }
    if (s.fps > 0) {
        args.push_back(L"--fps");
        args.push_back(std::to_wstring(std::clamp(s.fps, 30, 240)));
    }
    if (s.bitrate_kbps > 0) {
        args.push_back(L"--bitrate");
        args.push_back(std::to_wstring(std::clamp(s.bitrate_kbps, 500, 500000)));
    }
    args.push_back(L"--video-codec");
    switch (s.codec) {
    case Codec::h264: args.push_back(L"H.264"); break;
    case Codec::hevc: args.push_back(L"HEVC"); break;
    case Codec::av1: args.push_back(L"AV1"); break;
    default: args.push_back(L"auto"); break;
    }
    args.push_back(L"--audio-config");
    switch (s.audio) {
    case Audio::surround51: args.push_back(L"5.1-surround"); break;
    case Audio::surround71: args.push_back(L"7.1-surround"); break;
    default: args.push_back(L"stereo"); break;
    }
    args.push_back(s.audio_on_host ? L"--audio-on-host" : L"--no-audio-on-host");
    args.push_back(s.hdr ? L"--hdr" : L"--no-hdr");
    switch (s.display) {
    case DisplayMode::borderless: args.push_back(L"--display-mode"); args.push_back(L"borderless"); break;
    case DisplayMode::window: args.push_back(L"--display-mode"); args.push_back(L"windowed"); break;
    default: args.push_back(L"--display-mode"); args.push_back(L"fullscreen"); break;
    }
    if (s.quit_after) args.push_back(L"--quit-after");
    args.push_back(normalizeHost(host));
    args.push_back(app_name.empty() ? L"Launchme" : app_name);
    return args;
}

std::wstring formatCommandLine(const std::vector<std::wstring>& args) {
    std::wstring out;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) out.push_back(L' ');
        out += command_line::quoteArgument(args[i]);
    }
    return out;
}

std::vector<std::wstring> buildPairArgs(const std::wstring& host, const std::vector<std::wstring>& prefix_args) {
    std::vector<std::wstring> args = prefix_args;
    args.push_back(L"pair");
    args.push_back(normalizeHost(host));
    return args;
}

std::string serializeOverride(const StreamSettings& s) {
    std::ostringstream out;
    out << s.width << 'x' << s.height << '@' << s.fps << ':' << s.bitrate_kbps << ':'
        << static_cast<int>(s.codec) << ':' << static_cast<int>(s.audio) << ':'
        << static_cast<int>(s.display) << ':' << (s.hdr ? 1 : 0) << ':'
        << (s.audio_on_host ? 1 : 0) << ':' << (s.virtual_display ? 1 : 0) << ':'
        << (s.quit_after ? 1 : 0);
    return out.str();
}

std::optional<StreamSettings> parseOverride(std::string_view text) {
    // Format: WxH@FPS:BITRATE:CODEC:AUDIO:DISPLAY:HDR:HOSTAUDIO:VDISP:QUIT
    const auto x = text.find('x');
    const auto at = text.find('@');
    if (x == text.npos || at == text.npos || at < x) return std::nullopt;
    auto parseInt = [](std::string_view part, int& dst) {
        if (part.empty()) return false;
        const auto res = std::from_chars(part.data(), part.data() + part.size(), dst);
        return res.ec == std::errc{} && res.ptr == part.data() + part.size();
    };
    StreamSettings s;
    if (!parseInt(text.substr(0, x), s.width) || !parseInt(text.substr(x + 1, at - x - 1), s.height)) return std::nullopt;
    std::vector<int> rest;
    size_t pos = at + 1;
    while (pos <= text.size()) {
        const auto colon = text.find(':', pos);
        const auto part = text.substr(pos, colon == text.npos ? text.size() - pos : colon - pos);
        int val = 0;
        if (!parseInt(part, val)) return std::nullopt;
        rest.push_back(val);
        if (colon == text.npos) break;
        pos = colon + 1;
    }
    if (rest.size() < 7) return std::nullopt;
    s.fps = std::clamp(rest[0], 30, 240);
    s.bitrate_kbps = std::clamp(rest[1], 500, 500000);
    s.codec = static_cast<Codec>(std::clamp(rest[2], 0, 3));
    s.audio = static_cast<Audio>(std::clamp(rest[3], 0, 2));
    s.display = static_cast<DisplayMode>(std::clamp(rest[4], 0, 2));
    s.hdr = rest[5] != 0;
    s.audio_on_host = rest[6] != 0;
    if (rest.size() >= 8) s.virtual_display = rest[7] != 0;
    if (rest.size() >= 9) s.quit_after = rest[8] != 0;
    return s;
}

std::wstring summaryLabel(const StreamSettings& s) {
    std::wstring res = (s.width > 0 && s.height > 0)
        ? (s.height == 2160 ? L"4K" : std::to_wstring(s.height) + L"p")
        : L"Auto";
    std::wstring codec = s.codec == Codec::h264 ? L"H.264"
                       : s.codec == Codec::hevc ? L"HEVC"
                       : s.codec == Codec::av1  ? L"AV1" : L"Auto";
    std::wstring out = res + L" · " + std::to_wstring(s.fps) + L" FPS · " +
                       std::to_wstring(std::max(1, s.bitrate_kbps / 1000)) + L" Mbps · " + codec;
    if (s.hdr) out += L" · HDR";
    if (s.virtual_display) out += L" · Apollo VD";
    return out;
}

std::optional<std::array<uint8_t, 6>> parseMac(std::wstring_view mac) {
    std::array<uint8_t, 6> bytes{};
    int count = 0;
    int hi = -1;
    for (wchar_t c : mac) {
        if (c == L':' || c == L'-' || std::iswspace(c)) continue;
        const int nib = hexNibble(c);
        if (nib < 0) return std::nullopt;
        if (hi < 0) {
            hi = nib;
        } else {
            if (count >= 6) return std::nullopt;
            bytes[static_cast<size_t>(count++)] = static_cast<uint8_t>((hi << 4) | nib);
            hi = -1;
        }
    }
    if (count != 6 || hi >= 0) return std::nullopt;
    return bytes;
}

std::optional<std::array<uint8_t, 102>> buildMagicPacket(std::wstring_view mac) {
    const auto bytes = parseMac(mac);
    if (!bytes) return std::nullopt;
    std::array<uint8_t, 102> packet{};
    for (size_t i = 0; i < 6; ++i) packet[i] = 0xFF;
    for (size_t rep = 0; rep < 16; ++rep) {
        std::copy(bytes->begin(), bytes->end(), packet.begin() + 6 + rep * 6);
    }
    return packet;
}

bool sendWakeOnLan(std::wstring_view mac, std::string* error) {
    const auto packet = buildMagicPacket(mac);
    if (!packet) {
        if (error) *error = "Invalid MAC address";
        return false;
    }
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        if (error) *error = "WSAStartup failed";
        return false;
    }
    const SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        WSACleanup();
        if (error) *error = "Socket creation failed";
        return false;
    }
    BOOL broadcast = TRUE;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcast), sizeof(broadcast));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(9);
    addr.sin_addr.s_addr = INADDR_BROADCAST;
    const int sent = sendto(sock, reinterpret_cast<const char*>(packet->data()), static_cast<int>(packet->size()), 0,
                            reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    closesocket(sock);
    WSACleanup();
    if (sent != static_cast<int>(packet->size())) {
        if (error) *error = "Failed to send WoL broadcast";
        return false;
    }
    return true;
#else
    const int sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        if (error) *error = "Socket creation failed";
        return false;
    }
    int broadcast = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(9);
    addr.sin_addr.s_addr = INADDR_BROADCAST;
    const ssize_t sent = ::sendto(sock, packet->data(), packet->size(), 0,
                                  reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    ::close(sock);
    if (sent != static_cast<ssize_t>(packet->size())) {
        if (error) *error = "Failed to send WoL broadcast";
        return false;
    }
    return true;
#endif
}

} // namespace moonlight
