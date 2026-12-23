#pragma once
#include "devices.hpp"
#include "../dualsense_bridge/dualsense_effects.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace devices {
// The service reports aa:bb:cc:dd:ee:ff. Windows uses bluetooth:aabbccddeeff.
inline std::wstring bridgeControllerId(const std::string& mac) {
    std::wstring id = L"bluetooth:";
    for (char c : mac) {
        if (c == ':' || c == '-') continue;
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
        if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return {};
        id += static_cast<wchar_t>(c);
    }
    return id.size() == 22 ? id : std::wstring{};
}

// Stable per-controller key for persisted DualSense colours: prefers the 12-hex hardware MAC
// (shared across USB+, BT+ and plain BT), falling back to a sanitised device id when unavailable.
inline std::string padColorKey(const Controller& pad) {
    if (auto mac = dualsense_effects::normalizeMacKey(pad.bluetooth_id); !mac.empty()) return mac;
    if (auto mac = dualsense_effects::normalizeMacKey(pad.bridge_id); !mac.empty()) return mac;
    std::string fallback;
    fallback.reserve(std::min<size_t>(pad.id.size(), 64));
    for (wchar_t c : pad.id) {
        if (fallback.size() >= 64) break;
        if ((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'_' || c == L'-')
            fallback.push_back(static_cast<char>(c >= L'A' && c <= L'Z' ? c - L'A' + L'a' : c));
    }
    return fallback;
}

// Assigns player slots (1..N) and resolved lightbar colours to connected DualSense pads.
inline void assignDualSenseVisuals(std::vector<Controller>& pads, const std::map<std::string, uint32_t>& colors,
                                   std::optional<uint32_t> game_light = {}) {
    int slot = 0;
    for (auto& pad : pads) {
        pad.player_index = 0;
        pad.led_color.reset();
        if (!pad.connected || !dualSenseFamily(pad.picture)) continue;
        pad.player_index = ++slot;
        const auto key = padColorKey(pad);
        const auto it = colors.find(key);
        const uint32_t configured = it != colors.end() ? it->second : dualsense_effects::color_auto;
        if (dualsense_effects::colorVisible(configured))
            pad.led_color = dualsense_effects::resolveColor(configured, pad.player_index, game_light);
    }
}

// Keep the virtual HID path for live readings, and the Bluetooth address for
// Disconnect. The service alone identifies a single pair. With several USB/IP
// pads, require the pairing report instead of assigning by enumeration order.
inline void mergeBridgedControllers(std::vector<Controller>& pads, const std::set<std::string>& attached) {
    if (attached.empty()) return;
    const auto candidate = [](const Controller& pad) {
        return pad.connected && pad.usbip && (pad.picture == Picture::dualsense || pad.picture == Picture::dualsense_edge);
    };
    const auto count = std::count_if(pads.begin(), pads.end(), candidate);
    if (!count) return;
    std::set<std::wstring> addresses, merged;
    for (const auto& mac : attached)
        if (auto id = bridgeControllerId(mac); !id.empty()) addresses.insert(std::move(id));
    for (auto& usb : pads) {
        if (!candidate(usb)) continue;
        auto id = usb.bridge_id;
        if (id.empty() && count == 1 && addresses.size() == 1) id = *addresses.begin();
        if (!addresses.contains(id) || !merged.insert(id).second) continue;
        usb.connection = L"BT+";
        usb.bluetooth_id = id;
        for (const auto& bt : pads) {
            if (bt.usbip || bt.bluetooth_id != id) continue;
            if (!bt.name.empty()) usb.name = bt.name;
            if (!usb.battery && bt.battery) {
                usb.battery = bt.battery;
                usb.approximate = bt.approximate;
                usb.charging = bt.charging;
            }
            if (!usb.timing.bars) usb.timing = bt.timing;
            break;
        }
    }
    std::erase_if(pads, [&](const Controller& pad) { return !pad.usbip && merged.contains(pad.bluetooth_id); });
}
}
