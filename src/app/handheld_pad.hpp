#pragma once
#include "../model/devices.hpp"
#include "../platform/handheld.hpp"

namespace launcher_state {
// Some integrated pads report only an Xbox-compatible XInput name. Use the firmware
// model for the first local pad only, never for a wireless or remote controller.
inline void handheldPad(std::vector<devices::Controller>& pads, bool enabled) {
    if (!enabled) return;
    using devices::Picture;
    static const auto model = handheld::model();
    Picture picture = Picture::none;
    if (model.find("RC72LA") != std::string::npos || model.find("ROG Ally X") != std::string::npos) picture = Picture::rog_ally_x;
    else if (model.find("RC71L") != std::string::npos || model.find("ROG Ally") != std::string::npos) picture = Picture::rog_ally;
    else if (model == "Jupiter" || model == "Galileo" || model.find("Steam Deck") != std::string::npos) picture = Picture::steam_deck;
    if (picture == Picture::none) return;
    for (const auto& pad : pads) if (pad.picture == picture) return;
    for (auto& pad : pads) {
        if (!pad.connected || pad.bluetooth || !pad.bluetooth_id.empty() || pad.usbip) continue;
        if (pad.picture != Picture::xbox && pad.picture != Picture::xbox360 && pad.picture != Picture::generic) continue;
        pad.picture = picture;
        return;
    }
}
}
