#pragma once
#include "../model/devices.hpp"

// Ready-made controller icons in two tones (Controllercons, SIL OFL 1.1): what a pad without a photo is shown as.
namespace controller_icons {

struct Icon { const char *primary, *secondary; }; // SVG path data in a box x box square.
inline constexpr float box = 64;
const Icon* find(devices::Picture picture); // nullptr: controller_art draws this family's own shape.

} // namespace controller_icons
