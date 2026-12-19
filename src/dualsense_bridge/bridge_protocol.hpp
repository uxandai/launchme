#pragma once
// launchme_dualsense_bridge's line protocol, the bridge's side (launchme's side: src/platform/dualsense_bridge.hpp).
// One JSON object per line. launchme → bridge: {"cmd":"configure","speaker":…,"mic":…,"haptics_gain":…,
// "speaker_volume":…}, {"cmd":"scan"}, {"cmd":"shutdown"}. Bridge → launchme: {"event":"ready",…},
// {"event":"pad_attached",…}, {"event":"pad_detached",…}, {"event":"error","code":…,"detail":…}.
// Self-contained (no launchme sources): the bridge is its own small program on Windows and Linux.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace dualsense_bridge_protocol {

enum class CommandKind { unknown, configure, scan, shutdown, test, led, dsx };
struct Command {
    CommandKind kind = CommandKind::unknown;
    std::string mac;
    int serial = 0, effect = -1;
    // configure: the fields the line carried (a missing field keeps the bridge's current value).
    std::optional<bool> speaker, mic;
    std::optional<int> haptics_gain, speaker_volume;
    // led / dsx: lightbar RGB, player indicator bitmask (0..31), mic LED (0=off, 1=on, 2=pulse),
    // 11-byte adaptive trigger hex blocks, and reset/clear flags.
    std::optional<int> r, g, b, player_leds, mic_led;
    std::optional<std::array<uint8_t, 11>> left_trigger, right_trigger;
    bool clear = false, reset_game = false;
};
// A flat object of strings, booleans and integers; anything else is CommandKind::unknown.
Command parseCommand(std::string_view line);

std::string jsonString(std::string_view text);
std::string readyEvent(std::string_view backend);
std::string padAttachedEvent(std::string_view mac, bool edge, int port);
std::string padDetachedEvent(std::string_view mac);
// code: driver_missing, reboot_required, hidhide_missing, helper_missing, bt_io.
std::string errorEvent(std::string_view code, std::string_view detail);

// The live settings every platform applies.
struct LiveSettings {
    bool speaker = false, mic = false;
    int haptics_gain = 100;    // Percent, 0..300 (the voice coils before their 8-bit step, and the classic motors).
    int speaker_volume = 180;  // 0..255.
};
void apply(LiveSettings& settings, const Command& command);

// The game's audio to the virtual pad: 48 kHz, 4 channels of signed 16-bit little-endian, 8 bytes a frame
// (0-1 the speaker or headphones, 2-3 the left and right haptic actuators). With the speaker off, 0-1 are
// silenced so only haptics reach the pad; on, they are scaled by speaker_volume / 255. Haptics are untouched.
void gateSpeaker(uint8_t* pcm, size_t bytes, bool speaker, int speaker_volume);

// The pad's own audio buffer (3 kHz samples, sent in every audio report) sized to the Bluetooth link instead of
// vds's fixed 64 (21 ms): it holds the third-longest gap between sends of the last ~3 s plus 2 ms, so at most
// two packets in that span arrive late, within 40-128 samples (13-43 ms). A clean link plays sooner; a noisy
// one stops dropping out. (The idea of following the link comes from Virmin8's vds fork.)
class BufferTuner {
public:
    static constexpr int min_length = 40, max_length = 128, initial_length = 64;
    static constexpr size_t window = 282; // Sends in ~3 s at one per 10.67 ms.
    // After each audio send, with the time since the previous one; returns the length to send from now on.
    uint8_t observe(int64_t gap_us);
    uint8_t length() const { return length_; }
    void reset() { *this = BufferTuner{}; }

private:
    std::array<uint8_t, window> needs_{};
    size_t next_ = 0, filled_ = 0;
    uint8_t length_ = initial_length;
};

// Linux hid-playstation rejects a USB pad with the physical Bluetooth pad's MAC.
// Change only the USB copy of the pairing report. The real pad keeps its address.
void virtualUsbAddress(std::span<uint8_t> report);

// The size in bytes (with the report ID) of every report of one kind a HID report descriptor declares; 0 for an
// ID it does not declare. Linux's hidraw sends and reads feature reports at exactly the size given, where
// Windows pads them to the descriptor's: the Bluetooth pad wants each report whole, its CRC in the last 4 bytes.
enum class HidReportKind { input, output, feature };
std::array<uint16_t, 256> hidReportSizes(std::span<const uint8_t> descriptor, HidReportKind kind);

}
