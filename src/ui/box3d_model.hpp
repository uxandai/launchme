#pragma once
// A game's box as a thing: the shape of its case or carton, the unevenness of the film over its print, and the numbers
// the shader (box3d_shader.hpp) needs. The same on every system; box3d_windows.cpp draws it with Direct3D 11,
// src/mac/render/box.mm with Metal.
#include "media_relief.hpp"

#include <cstdint>
#include <vector>

namespace box3d {
enum class Make : uint8_t {
    keep,   // Plastic with a raised rim and a seam, the print behind a loose clear film that runs round the spine.
    jewel,  // A CD case: the print under a thick, flat, clear lid.
    carton, // Printed cardboard, varnished, its edges rubbed white and a corner or two crushed (Pose::wear).
    medium, // What the game came on: a cartridge, a card, a diskette (media_relief.hpp). Its faces: the print, its relief, its materials.
};
struct Pose {
    // In pixels of the frame: its front at rest is `width` x `height`, `depth` its thickness. Turned by `yaw` (positive
    // brings the spine, its left side, to the viewer) and `pitch` (positive tips its top away).
    float width = 0, height = 0, depth = 0;
    float yaw = 0, pitch = 0;
    float eye = 0;         // The camera's distance from the case's middle.
    float corner = 0;      // The front's corners' radius.
    float border = 0;      // The plastic round the print, of the width.
    float plastic[3]{0.08f, 0.08f, 0.09f};
    float clear = 0;       // How much light the plastic lets through (0 black, 1 a clear case).
    float light = 0;       // A slow drift of the lamps (radians).
    float floor = 0;       // The mirror image in the floor (0 none).
    Make make = Make::keep;
    uint32_t seed = 0;     // The game's own creases, and where its carton is worn.
    float wear = 0;        // Of a carton: how much (0 new, 1 a long life on a shelf).
    media_relief::Shape thing = media_relief::Shape::n64; // Of a medium.
    bool operator==(const Pose&) const = default;
};
struct Vertex { float x, y, z, nx, ny, nz, u, v, part; };
// Vertex::part, as the shader knows them.
inline constexpr float part_plastic = 0, part_front = 1, part_back = 2, part_spine = 3, part_lid = 4, part_side = 5;

std::vector<Vertex> shape(const Pose& pose); // Triangles.

// A medium's thickness, millimetres, and its two pictures, BGRA: how its face leans (red across, green down, full scale
// relief_lean) with its hollows' shade (blue), and what it is made of (red the label, green steel, blue magnetic film).
inline constexpr float relief_lean = 1.7f;
float thickness(media_relief::Shape shape);
struct Surface { int width = 0, height = 0; std::vector<uint8_t> relief, material; };
Surface surface(media_relief::Shape shape, int side);
// A carton's crushed corners: which of the eight (1 its right, 2 its foot, 4 its back), how deep and how far round, millimetres.
struct Dent { int corner = 0; float depth = 0, reach = 0; };
std::vector<Dent> dents(const Pose& pose);
// Only its size and make matter to the shape (a carton's wear too): the same for every angle.
bool sameShape(const Pose& a, const Pose& b);

// The film: how it leans (red across, green down, 0.5 flat, full scale film_lean), the grain of paper and dust (blue).
inline constexpr int film_size = 512;
inline constexpr float film_lean = 0.35f;
std::vector<uint8_t> film(uint32_t seed); // film_size², BGRA.

struct Constants {
    float model[16];     // Row vectors: p' = p * model.
    float projection[4]; // x, y: pixels to clip space (with the eye); z, w: depth = z * w' + w.
    float camera[4];     // x: eye; y: the lamps' drift; z: the picture's shift down, in clip space; w: height / width.
    float plastic[4];    // w: clear.
    float look[4];       // x: make; y: border (of the width); z: the film's play; w: a millimetre, of the height.
    float wear[4];       // x: a carton's own number; y: how worn; z, w: its crushed corners (Dent::corner, -1 none).
    float floor[4];      // x: 1 the mirror image; y: where the floor is; z: how far it fades; w: its strength.
};
// The frame round the case: its size and how far above the frame's middle the case stands.
struct Frame { float width = 0, height = 0, lift = 0; };
Frame frame(const Pose& pose);
Constants constants(const Pose& pose, const Frame& frame, bool mirrored);
}
