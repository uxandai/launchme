#pragma once
// A scan of what a game came on (LaunchBox's "Cart - Front" and "Disc", box_scans.hpp), made ready for the drawn one: the
// sticker cut out of a cartridge's scan and the colour of its shell, or a disc cropped to its edge.
#include "../ui/media_relief.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace medium_scan {
struct Label {
    std::vector<uint8_t> picture;             // PNG; empty: the scan is not of such a thing.
    std::optional<media_relief::Tint> shell;  // A cartridge's plastic, where it came in several colours.
};
Label label(const std::vector<uint8_t>& scan, media_relief::Shape shape);
std::vector<uint8_t> disc(const std::vector<uint8_t>& scan);
}
