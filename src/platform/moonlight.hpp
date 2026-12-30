#pragma once
// Moonlight / Artemis client discovery, CLI command builder, per-game stream settings,
// and Wake-on-LAN (WoL) magic packet helper. Pure apart from client probing and UDP send.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace moonlight {

enum class Codec { auto_codec = 0, h264 = 1, hevc = 2, av1 = 3 };
enum class Audio { stereo = 0, surround51 = 1, surround71 = 2 };
enum class DisplayMode { fullscreen = 0, borderless = 1, window = 2 };

struct StreamSettings {
    int width = 0;           // 0 = auto / native screen
    int height = 0;
    int fps = 60;            // 30, 60, 90, 120, 144
    int bitrate_kbps = 30000; // 10000..150000
    Codec codec = Codec::auto_codec;
    Audio audio = Audio::stereo;
    DisplayMode display = DisplayMode::fullscreen;
    bool hdr = false;
    bool audio_on_host = false;
    bool quit_after = false;
    bool virtual_display = false; // Apollo virtual display hint
    bool operator==(const StreamSettings&) const = default;
};

struct ClientInfo {
    std::filesystem::path executable;
    std::vector<std::wstring> prefix_args; // e.g. {"run", "com.moonlight_stream.Moonlight"} for Flatpak
    bool found() const { return !executable.empty(); }
};

// Detects Moonlight Qt (Windows/Linux/Flatpak). Returns empty ClientInfo if not found.
ClientInfo detectClient(const std::wstring& custom_path = {});

// Extracts bare hostname/IP from a Sunshine/Apollo URL (e.g. "https://192.168.1.50:47990" -> "192.168.1.50")
// or trims a plain hostname/IP.
std::wstring normalizeHost(std::wstring_view address_or_url);

// Builds Moonlight Qt CLI argument list for `moonlight stream ... <host> <app>`.
std::vector<std::wstring> buildStreamArgs(const std::wstring& host, const std::wstring& app_name,
                                          const StreamSettings& settings,
                                          const std::vector<std::wstring>& prefix_args = {});

// Builds Moonlight Qt CLI arguments formatted as a single Windows command-line string.
std::wstring formatCommandLine(const std::vector<std::wstring>& args);

// Builds Moonlight Qt CLI argument list for `moonlight pair <host>`.
std::vector<std::wstring> buildPairArgs(const std::wstring& host,
                                        const std::vector<std::wstring>& prefix_args = {});

// Compact serialization for per-game override persistence in settings.ini.
std::string serializeOverride(const StreamSettings& settings);
std::optional<StreamSettings> parseOverride(std::string_view text);

// Human-readable short summary (e.g. "1080p · 60 FPS · 30 Mbps · HEVC").
std::wstring summaryLabel(const StreamSettings& settings);

// Parses MAC address ("AA:BB:CC:DD:EE:FF" or "AA-BB-CC-DD-EE-FF") into 6 bytes.
std::optional<std::array<uint8_t, 6>> parseMac(std::wstring_view mac);

// Builds the standard 102-byte Wake-on-LAN magic packet (6x 0xFF + 16x MAC).
std::optional<std::array<uint8_t, 102>> buildMagicPacket(std::wstring_view mac);

// Sends a UDP Wake-on-LAN broadcast packet to port 9. Returns true on send success.
bool sendWakeOnLan(std::wstring_view mac, std::string* error = nullptr);

// Presets for UI cycling.
inline constexpr std::array<std::pair<int, int>, 5> resolution_presets{{{0, 0}, {1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}}};
inline constexpr std::array<int, 5> fps_presets{30, 60, 90, 120, 144};
inline constexpr std::array<int, 7> bitrate_presets{10000, 20000, 30000, 50000, 80000, 100000, 150000};

} // namespace moonlight
