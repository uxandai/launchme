#include "bridge_protocol.hpp"
#include "dualsense_effects.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>

namespace dualsense_bridge_protocol {
namespace {

struct Reader {
    std::string_view text;
    size_t at = 0;
    void spaces() { while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n')) ++at; }
    bool take(char c) { spaces(); if (at < text.size() && text[at] == c) { ++at; return true; } return false; }
    bool string(std::string& out) {
        spaces();
        if (at >= text.size() || text[at] != '"') return false;
        ++at;
        out.clear();
        while (at < text.size()) {
            const char c = text[at++];
            if (c == '"') return true;
            if (c != '\\') { out.push_back(c); continue; }
            if (at >= text.size()) return false;
            const char e = text[at++];
            switch (e) {
                case '"': case '\\': case '/': out.push_back(e); break;
                case 'n': out.push_back('\n'); break;
                case 't': out.push_back('\t'); break;
                case 'r': out.push_back('\r'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'u': {
                    // Only the field names and "cmd" values matter here: keep ASCII, drop the rest.
                    if (at + 4 > text.size()) return false;
                    unsigned value = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char h = text[at++];
                        value <<= 4;
                        if (h >= '0' && h <= '9') value |= unsigned(h - '0');
                        else if (h >= 'a' && h <= 'f') value |= unsigned(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') value |= unsigned(h - 'A' + 10);
                        else return false;
                    }
                    if (value < 0x80) out.push_back(char(value));
                    break;
                }
                default: return false;
            }
        }
        return false;
    }
};

enum class Kind { none, string, boolean, integer };
struct Value { Kind kind = Kind::none; std::string text; bool flag = false; long long number = 0; };

bool value(Reader& reader, Value& out) {
    reader.spaces();
    if (reader.at >= reader.text.size()) return false;
    const char c = reader.text[reader.at];
    if (c == '"') { out.kind = Kind::string; return reader.string(out.text); }
    const auto word = [&](std::string_view w) {
        if (reader.text.substr(reader.at, w.size()) != w) return false;
        reader.at += w.size();
        return true;
    };
    if (word("true")) { out.kind = Kind::boolean; out.flag = true; return true; }
    if (word("false")) { out.kind = Kind::boolean; out.flag = false; return true; }
    if (c == '-' || (c >= '0' && c <= '9')) {
        bool negative = false;
        if (c == '-') { negative = true; ++reader.at; }
        size_t digits = 0;
        long long number = 0;
        while (reader.at < reader.text.size() && std::isdigit(static_cast<unsigned char>(reader.text[reader.at]))) {
            if (++digits > 12) return false;
            number = number * 10 + (reader.text[reader.at++] - '0');
        }
        if (!digits) return false;
        // A fraction or exponent is not an integer setting.
        if (reader.at < reader.text.size() && (reader.text[reader.at] == '.' || reader.text[reader.at] == 'e' || reader.text[reader.at] == 'E'))
            return false;
        out.kind = Kind::integer;
        out.number = negative ? -number : number;
        return true;
    }
    return false;
}

}

Command parseCommand(std::string_view line) {
    Reader reader{line};
    Command command;
    if (!reader.take('{')) return {};
    std::string cmd;
    if (!reader.take('}')) {
        do {
            std::string key;
            Value field;
            if (!reader.string(key) || !reader.take(':') || !value(reader, field)) return {};
            if (key == "cmd") {
                if (field.kind != Kind::string) return {};
                cmd = field.text;
            } else if (key == "mac") {
                if (field.kind != Kind::string) return {};
                command.mac = field.text;
            } else if (key == "effect" || key == "serial") {
                if (field.kind != Kind::integer || field.number < 0 || field.number > 2147483647) return {};
                (key == "effect" ? command.effect : command.serial) = int(field.number);
            } else if (key == "speaker" || key == "mic") {
                if (field.kind != Kind::boolean) return {};
                (key == "speaker" ? command.speaker : command.mic) = field.flag;
            } else if (key == "haptics_gain" || key == "speaker_volume") {
                if (field.kind != Kind::integer) return {};
                const int limit = key == "haptics_gain" ? 300 : 255;
                (key == "haptics_gain" ? command.haptics_gain : command.speaker_volume) =
                    int(std::clamp<long long>(field.number, 0, limit));
            } else if (key == "r" || key == "g" || key == "b") {
                if (field.kind != Kind::integer) return {};
                const int clamped = int(std::clamp<long long>(field.number, 0, 255));
                if (key == "r") command.r = clamped;
                else if (key == "g") command.g = clamped;
                else command.b = clamped;
            } else if (key == "player_leds") {
                if (field.kind != Kind::integer) return {};
                command.player_leds = int(std::clamp<long long>(field.number, 0, 31));
            } else if (key == "mic_led") {
                if (field.kind != Kind::integer) return {};
                command.mic_led = int(std::clamp<long long>(field.number, 0, 2));
            } else if (key == "left" || key == "right") {
                if (field.kind != Kind::string) return {};
                std::array<uint8_t, 11> block{};
                if (!dualsense_effects::hexDecode(field.text, block)) return {};
                (key == "left" ? command.left_trigger : command.right_trigger) = block;
            } else if (key == "clear" || key == "reset_game") {
                if (field.kind != Kind::boolean) return {};
                (key == "clear" ? command.clear : command.reset_game) = field.flag;
            }
        } while (reader.take(','));
        if (!reader.take('}')) return {};
    }
    reader.spaces();
    if (reader.at != line.size()) return {};
    if (cmd == "configure") command.kind = CommandKind::configure;
    else if (cmd == "test" && !command.mac.empty() && command.serial > 0 &&
             command.effect >= 0 && command.effect <= 6) command.kind = CommandKind::test;
    else if (cmd == "led" && !command.mac.empty()) command.kind = CommandKind::led;
    else if (cmd == "dsx" && !command.mac.empty()) command.kind = CommandKind::dsx;
    else if (cmd == "scan") command.kind = CommandKind::scan;
    else if (cmd == "shutdown") command.kind = CommandKind::shutdown;
    else return {};
    if (command.kind != CommandKind::configure) {
        command.speaker.reset(); command.mic.reset();
        command.haptics_gain.reset(); command.speaker_volume.reset();
    }
    return command;
}

std::string jsonString(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(c); }
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (u < 0x20) { char buffer[8]; std::snprintf(buffer, sizeof buffer, "\\u%04x", u); out += buffer; }
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string readyEvent(std::string_view backend) {
    return "{\"event\":\"ready\",\"backend\":" + jsonString(backend) + "}";
}

std::string padAttachedEvent(std::string_view mac, bool edge, int port) {
    return "{\"event\":\"pad_attached\",\"mac\":" + jsonString(mac) + ",\"model\":" +
           jsonString(edge ? "dualsense_edge" : "dualsense") + ",\"port\":" + std::to_string(port) + "}";
}

std::string padDetachedEvent(std::string_view mac) {
    return "{\"event\":\"pad_detached\",\"mac\":" + jsonString(mac) + "}";
}

std::string errorEvent(std::string_view code, std::string_view detail) {
    return "{\"event\":\"error\",\"code\":" + jsonString(code) + ",\"detail\":" + jsonString(detail) + "}";
}

void gateSpeaker(uint8_t* pcm, size_t bytes, bool speaker, int speaker_volume) {
    const int volume = speaker ? std::clamp(speaker_volume, 0, 255) : 0;
    if (volume == 255) return;
    for (size_t offset = 0; offset + 8 <= bytes; offset += 8) {
        for (size_t channel = 0; channel < 2; ++channel) {
            uint8_t* sample = pcm + offset + channel * 2;
            const auto value = static_cast<int16_t>(static_cast<uint16_t>(sample[0] | (sample[1] << 8)));
            const auto scaled = static_cast<uint16_t>(static_cast<int16_t>(value * volume / 255));
            sample[0] = static_cast<uint8_t>(scaled & 0xff);
            sample[1] = static_cast<uint8_t>(scaled >> 8);
        }
    }
}

void apply(LiveSettings& settings, const Command& command) {
    if (command.kind != CommandKind::configure) return;
    if (command.speaker) settings.speaker = *command.speaker;
    if (command.mic) settings.mic = *command.mic;
    if (command.haptics_gain) settings.haptics_gain = *command.haptics_gain;
    if (command.speaker_volume) settings.speaker_volume = *command.speaker_volume;
}

uint8_t BufferTuner::observe(int64_t gap_us) {
    // Samples at 3 kHz the pad must hold to ride out this gap (rounded up), with 2 ms to spare.
    const int64_t covered_us = std::clamp<int64_t>(gap_us, 0, 85000) + 2000;
    needs_[next_] = static_cast<uint8_t>(std::min<int64_t>(255, (covered_us * 3 + 999) / 1000));
    next_ = (next_ + 1) % window;
    filled_ = std::min(filled_ + 1, window);
    if (filled_ < 3) return length_;
    // The third-largest need in the window: the two worst gaps may be late, no more.
    uint8_t first = 0, second = 0, third = 0;
    for (size_t i = 0; i < filled_; ++i) {
        const uint8_t need = needs_[i];
        if (need > first) { third = second; second = first; first = need; }
        else if (need > second) { third = second; second = need; }
        else if (need > third) third = need;
    }
    length_ = static_cast<uint8_t>(std::clamp<int>(third, min_length, max_length));
    return length_;
}

void virtualUsbAddress(std::span<uint8_t> report) {
    // Report 0x09 contains the address in little-endian order, bytes 1..6.
    if (report.size() < 7 || report[0] != 0x09) return;
    report[6] ^= 0x02; // Toggle the local address bit. Preserve uniqueness across controllers.
}

std::array<uint16_t, 256> hidReportSizes(std::span<const uint8_t> descriptor, HidReportKind kind) {
    // Short items only (long items are skipped): global Report Size / Report Count / Report ID (with Push and
    // Pop), and the Input / Output / Feature main items that add size * count bits to the current ID.
    struct Globals { uint32_t size = 0, count = 0; uint8_t id = 0; };
    Globals globals;
    std::array<Globals, 8> stack{};
    size_t depth = 0;
    std::array<uint32_t, 256> bits{};
    bool ids = false;
    const uint8_t wanted = kind == HidReportKind::input ? 0x80 : kind == HidReportKind::output ? 0x90 : 0xb0;
    for (size_t at = 0; at < descriptor.size();) {
        const uint8_t prefix = descriptor[at];
        if (prefix == 0xfe) { // Long item: size in the next byte.
            if (at + 1 >= descriptor.size()) break;
            at += 3 + descriptor[at + 1];
            continue;
        }
        const size_t length = (prefix & 0x03) == 3 ? 4 : (prefix & 0x03);
        if (at + 1 + length > descriptor.size()) break;
        uint32_t value = 0;
        for (size_t i = 0; i < length; ++i) value |= static_cast<uint32_t>(descriptor[at + 1 + i]) << (8 * i);
        switch (prefix & 0xfc) {
            case 0x74: globals.size = value; break;
            case 0x94: globals.count = value; break;
            case 0x84: globals.id = static_cast<uint8_t>(value); ids = true; break;
            case 0xa4: if (depth < stack.size()) stack[depth++] = globals; break;
            case 0xb4: if (depth > 0) globals = stack[--depth]; break;
            default:
                if ((prefix & 0xfc) == wanted)
                    bits[globals.id] = static_cast<uint32_t>(std::min<uint64_t>(
                        bits[globals.id] + static_cast<uint64_t>(globals.size) * globals.count, 1u << 20));
                break;
        }
        at += 1 + length;
    }
    std::array<uint16_t, 256> sizes{};
    for (size_t id = 0; id < bits.size(); ++id) {
        if (bits[id] == 0) continue;
        // With report IDs every report carries its ID byte; without, ID 0 is the only one and has none.
        sizes[id] = static_cast<uint16_t>(std::min<uint32_t>((bits[id] + 7) / 8 + (ids ? 1 : 0), 0xffff));
    }
    return sizes;
}

}
