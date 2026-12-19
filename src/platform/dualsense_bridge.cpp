#include "dualsense_bridge.hpp"
#include "../net/json.hpp"
#include "../dualsense_bridge/dualsense_effects.hpp"
#include "../dualsense_bridge/test_effect.hpp"

#include <algorithm>

namespace dualsense_bridge {

Progress plan(const Status& status, bool windows) {
    Progress progress;
    const auto add = [&](StepKind kind, bool present) {
        Step step; step.kind = kind;
        if (present) step.state = StepState::done;
        progress.steps.push_back(std::move(step));
    };
    if (windows) {
        add(StepKind::usbip, status.driver);
        add(StepKind::hidhide, status.hider);
    } else {
        add(StepKind::system, status.driver);
        add(StepKind::helper, status.hider);
    }
    add(StepKind::start, false);
    return progress;
}

std::string configureCommand(const Settings& settings) {
    // Hand-written in a fixed order: the bridge reads it with the same small parser either way.
    return std::string("{\"cmd\":\"configure\",\"speaker\":") + (settings.speaker ? "true" : "false") +
           ",\"mic\":" + (settings.mic ? "true" : "false") +
           ",\"haptics_gain\":" + std::to_string(std::clamp(settings.haptics_gain, 0, 300)) +
           ",\"speaker_volume\":" + std::to_string(std::clamp(settings.speaker_volume, 0, 255)) + "}";
}

std::string ledCommand(std::string_view mac, uint8_t r, uint8_t g, uint8_t b, int player_leds, bool reset_game) {
    std::string out = "{\"cmd\":\"led\",\"mac\":\"" + std::string(mac) +
        "\",\"r\":" + std::to_string(r) + ",\"g\":" + std::to_string(g) + ",\"b\":" + std::to_string(b);
    if (player_leds >= 0) out += ",\"player_leds\":" + std::to_string(std::clamp(player_leds, 0, 31));
    if (reset_game) out += ",\"reset_game\":true";
    out += "}";
    return out;
}

std::string dsxCommand(std::string_view mac, const DsxBridgeUpdate& update) {
    std::string out = "{\"cmd\":\"dsx\",\"mac\":\"" + std::string(mac) + "\"";
    if (update.clear) {
        out += ",\"clear\":true}";
        return out;
    }
    if (update.rgb)
        out += ",\"r\":" + std::to_string((*update.rgb)[0]) + ",\"g\":" + std::to_string((*update.rgb)[1]) +
               ",\"b\":" + std::to_string((*update.rgb)[2]);
    if (update.player_leds) out += ",\"player_leds\":" + std::to_string(*update.player_leds & 0x1fu);
    if (update.mic_led) out += ",\"mic_led\":" + std::to_string(std::min<int>(*update.mic_led, 2));
    if (update.left_trigger) out += ",\"left\":\"" + dualsense_effects::hexEncode(*update.left_trigger) + "\"";
    if (update.right_trigger) out += ",\"right\":\"" + dualsense_effects::hexEncode(*update.right_trigger) + "\"";
    out += "}";
    return out;
}

Event parseEvent(std::string_view line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.remove_suffix(1);
    Event event;
    const auto value = json::parse(line, 64 * 1024);
    if (!value || value->type != json::Value::Type::object) return event;
    const auto text = [&](std::string_view name) {
        const auto* field = value->get(name);
        return field && field->type == json::Value::Type::string ? field->text : std::string{};
    };
    const auto name = text("event");
    if (name == "ready") {
        event.kind = EventKind::ready;
        event.backend = text("backend");
    } else if (name == "pad_attached" || name == "pad_detached") {
        event.mac = text("mac");
        if (event.mac.empty()) return {};
        event.kind = name == "pad_attached" ? EventKind::pad_attached : EventKind::pad_detached;
        event.model = text("model") == "dualsense_edge" ? Model::dualsense_edge : Model::dualsense;
        if (const auto* port = value->get("port"); port && port->type == json::Value::Type::number) event.port = port->intOr(-1);
    } else if (name == "test_status") {
        const auto number = [&](std::string_view key) {
            const auto* field = value->get(key);
            return field ? field->intOr(-1) : -1;
        };
        event.mac = text("mac");
        event.serial = number("serial");
        event.effect = number("effect");
        if (event.mac.empty() || event.serial <= 0 || event.effect < 0 || event.effect > pad_test::vibration) return {};
        event.remaining = std::clamp(number("remaining"), 0, pad_test::duration(event.effect));
        event.level = std::clamp(number("level"), 0, 100);
        event.left = std::clamp(number("left"), 0, 255);
        event.right = std::clamp(number("right"), 0, 255);
        event.kind = EventKind::test_status;
    } else if (name == "error") {
        event.kind = EventKind::error;
        event.code = text("code");
        event.detail = text("detail");
    }
    return event;
}
}
