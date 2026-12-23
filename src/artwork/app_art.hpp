#pragma once
// The tile of an app in the library (GameSource::app): its mark (app_marks.hpp, else Simple Icons' by its name)
// or the program's own icon, centred on the app's colour, in the shape the view asks for. Drawn in software, so it
// is the same on every system and goes through the artwork cache like a downloaded cover.
#include "cover_cache.hpp"
#include "image_codec.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace app_art {
// The coverage (0-255) of SVG path data in a box of `box` units, filled non-zero, on size x size pixels; empty when unreadable.
std::vector<uint8_t> rasterize(std::string_view path, uint32_t size, float box = 24);
// width x height, the mark's coverage in `ink` on `tone` (0xRRGGBB); a PNG.
std::vector<uint8_t> markTile(std::string_view path, uint32_t tone, uint32_t ink, uint32_t width, uint32_t height);
// The same with a picture (the program's icon) on its own darkened colour.
std::vector<uint8_t> iconTile(const image_codec::Image& icon, uint32_t width, uint32_t height);
// The largest PNG inside a macOS .icns file.
std::vector<uint8_t> icnsPng(const std::vector<uint8_t>& bytes);
// The program's own icon: a Mac bundle's, a Windows program's, a Linux theme's (`id`: its Flatpak ID or command).
std::optional<image_codec::Image> programIcon(const std::filesystem::path& program, const std::string& id);
// One answer of cdn.simpleicons.org: the path and the brand's colour.
struct Remote { std::string path; uint32_t tone = 0; };
std::optional<Remote> parseRemote(std::string_view svg);
// The finished picture for a kind (cover, poster and landscape; nothing for the others).
std::vector<uint8_t> tile(const Game& game, ArtworkKind kind);
} // namespace app_art
