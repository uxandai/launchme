#include "dualsense_effects.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace dualsense_effects {
namespace {

uint32_t crc32BtOutput(std::span<const uint8_t> report_first_74) {
    uint32_t crc = 0xffffffffu;
    const auto add = [&](uint8_t byte) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    };
    add(0xa2); // HIDP DATA | OUTPUT header, excluded from the transmitted report.
    for (const uint8_t byte : report_first_74) add(byte);
    return ~crc;
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Minimal, fuzz-safe JSON reader for DSX UDP packets (camelCase or PascalCase).
struct JsonValue {
    enum class Kind { null, boolean, number, string, array, object };
    Kind kind = Kind::null;
    bool flag = false;
    double number = 0;
    bool is_float = false;
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> fields;

    const JsonValue* findCI(std::string_view key) const {
        if (kind != Kind::object) return nullptr;
        for (const auto& [k, v] : fields)
            if (equalsIgnoreCase(k, key)) return &v;
        return nullptr;
    }
};

struct JsonReader {
    std::string_view s;
    size_t at = 0;
    int depth = 0;

    void ws() {
        while (at < s.size() && (s[at] == ' ' || s[at] == '\t' || s[at] == '\r' || s[at] == '\n')) ++at;
    }
    bool take(char c) {
        ws();
        if (at < s.size() && s[at] == c) { ++at; return true; }
        return false;
    }
    bool parseString(std::string& out) {
        ws();
        if (at >= s.size() || s[at] != '"') return false;
        ++at;
        out.clear();
        while (at < s.size()) {
            const char c = s[at++];
            if (c == '"') return true;
            if (c != '\\') { out.push_back(c); continue; }
            if (at >= s.size()) return false;
            const char e = s[at++];
            switch (e) {
            case '"': case '\\': case '/': out.push_back(e); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'u': {
                if (at + 4 > s.size()) return false;
                unsigned code = 0;
                for (int i = 0; i < 4; ++i) {
                    const int d = hexNibble(s[at++]);
                    if (d < 0) return false;
                    code = (code << 4) | static_cast<unsigned>(d);
                }
                if (code < 0x80) out.push_back(static_cast<char>(code));
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool parseValue(JsonValue& out) {
        if (++depth > 16) return false;
        struct Guard { int& d; ~Guard() { --d; } } guard{depth};
        ws();
        if (at >= s.size()) return false;
        const char c = s[at];
        if (c == '"') {
            out.kind = JsonValue::Kind::string;
            return parseString(out.text);
        }
        if (c == '{') {
            ++at;
            out.kind = JsonValue::Kind::object;
            if (take('}')) return true;
            do {
                std::string key;
                JsonValue val;
                if (!parseString(key) || !take(':') || !parseValue(val)) return false;
                out.fields.emplace_back(std::move(key), std::move(val));
                if (out.fields.size() > 64) return false;
            } while (take(','));
            return take('}');
        }
        if (c == '[') {
            ++at;
            out.kind = JsonValue::Kind::array;
            if (take(']')) return true;
            do {
                JsonValue item;
                if (!parseValue(item)) return false;
                out.items.push_back(std::move(item));
                if (out.items.size() > 64) return false;
            } while (take(','));
            return take(']');
        }
        const auto word = [&](std::string_view w) {
            if (s.substr(at, w.size()) != w) return false;
            at += w.size();
            return true;
        };
        if (word("true")) { out.kind = JsonValue::Kind::boolean; out.flag = true; return true; }
        if (word("false")) { out.kind = JsonValue::Kind::boolean; out.flag = false; return true; }
        if (word("null")) { out.kind = JsonValue::Kind::null; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const size_t start = at;
            if (s[at] == '-') ++at;
            size_t digits = 0;
            while (at < s.size() && std::isdigit(static_cast<unsigned char>(s[at]))) { ++at; ++digits; }
            if (!digits) return false;
            bool is_float = false;
            if (at < s.size() && s[at] == '.') {
                is_float = true; ++at;
                size_t frac = 0;
                while (at < s.size() && std::isdigit(static_cast<unsigned char>(s[at]))) { ++at; ++frac; }
                if (!frac) return false;
            }
            if (at < s.size() && (s[at] == 'e' || s[at] == 'E')) {
                is_float = true; ++at;
                if (at < s.size() && (s[at] == '+' || s[at] == '-')) ++at;
                size_t exp = 0;
                while (at < s.size() && std::isdigit(static_cast<unsigned char>(s[at]))) { ++at; ++exp; }
                if (!exp) return false;
            }
            const std::string token(s.substr(start, at - start));
            char* end = nullptr;
            const double val = std::strtod(token.c_str(), &end);
            if (!end || *end != '\0' || !std::isfinite(val)) return false;
            out.kind = JsonValue::Kind::number;
            out.number = val;
            out.is_float = is_float;
            return true;
        }
        return false;
    }
};

bool asInt(const JsonValue& v, int& out) {
    if (v.kind == JsonValue::Kind::number) {
        out = static_cast<int>(std::lround(std::clamp(v.number, -1000000.0, 1000000.0)));
        return true;
    }
    if (v.kind == JsonValue::Kind::boolean) {
        out = v.flag ? 1 : 0;
        return true;
    }
    if (v.kind == JsonValue::Kind::string && !v.text.empty()) {
        char* end = nullptr;
        const long parsed = std::strtol(v.text.c_str(), &end, 10);
        if (end && *end == '\0') { out = static_cast<int>(parsed); return true; }
    }
    return false;
}

bool asBool(const JsonValue& v, bool& out) {
    if (v.kind == JsonValue::Kind::boolean) { out = v.flag; return true; }
    if (v.kind == JsonValue::Kind::number) { out = v.number != 0; return true; }
    if (v.kind == JsonValue::Kind::string) {
        if (equalsIgnoreCase(v.text, "true") || v.text == "1") { out = true; return true; }
        if (equalsIgnoreCase(v.text, "false") || v.text == "0") { out = false; return true; }
    }
    return false;
}

bool parseInstructionKind(const JsonValue& v, DsxInstructionKind& out) {
    int n = -1;
    if (asInt(v, n)) {
        if (n < 0 || n > 7) return false;
        out = static_cast<DsxInstructionKind>(n);
        return true;
    }
    if (v.kind != JsonValue::Kind::string) return false;
    if (equalsIgnoreCase(v.text, "GetDSXStatus")) { out = DsxInstructionKind::get_status; return true; }
    if (equalsIgnoreCase(v.text, "TriggerUpdate")) { out = DsxInstructionKind::trigger_update; return true; }
    if (equalsIgnoreCase(v.text, "RGBUpdate")) { out = DsxInstructionKind::rgb_update; return true; }
    if (equalsIgnoreCase(v.text, "PlayerLED")) { out = DsxInstructionKind::player_led; return true; }
    if (equalsIgnoreCase(v.text, "TriggerThreshold")) { out = DsxInstructionKind::trigger_threshold; return true; }
    if (equalsIgnoreCase(v.text, "MicLED")) { out = DsxInstructionKind::mic_led; return true; }
    if (equalsIgnoreCase(v.text, "PlayerLEDNewRevision")) { out = DsxInstructionKind::player_led_new; return true; }
    if (equalsIgnoreCase(v.text, "ResetToUserSettings")) { out = DsxInstructionKind::reset_to_user; return true; }
    return false;
}

bool parseTriggerSide(const JsonValue& v, TriggerSide& out) {
    int n = 0;
    if (asInt(v, n)) {
        if (n == 1) { out = TriggerSide::left; return true; }
        if (n == 2) { out = TriggerSide::right; return true; }
        return false;
    }
    if (v.kind != JsonValue::Kind::string) return false;
    if (equalsIgnoreCase(v.text, "Left")) { out = TriggerSide::left; return true; }
    if (equalsIgnoreCase(v.text, "Right")) { out = TriggerSide::right; return true; }
    return false;
}

bool parseTriggerMode(const JsonValue& v, TriggerMode& out) {
    int n = -1;
    if (asInt(v, n)) {
        if (n < 0 || n > 18) return false;
        out = static_cast<TriggerMode>(n);
        return true;
    }
    if (v.kind != JsonValue::Kind::string) return false;
    static constexpr std::pair<const char*, TriggerMode> names[] = {
        {"Normal", TriggerMode::normal}, {"GameCube", TriggerMode::gamecube},
        {"VerySoft", TriggerMode::very_soft}, {"Soft", TriggerMode::soft},
        {"Hard", TriggerMode::hard}, {"VeryHard", TriggerMode::very_hard},
        {"Hardest", TriggerMode::hardest}, {"Rigid", TriggerMode::rigid},
        {"VibrateTrigger", TriggerMode::vibrate_trigger}, {"Choppy", TriggerMode::choppy},
        {"Medium", TriggerMode::medium}, {"VibrateTriggerPulse", TriggerMode::vibrate_trigger_pulse},
        {"CustomTriggerValue", TriggerMode::custom_trigger_value}, {"Resistance", TriggerMode::resistance},
        {"Bow", TriggerMode::bow}, {"Galloping", TriggerMode::galloping},
        {"SemiAutomaticGun", TriggerMode::semi_automatic_gun}, {"AutomaticGun", TriggerMode::automatic_gun},
        {"Machine", TriggerMode::machine},
    };
    for (const auto& [name, mode] : names)
        if (equalsIgnoreCase(v.text, name)) { out = mode; return true; }
    return false;
}

bool parseCustomMode(const JsonValue& v, int& out) {
    if (asInt(v, out)) return out >= 0 && out <= 8;
    if (v.kind != JsonValue::Kind::string) return false;
    static constexpr const char* names[] = {
        "OFF", "Rigid", "RigidA", "RigidB", "RigidAB", "Pulse", "PulseA", "PulseB", "PulseAB"
    };
    for (int i = 0; i < 9; ++i)
        if (equalsIgnoreCase(v.text, names[i])) { out = i; return true; }
    return false;
}

uint8_t dsxMicLedToFirmware(const JsonValue& v, bool& ok) {
    ok = true;
    int n = -1;
    if (asInt(v, n)) {
        // DSX MicLEDMode: 0=On, 1=Pulse, 2=Off -> DualSense firmware: 0=Off, 1=On, 2=Pulse.
        if (n == 0) return 1;
        if (n == 1) return 2;
        if (n == 2) return 0;
        ok = false;
        return 0;
    }
    if (v.kind == JsonValue::Kind::string) {
        if (equalsIgnoreCase(v.text, "On")) return 1;
        if (equalsIgnoreCase(v.text, "Pulse")) return 2;
        if (equalsIgnoreCase(v.text, "Off")) return 0;
    }
    ok = false;
    return 0;
}

uint8_t dsxPlayerNewToMask(const JsonValue& v, bool& ok) {
    ok = true;
    int n = -1;
    if (asInt(v, n)) {
        switch (n) {
        case 0: return 0x04; // One
        case 1: return 0x0A; // Two
        case 2: return 0x15; // Three
        case 3: return 0x1B; // Four
        case 4: return 0x1F; // Five
        case 5: return 0x00; // AllOff
        default: ok = false; return 0;
        }
    }
    if (v.kind == JsonValue::Kind::string) {
        if (equalsIgnoreCase(v.text, "One")) return 0x04;
        if (equalsIgnoreCase(v.text, "Two")) return 0x0A;
        if (equalsIgnoreCase(v.text, "Three")) return 0x15;
        if (equalsIgnoreCase(v.text, "Four")) return 0x1B;
        if (equalsIgnoreCase(v.text, "Five")) return 0x1F;
        if (equalsIgnoreCase(v.text, "AllOff")) return 0x00;
    }
    ok = false;
    return 0;
}

} // namespace

std::string normalizeMacKey(std::string_view text) {
    if (text.size() >= 10 && equalsIgnoreCase(text.substr(0, 10), "bluetooth:"))
        text.remove_prefix(10);
    std::string out;
    out.reserve(12);
    for (char c : text) {
        if (c == ':' || c == '-' || c == ' ') continue;
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return {};
        out.push_back(c);
    }
    if (out.size() != 12) return {};
    if (out == "000000000000") return {};
    return out;
}

std::string normalizeMacKey(std::wstring_view text) {
    std::string ascii;
    ascii.reserve(text.size());
    for (wchar_t c : text) {
        if (c > 0x7f) return {};
        ascii.push_back(static_cast<char>(c));
    }
    return normalizeMacKey(ascii);
}

std::string formatColorSetting(uint32_t value) {
    if (value == color_off) return "off";
    if (value == color_auto) return "auto";
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%06x", value & 0xFFFFFFu);
    return buf;
}

bool parseColorSetting(std::string_view text, uint32_t& out) {
    if (equalsIgnoreCase(text, "auto")) { out = color_auto; return true; }
    if (equalsIgnoreCase(text, "off")) { out = color_off; return true; }
    if (!text.empty() && text[0] == '#') text.remove_prefix(1);
    if (text.size() != 6) return false;
    uint32_t value = 0;
    for (char c : text) {
        const int d = hexNibble(c);
        if (d < 0) return false;
        value = (value << 4) | static_cast<uint32_t>(d);
    }
    // 000000 means LEDs off rather than auto.
    out = value == 0 ? color_off : value;
    return true;
}

std::array<uint8_t, 11> encodeTriggerEffect(TriggerMode mode, std::span<const int> params) {
    std::array<uint8_t, 11> block{};
    const auto p = [&](size_t i, int fallback = 0) { return i < params.size() ? params[i] : fallback; };

    switch (mode) {
    case TriggerMode::normal:
        block[0] = 0x05;
        return block;
    case TriggerMode::gamecube:
        block[0] = 0x02; block[1] = 0x90; block[2] = 0xA0; block[3] = 0xFF;
        return block;
    case TriggerMode::very_soft:
        block[0] = 0x02; block[1] = 0x70; block[2] = 0xA0; block[3] = 0xFF;
        return block;
    case TriggerMode::soft:
        block[0] = 0x02; block[1] = 0x50; block[2] = 0xA0; block[3] = 0xFF;
        return block;
    case TriggerMode::medium:
        block[0] = 0x02; block[1] = 0x30; block[2] = 0xA0; block[3] = 0xFF;
        return block;
    case TriggerMode::hard:
        block[0] = 0x01; block[1] = 0x20; block[2] = 0xA0;
        return block;
    case TriggerMode::very_hard:
        block[0] = 0x01; block[1] = 0x10; block[2] = 0xD0;
        return block;
    case TriggerMode::hardest:
    case TriggerMode::rigid:
        block[0] = 0x01; block[1] = 0x00; block[2] = 0xFF;
        return block;
    case TriggerMode::vibrate_trigger: {
        const int freq = std::clamp(p(0, 10), 0, 255);
        if (freq == 0) { block[0] = 0x05; return block; }
        block[0] = 0x06; block[1] = static_cast<uint8_t>(freq); block[2] = 0xFF; block[3] = 0x00;
        return block;
    }
    case TriggerMode::choppy: {
        block[0] = 0x21;
        const uint16_t zones = 0x0155u; // Alternating zones 0,2,4,6,8.
        block[1] = static_cast<uint8_t>(zones & 0xffu);
        block[2] = static_cast<uint8_t>((zones >> 8) & 0xffu);
        uint32_t forces = 0;
        for (int i = 0; i < 10; i += 2) forces |= 5u << (3 * i);
        for (int i = 0; i < 4; ++i) block[3 + i] = static_cast<uint8_t>(forces >> (8 * i));
        return block;
    }
    case TriggerMode::vibrate_trigger_pulse:
        block[0] = 0x06; block[1] = 0x0A; block[2] = 0xFF; block[3] = 0x28;
        return block;
    case TriggerMode::custom_trigger_value: {
        static constexpr uint8_t custom_opcodes[9] = {0x05, 0x01, 0x21, 0x02, 0x22, 0x06, 0x25, 0x26, 0x27};
        const int cm = std::clamp(p(0, 0), 0, 8);
        block[0] = custom_opcodes[cm];
        if (cm == 0) return block;
        for (size_t i = 0; i < 7 && i + 1 < params.size(); ++i)
            block[1 + i] = static_cast<uint8_t>(std::clamp(params[1 + i], 0, 255));
        return block;
    }
    case TriggerMode::resistance: {
        const int start = std::clamp(p(0, 0), 0, 9);
        const int force = std::clamp(p(1, 0), 0, 8);
        if (force <= 0) { block[0] = 0x05; return block; }
        block[0] = 0x21;
        uint16_t zones = 0;
        uint32_t forces = 0;
        const uint32_t f = static_cast<uint32_t>(force - 1);
        for (int i = start; i < 10; ++i) {
            zones |= static_cast<uint16_t>(1u << i);
            forces |= f << (3 * i);
        }
        block[1] = static_cast<uint8_t>(zones & 0xffu);
        block[2] = static_cast<uint8_t>((zones >> 8) & 0xffu);
        for (int i = 0; i < 4; ++i) block[3 + i] = static_cast<uint8_t>(forces >> (8 * i));
        return block;
    }
    case TriggerMode::bow: {
        int start = std::clamp(p(0, 0), 0, 7);
        int end = std::clamp(p(1, start + 1), start + 1, 8);
        const int force = std::clamp(p(2, 0), 0, 8);
        const int snap = std::clamp(p(3, 0), 0, 8);
        if (force <= 0 && snap <= 0) { block[0] = 0x05; return block; }
        const uint16_t zones = static_cast<uint16_t>((1u << start) | (1u << end));
        block[0] = 0x22;
        block[1] = static_cast<uint8_t>(zones & 0xffu);
        block[2] = static_cast<uint8_t>((zones >> 8) & 0xffu);
        const uint8_t f = static_cast<uint8_t>(std::max(force, 1) - 1) & 7u;
        const uint8_t s = static_cast<uint8_t>(std::max(snap, 1) - 1) & 7u;
        block[3] = static_cast<uint8_t>(f | (s << 3));
        return block;
    }
    case TriggerMode::galloping: {
        const int start = std::clamp(p(0, 0), 0, 8);
        const int end = std::clamp(p(1, std::min(start + 1, 9)), std::min(start + 1, 9), 9);
        const int first_foot = std::clamp(p(2, 0), 0, 6);
        const int second_foot = std::clamp(p(3, first_foot + 1), first_foot + 1, 7);
        const int freq = std::clamp(p(4, 0), 0, 255);
        if (freq <= 0) { block[0] = 0x05; return block; }
        const uint16_t zones = static_cast<uint16_t>((1u << start) | (1u << end));
        block[0] = 0x23;
        block[1] = static_cast<uint8_t>(zones & 0xffu);
        block[2] = static_cast<uint8_t>((zones >> 8) & 0xffu);
        block[3] = static_cast<uint8_t>((first_foot & 7) | ((second_foot & 7) << 3));
        block[4] = static_cast<uint8_t>(freq);
        return block;
    }
    case TriggerMode::semi_automatic_gun: {
        const int start = std::clamp(p(0, 2), 2, 7);
        const int end = std::clamp(p(1, start + 1), start + 1, 8);
        const int force = std::clamp(p(2, 0), 0, 8);
        if (force <= 0) { block[0] = 0x05; return block; }
        const uint16_t zones = static_cast<uint16_t>((1u << start) | (1u << end));
        block[0] = 0x25;
        block[1] = static_cast<uint8_t>(zones & 0xffu);
        block[2] = static_cast<uint8_t>((zones >> 8) & 0xffu);
        block[3] = static_cast<uint8_t>((force - 1) & 7);
        return block;
    }
    case TriggerMode::automatic_gun: {
        const int start = std::clamp(p(0, 0), 0, 9);
        const int strength = std::clamp(p(1, 0), 0, 8);
        const int freq = std::clamp(p(2, 0), 0, 255);
        if (strength <= 0 || freq <= 0) { block[0] = 0x05; return block; }
        block[0] = 0x26;
        uint16_t zones = 0;
        uint32_t amplitudes = 0;
        const uint32_t a = static_cast<uint32_t>(strength - 1);
        for (int i = start; i < 10; ++i) {
            zones |= static_cast<uint16_t>(1u << i);
            amplitudes |= a << (3 * i);
        }
        block[1] = static_cast<uint8_t>(zones & 0xffu);
        block[2] = static_cast<uint8_t>((zones >> 8) & 0xffu);
        for (int i = 0; i < 4; ++i) block[3 + i] = static_cast<uint8_t>(amplitudes >> (8 * i));
        block[9] = static_cast<uint8_t>(freq);
        return block;
    }
    case TriggerMode::machine: {
        const int start = std::clamp(p(0, 0), 0, 8);
        const int end = std::clamp(p(1, std::min(start + 1, 9)), std::min(start + 1, 9), 9);
        const int strength_a = std::clamp(p(2, 0), 0, 7);
        const int strength_b = std::clamp(p(3, 0), 0, 7);
        const int freq = std::clamp(p(4, 0), 0, 255);
        const int period = std::clamp(p(5, 0), 0, 20);
        if (freq <= 0) { block[0] = 0x05; return block; }
        const uint16_t zones = static_cast<uint16_t>((1u << start) | (1u << end));
        block[0] = 0x27;
        block[1] = static_cast<uint8_t>(zones & 0xffu);
        block[2] = static_cast<uint8_t>((zones >> 8) & 0xffu);
        block[3] = static_cast<uint8_t>((strength_a & 7) | ((strength_b & 7) << 3));
        block[4] = static_cast<uint8_t>(freq);
        block[5] = static_cast<uint8_t>(period);
        return block;
    }
    }
    block[0] = 0x05;
    return block;
}

DsxPacket parseDsxPacket(std::string_view json) {
    DsxPacket result;
    if (json.empty() || json.size() > 65536) return result;
    JsonReader reader{json};
    JsonValue root;
    if (!reader.parseValue(root) || root.kind != JsonValue::Kind::object) return result;
    const JsonValue* list = root.findCI("instructions");
    if (!list || list->kind != JsonValue::Kind::array) return result;
    result.valid = true;
    for (const auto& item : list->items) {
        if (item.kind != JsonValue::Kind::object) continue;
        const JsonValue* type_val = item.findCI("type");
        if (!type_val) continue;
        DsxInstructionKind kind{};
        if (!parseInstructionKind(*type_val, kind)) continue;
        if (kind == DsxInstructionKind::get_status) {
            result.status_requested = true;
            continue;
        }
        const JsonValue* params_val = item.findCI("parameters");
        if (!params_val || params_val->kind != JsonValue::Kind::array || params_val->items.empty()) continue;
        const auto& params = params_val->items;
        int controller_index = 0;
        if (!asInt(params[0], controller_index) || controller_index < 0 || controller_index > 7) continue;

        DsxInstruction instr;
        instr.kind = kind;
        instr.controller_index = controller_index;

        switch (kind) {
        case DsxInstructionKind::trigger_update: {
            if (params.size() < 3) continue;
            TriggerSide side{};
            TriggerMode mode{};
            if (!parseTriggerSide(params[1], side) || !parseTriggerMode(params[2], mode)) continue;
            instr.side = side;
            std::vector<int> mode_params;
            for (size_t i = 3; i < params.size(); ++i) {
                int v = 0;
                if (mode == TriggerMode::custom_trigger_value && i == 3) {
                    if (!parseCustomMode(params[i], v)) v = 0;
                } else if (mode == TriggerMode::machine && i == 8 && params[i].kind == JsonValue::Kind::number &&
                           (params[i].is_float || params[i].number <= 2.0)) {
                    v = static_cast<int>(std::lround(std::clamp(params[i].number, 0.0, 2.0) * 10.0));
                } else {
                    asInt(params[i], v);
                }
                mode_params.push_back(v);
            }
            instr.trigger_block = encodeTriggerEffect(mode, mode_params);
            result.instructions.push_back(instr);
            break;
        }
        case DsxInstructionKind::rgb_update: {
            if (params.size() < 4) continue;
            int r = 0, g = 0, b = 0, brightness = 255;
            if (!asInt(params[1], r) || !asInt(params[2], g) || !asInt(params[3], b)) continue;
            if (params.size() >= 5 && asInt(params[4], brightness)) {
                brightness = std::clamp(brightness, 0, 255);
                r = r * brightness / 255;
                g = g * brightness / 255;
                b = b * brightness / 255;
            }
            instr.r = static_cast<uint8_t>(std::clamp(r, 0, 255));
            instr.g = static_cast<uint8_t>(std::clamp(g, 0, 255));
            instr.b = static_cast<uint8_t>(std::clamp(b, 0, 255));
            result.instructions.push_back(instr);
            break;
        }
        case DsxInstructionKind::player_led: {
            if (params.size() < 6) continue;
            uint8_t mask = 0;
            for (size_t i = 0; i < 5; ++i) {
                bool on = false;
                if (asBool(params[1 + i], on) && on) mask |= static_cast<uint8_t>(1u << i);
            }
            instr.player_leds = mask;
            result.instructions.push_back(instr);
            break;
        }
        case DsxInstructionKind::player_led_new: {
            if (params.size() < 2) continue;
            bool ok = false;
            instr.player_leds = dsxPlayerNewToMask(params[1], ok);
            if (ok) result.instructions.push_back(instr);
            break;
        }
        case DsxInstructionKind::mic_led: {
            if (params.size() < 2) continue;
            bool ok = false;
            instr.mic_led = dsxMicLedToFirmware(params[1], ok);
            if (ok) result.instructions.push_back(instr);
            break;
        }
        case DsxInstructionKind::trigger_threshold: {
            if (params.size() < 3) continue;
            TriggerSide side{};
            int threshold = 0;
            if (!parseTriggerSide(params[1], side) || !asInt(params[2], threshold)) continue;
            instr.side = side;
            instr.threshold = static_cast<uint8_t>(std::clamp(threshold, 0, 255));
            result.instructions.push_back(instr);
            break;
        }
        case DsxInstructionKind::reset_to_user:
            result.instructions.push_back(instr);
            break;
        case DsxInstructionKind::get_status:
            break;
        }
    }
    return result;
}

std::string buildDsxStatusReply(bool connected, int battery_percent, int device_count) {
    battery_percent = std::clamp(battery_percent, 0, 100);
    device_count = std::clamp(device_count, 0, 4);
    std::string devices = "[";
    for (int i = 0; i < device_count; ++i) {
        if (i) devices += ",";
        devices += "{\"Index\":" + std::to_string(i) + ",\"MacAddress\":\"\",\"DeviceType\":1}";
    }
    devices += "]";
    return std::string("{\"Status\":\"DSX Received UDP Instructions\",\"isControllerConnected\":") +
           (connected ? "true" : "false") + ",\"BatteryLevel\":" + std::to_string(battery_percent) +
           ",\"Devices\":" + devices + "}";
}

std::vector<uint8_t> buildHidOutputReport(bool bluetooth, const PadOutputState& state, uint8_t bt_sequence) {
    std::vector<uint8_t> bytes(bluetooth ? 78 : 48, 0);
    bytes[0] = bluetooth ? 0x31 : 0x02;
    const size_t o = bluetooth ? 3 : 1;
    if (bluetooth) {
        bytes[1] = static_cast<uint8_t>((bt_sequence & 0x0fu) << 4);
        bytes[2] = 0x10; // DS_OUTPUT_TAG: HID control output report.
    }
    if (state.set_rumble) {
        bytes[o + 0] |= 0x03; // enable_rumble_emulation | use_rumble_not_haptics
        bytes[o + 2] = state.rumble_right;
        bytes[o + 3] = state.rumble_left;
    }
    if (state.set_right_trigger) {
        bytes[o + 0] |= 0x04;
        std::copy(state.right_trigger.begin(), state.right_trigger.end(), bytes.begin() + static_cast<ptrdiff_t>(o + 10));
    }
    if (state.set_left_trigger) {
        bytes[o + 0] |= 0x08;
        std::copy(state.left_trigger.begin(), state.left_trigger.end(), bytes.begin() + static_cast<ptrdiff_t>(o + 21));
    }
    if (state.set_mic_led) {
        bytes[o + 1] |= 0x01;
        bytes[o + 8] = state.mic_led;
    }
    if (state.set_led) {
        bytes[o + 1] |= 0x04;
        bytes[o + 44] = state.led_r;
        bytes[o + 45] = state.led_g;
        bytes[o + 46] = state.led_b;
    }
    if (state.set_player_leds) {
        bytes[o + 1] |= 0x10;
        bytes[o + 43] = static_cast<uint8_t>((state.player_leds & 0x1fu) | 0x20u); // Instant LED update.
    }
    if (bluetooth) {
        const uint32_t crc = crc32BtOutput(std::span<const uint8_t>(bytes).first(74));
        for (int i = 0; i < 4; ++i) bytes[74 + i] = static_cast<uint8_t>(crc >> (8 * i));
    }
    return bytes;
}

bool PadOverlay::applyDsx(const DsxInstruction& instr) {
    switch (instr.kind) {
    case DsxInstructionKind::trigger_update:
        if (instr.side == TriggerSide::left) {
            if (dsx_left_trigger && dsx_left_block == instr.trigger_block) return false;
            dsx_left_trigger = true;
            dsx_left_block = instr.trigger_block;
            return true;
        }
        if (instr.side == TriggerSide::right) {
            if (dsx_right_trigger && dsx_right_block == instr.trigger_block) return false;
            dsx_right_trigger = true;
            dsx_right_block = instr.trigger_block;
            return true;
        }
        return false;
    case DsxInstructionKind::rgb_update:
        if (dsx_led && dsx_r == instr.r && dsx_g == instr.g && dsx_b == instr.b) return false;
        dsx_led = true;
        dsx_r = instr.r; dsx_g = instr.g; dsx_b = instr.b;
        return true;
    case DsxInstructionKind::player_led:
    case DsxInstructionKind::player_led_new:
        if (dsx_player_leds && dsx_player_mask == instr.player_leds) return false;
        dsx_player_leds = true;
        dsx_player_mask = instr.player_leds;
        return true;
    case DsxInstructionKind::mic_led:
        if (dsx_mic_led && dsx_mic_mode == instr.mic_led) return false;
        dsx_mic_led = true;
        dsx_mic_mode = instr.mic_led;
        return true;
    case DsxInstructionKind::reset_to_user: {
        const bool had = hasDsx();
        clearDsx();
        return had;
    }
    default:
        return false;
    }
}

PadOutputState PadOverlay::composeOutput(bool release_triggers) const {
    PadOutputState out;
    if (dsx_left_trigger) {
        out.set_left_trigger = true;
        out.left_trigger = dsx_left_block;
    } else if (release_triggers) {
        out.set_left_trigger = true;
        out.left_trigger[0] = 0x05;
    }
    if (dsx_right_trigger) {
        out.set_right_trigger = true;
        out.right_trigger = dsx_right_block;
    } else if (release_triggers) {
        out.set_right_trigger = true;
        out.right_trigger[0] = 0x05;
    }
    if (dsx_led) {
        out.set_led = true;
        out.led_r = dsx_r; out.led_g = dsx_g; out.led_b = dsx_b;
    } else if (has_user_led) {
        out.set_led = true;
        out.led_r = user_r; out.led_g = user_g; out.led_b = user_b;
    }
    if (dsx_player_leds) {
        out.set_player_leds = true;
        out.player_leds = dsx_player_mask;
    } else if (has_user_player_leds) {
        out.set_player_leds = true;
        out.player_leds = user_player_leds;
    }
    if (dsx_mic_led) {
        out.set_mic_led = true;
        out.mic_led = dsx_mic_mode;
    }
    return out;
}

void applyOverlayToDsState(std::span<uint8_t, 47> data, const PadOverlay& overlay,
                           bool game_owns_led, bool game_owns_player_leds, bool release_dsx_triggers) {
    if (overlay.dsx_right_trigger) {
        data[0] |= 0x04;
        std::copy(overlay.dsx_right_block.begin(), overlay.dsx_right_block.end(), data.begin() + 10);
    } else if (release_dsx_triggers && (!(data[0] & 0x04) || !data[10])) {
        data[0] |= 0x04;
        std::fill(data.begin() + 10, data.begin() + 21, 0);
        data[10] = 0x05;
    }
    if (overlay.dsx_left_trigger) {
        data[0] |= 0x08;
        std::copy(overlay.dsx_left_block.begin(), overlay.dsx_left_block.end(), data.begin() + 21);
    } else if (release_dsx_triggers && (!(data[0] & 0x08) || !data[21])) {
        data[0] |= 0x08;
        std::fill(data.begin() + 21, data.begin() + 32, 0);
        data[21] = 0x05;
    }
    if (overlay.dsx_led) {
        data[1] |= 0x04;
        data[44] = overlay.dsx_r;
        data[45] = overlay.dsx_g;
        data[46] = overlay.dsx_b;
    } else if (overlay.has_user_led && !game_owns_led) {
        data[1] |= 0x04;
        data[44] = overlay.user_r;
        data[45] = overlay.user_g;
        data[46] = overlay.user_b;
    }
    if (overlay.dsx_player_leds) {
        data[1] |= 0x10;
        data[43] = static_cast<uint8_t>((overlay.dsx_player_mask & 0x1fu) | 0x20u);
    } else if (overlay.has_user_player_leds && !game_owns_player_leds) {
        data[1] |= 0x10;
        data[43] = static_cast<uint8_t>((overlay.user_player_leds & 0x1fu) | 0x20u);
    }
    if (overlay.dsx_mic_led) {
        data[1] |= 0x01;
        data[8] = overlay.dsx_mic_mode;
    }
}

std::string hexEncode(std::span<const uint8_t> bytes) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (uint8_t b : bytes) {
        out.push_back(digits[b >> 4]);
        out.push_back(digits[b & 0x0fu]);
    }
    return out;
}

bool hexDecode(std::string_view hex, std::span<uint8_t> out) {
    if (hex.size() != out.size() * 2) return false;
    for (size_t i = 0; i < out.size(); ++i) {
        const int hi = hexNibble(hex[i * 2]);
        const int lo = hexNibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

}
