#pragma once
// DualSense LED colours, player indicators, adaptive trigger encoding and DSX UDP (port 6969) protocol parsing.
// Self-contained (no Win32 or launchme app headers) so launchme_core, launchme_dualsense_bridge and unit tests
// all share the exact same byte encodings and colour rules.
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dualsense_effects {

// Sentinel values for a pad's configured lightbar colour (AppSettings::dualsense_colors).
// 0 = automatic (player slot colour), 0x01000000 = lightbar off (RGB 0,0,0), else 0x00RRGGBB.
inline constexpr uint32_t color_auto = 0;
inline constexpr uint32_t color_off = 0x01000000u;

struct ColorPreset {
    uint32_t value;
    const wchar_t* name; // Polish key (draw through tr()).
};

inline constexpr std::array<ColorPreset, 10> color_presets{{
    {color_auto, L"Auto"},
    {0x0070D1u, L"Niebieski"},
    {0xE62E2Du, L"Czerwony"},
    {0x22C55Eu, L"Zielony"},
    {0x9333EAu, L"Fioletowy"},
    {0xF59E0Bu, L"Pomarańczowy"},
    {0x06B6D4u, L"Cyjan"},
    {0xEC4899u, L"Różowy"},
    {0xF0F4F8u, L"Biały"},
    {color_off, L"Wyłączony"},
}};

// Distinct player slot colours (1-indexed: P1 blue, P2 red, P3 green, P4 purple, P5+ amber).
inline uint32_t defaultPlayerColor(int player_index) {
    switch (player_index) {
    case 1: return 0x0070D1u;
    case 2: return 0xE62E2Du;
    case 3: return 0x22C55Eu;
    case 4: return 0x9333EAu;
    default: return player_index >= 5 ? 0xF59E0Bu : 0x0070D1u;
    }
}

// Sony DualSense 5-LED player indicator pattern (bits 0..4 under the touchpad).
inline uint8_t playerLedMask(int player_index) {
    switch (player_index) {
    case 1: return 0x04; // ..*..
    case 2: return 0x0A; // .*.*.
    case 3: return 0x15; // *.*.*
    case 4: return 0x1B; // **.**
    default: return player_index >= 5 ? 0x1F : 0x00;
    }
}

// Resolves a configured colour for a pad at `player_index` (1-based) to 0x00RRGGBB.
// `game`: the focused game's colour (gameLight), which the automatic colour follows when it is given.
inline uint32_t resolveColor(uint32_t configured, int player_index, std::optional<uint32_t> game = {}) {
    if (configured == color_off) return 0;
    if (configured == color_auto) return game ? *game : defaultPlayerColor(player_index);
    return configured & 0xFFFFFFu;
}

// A cover's dominant colour (0x00RRGGBB) as light: full brightness and more saturated, because an LED shows
// a muted colour as white. A grey cover gives a soft white.
inline uint32_t gameLight(uint32_t cover) {
    const int r = (cover >> 16) & 0xff, g = (cover >> 8) & 0xff, b = cover & 0xff;
    const int high = std::max({r, g, b}), low = std::min({r, g, b});
    if (high - low < 20 || high < 24) return 0xB4B8C4u;
    const float floor = low * 0.85f, scale = 255.0f / (high - floor);
    const auto lift = [&](int c) { return static_cast<uint32_t>(std::clamp((c - floor) * scale, 0.0f, 255.0f)); };
    return (lift(r) << 16) | (lift(g) << 8) | lift(b);
}

inline bool colorVisible(uint32_t configured) { return configured != color_off; }

// Normalizes a Bluetooth MAC ("AA:BB:CC:DD:EE:FF", "bluetooth:aabbccddeeff", "aa-bb-...") to 12 lower-case hex digits.
// Returns empty string if input is not a valid 48-bit address.
std::string normalizeMacKey(std::string_view text);
std::string normalizeMacKey(std::wstring_view text);

// Formats a hex string ("0070d1", "off") for settings persistence and parses it back.
std::string formatColorSetting(uint32_t value);
bool parseColorSetting(std::string_view text, uint32_t& out);

// ---- DSX UDP protocol (127.0.0.1:6969) ---------------------------------------------------------

enum class DsxInstructionKind {
    get_status = 0,
    trigger_update = 1,
    rgb_update = 2,
    player_led = 3,
    trigger_threshold = 4,
    mic_led = 5,
    player_led_new = 6,
    reset_to_user = 7,
};

enum class TriggerSide { invalid = 0, left = 1, right = 2 };

enum class TriggerMode {
    normal = 0,
    gamecube = 1,
    very_soft = 2,
    soft = 3,
    hard = 4,
    very_hard = 5,
    hardest = 6,
    rigid = 7,
    vibrate_trigger = 8,
    choppy = 9,
    medium = 10,
    vibrate_trigger_pulse = 11,
    custom_trigger_value = 12,
    resistance = 13,
    bow = 14,
    galloping = 15,
    semi_automatic_gun = 16,
    automatic_gun = 17,
    machine = 18,
};

enum class CustomTriggerMode {
    off = 0,
    rigid = 1,
    rigid_a = 2,
    rigid_b = 3,
    rigid_ab = 4,
    pulse = 5,
    pulse_a = 6,
    pulse_b = 7,
    pulse_ab = 8,
};

struct DsxInstruction {
    DsxInstructionKind kind = DsxInstructionKind::get_status;
    int controller_index = 0;
    TriggerSide side = TriggerSide::invalid;
    std::array<uint8_t, 11> trigger_block{};
    uint8_t r = 0, g = 0, b = 0;
    uint8_t player_leds = 0;
    uint8_t mic_led = 0; // DualSense firmware encoding: 0=off, 1=on, 2=pulse.
    uint8_t threshold = 0;
};

struct DsxPacket {
    bool valid = false;
    bool status_requested = false;
    std::vector<DsxInstruction> instructions;
};

// Encodes a DSX TriggerMode + mode parameters into DualSense's 11-byte adaptive trigger block.
std::array<uint8_t, 11> encodeTriggerEffect(TriggerMode mode, std::span<const int> params);

// Parses a DSX UDP JSON packet (accepts both camelCase and PascalCase keys and int or string enums).
DsxPacket parseDsxPacket(std::string_view json);

// Builds a DSX GetDSXStatus JSON reply payload.
std::string buildDsxStatusReply(bool connected, int battery_percent, int device_count);

// ---- DualSense HID output report & bridge overlay ----------------------------------------------

struct PadOutputState {
    bool set_right_trigger = false;
    std::array<uint8_t, 11> right_trigger{};
    bool set_left_trigger = false;
    std::array<uint8_t, 11> left_trigger{};
    bool set_led = false;
    uint8_t led_r = 0, led_g = 0, led_b = 0;
    bool set_player_leds = false;
    uint8_t player_leds = 0; // Bits 0..4; bit 5 (0x20) = instant without fade.
    bool set_mic_led = false;
    uint8_t mic_led = 0; // 0=off, 1=on, 2=pulse.
    bool set_rumble = false;
    uint8_t rumble_right = 0, rumble_left = 0;
};

// Builds a DualSense HID output report: 48 bytes for USB (0x02) or 78 bytes for Bluetooth (0x31 + CRC32).
std::vector<uint8_t> buildHidOutputReport(bool bluetooth, const PadOutputState& state, uint8_t bt_sequence = 0);

// Persistent per-pad state held inside launchme_dualsense_bridge (or Direct USB/BT controller manager):
// user lightbar/player LEDs (resting defaults) + temporary DSX UDP overrides (win over user defaults).
struct PadOverlay {
    // User defaults (applied whenever no native game or DSX override owns the LEDs).
    bool has_user_led = false;
    uint8_t user_r = 0, user_g = 0, user_b = 0;
    bool has_user_player_leds = false;
    uint8_t user_player_leds = 0;

    // Active DSX UDP overrides (cleared on ResetToUserSettings or game exit).
    bool dsx_led = false;
    uint8_t dsx_r = 0, dsx_g = 0, dsx_b = 0;
    bool dsx_player_leds = false;
    uint8_t dsx_player_mask = 0;
    bool dsx_mic_led = false;
    uint8_t dsx_mic_mode = 0;
    bool dsx_left_trigger = false;
    std::array<uint8_t, 11> dsx_left_block{};
    bool dsx_right_trigger = false;
    std::array<uint8_t, 11> dsx_right_block{};

    void clearDsx() {
        dsx_led = dsx_player_leds = dsx_mic_led = dsx_left_trigger = dsx_right_trigger = false;
        dsx_left_block = {}; dsx_right_block = {};
    }
    bool hasDsx() const {
        return dsx_led || dsx_player_leds || dsx_mic_led || dsx_left_trigger || dsx_right_trigger;
    }
    // Applies one parsed DSX instruction to this overlay. Returns true if state changed.
    bool applyDsx(const DsxInstruction& instr);
    // Composes the effective PadOutputState for direct USB/BT HID writes.
    PadOutputState composeOutput(bool release_triggers = false) const;
};

// Applies user defaults and DSX overrides onto a 47-byte vds_set_state_data snapshot inside the bridge.
// `game_owns_led` / `game_owns_player_leds` keep native USB game LEDs ahead of user defaults while still
// letting explicit DSX mod instructions win when active.
void applyOverlayToDsState(std::span<uint8_t, 47> data, const PadOverlay& overlay,
                           bool game_owns_led, bool game_owns_player_leds, bool release_dsx_triggers);

// Hex helpers for transmitting 11-byte trigger blocks across the bridge's flat NDJSON pipe.
std::string hexEncode(std::span<const uint8_t> bytes);
bool hexDecode(std::string_view hex, std::span<uint8_t> out);

}
