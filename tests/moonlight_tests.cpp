#include "../src/platform/moonlight.hpp"

#include <algorithm>
#include <iostream>

int main() {
    using namespace moonlight;

    // 1. Host normalization from Sunshine/Apollo URLs and bare hosts.
    if (normalizeHost(L"https://192.168.1.50:47990/") != L"192.168.1.50") return 1;
    if (normalizeHost(L"http://gaming-pc.local:47990/api/apps") != L"gaming-pc.local") return 2;
    if (normalizeHost(L"  10.0.0.5  ") != L"10.0.0.5") return 3;
    if (normalizeHost(L"https://[::1]:47990") != L"::1") return 4;

    // 2. Stream CLI arguments builder.
    StreamSettings s;
    s.width = 2560;
    s.height = 1440;
    s.fps = 120;
    s.bitrate_kbps = 50000;
    s.codec = Codec::hevc;
    s.audio = Audio::surround51;
    s.display = DisplayMode::borderless;
    s.hdr = true;
    s.audio_on_host = true;
    s.quit_after = true;
    s.virtual_display = true;

    const auto args = buildStreamArgs(L"https://192.168.1.50:47990", L"Hades II", s);
    auto has = [&](const std::wstring& tok) { return std::find(args.begin(), args.end(), tok) != args.end(); };
    if (args.empty() || args.front() != L"stream") return 10;
    if (!has(L"--width") || !has(L"2560") || !has(L"--height") || !has(L"1440")) return 11;
    if (!has(L"--fps") || !has(L"120") || !has(L"--bitrate") || !has(L"50000")) return 12;
    if (!has(L"--video-codec") || !has(L"HEVC")) return 13;
    if (!has(L"--audio-config") || !has(L"5.1-surround")) return 14;
    if (!has(L"--audio-on-host") || !has(L"--hdr") || !has(L"borderless") || !has(L"--quit-after")) return 15;
    if (args.size() < 2 || args[args.size() - 2] != L"192.168.1.50" || args.back() != L"Hades II") return 16;

    // Flatpak prefix args preserved.
    const auto flatpak_args = buildStreamArgs(L"192.168.1.50", L"Launchme", StreamSettings{}, {L"run", L"com.moonlight_stream.Moonlight"});
    if (flatpak_args.size() < 3 || flatpak_args[0] != L"run" || flatpak_args[2] != L"stream") return 17;

    // 3. Per-game override serialize/parse round-trip.
    const auto serialized = serializeOverride(s);
    const auto parsed = parseOverride(serialized);
    if (!parsed || *parsed != s) return 20;
    if (parseOverride("garbage").has_value()) return 21;

    // 4. Human-readable summary.
    const auto label = summaryLabel(s);
    if (label.find(L"1440p") == std::wstring::npos || label.find(L"120 FPS") == std::wstring::npos ||
        label.find(L"50 Mbps") == std::wstring::npos || label.find(L"HEVC") == std::wstring::npos ||
        label.find(L"HDR") == std::wstring::npos || label.find(L"Apollo VD") == std::wstring::npos) return 25;

    // 5. Wake-on-LAN MAC parser and 102-byte magic packet.
    const auto mac = parseMac(L"AA:BB:CC:DD:EE:FF");
    if (!mac || (*mac)[0] != 0xAA || (*mac)[5] != 0xFF) return 30;
    if (!parseMac(L"01-23-45-67-89-ab").has_value()) return 31;
    if (parseMac(L"not-a-mac").has_value()) return 32;
    const auto pkt = buildMagicPacket(L"AA:BB:CC:DD:EE:FF");
    if (!pkt || pkt->size() != 102) return 33;
    for (size_t i = 0; i < 6; ++i) if ((*pkt)[i] != 0xFF) return 34;
    for (size_t rep = 0; rep < 16; ++rep) {
        if ((*pkt)[6 + rep * 6] != 0xAA || (*pkt)[6 + rep * 6 + 5] != 0xFF) return 35;
    }

    std::cout << "Moonlight CLI, settings persistence, and Wake-on-LAN tests passed\n";
    return 0;
}
