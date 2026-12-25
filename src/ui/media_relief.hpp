#pragma once
// The things games came on, as objects: cartridges, game cards and diskettes. Each is a height map in millimetres
// built from its real measures (plates with rounded edges, grooves, recesses) and a material for every point (grained
// plastic, brushed steel, paper, magnetic film); the picture is that surface under a lamp and a pale room. The
// processor does what a pixel shader would, so Direct2D, Impeller and Metal show the same thing.
//
// The label is a hole in `body`: the game's art is drawn first, the body over it and `over` on top (the varnish's
// light and the shadow of the label's frame).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

namespace media_relief {
enum class Shape : uint8_t { n64, snes, nes, gameboy, gba, mega, card, floppy35, floppy525, umd, ds,
                             famicom, atari, gbc, n3ds, vita, cassette, hucard, aes, fds };
inline constexpr int shape_count = 20;
struct Measure { float w, h; };          // Millimetres.
struct Box { float left, top, right, bottom; }; // Millimetres from the top left.
struct Tint { float r, g, b; };          // The shell's plastic, sRGB.

inline Measure measure(Shape shape) {
    switch (shape) {
    case Shape::n64: return {116, 75};
    case Shape::snes: return {128, 88.5f};
    case Shape::nes: return {120, 134};
    case Shape::gameboy: return {57, 65};
    case Shape::gba: return {57, 35};
    case Shape::mega: return {108, 71};
    case Shape::card: return {21.5f, 31};
    case Shape::floppy35: return {90, 94};
    case Shape::umd: return {65, 64.5f};
    case Shape::ds: return {33, 35};
    case Shape::famicom: return {108, 70};
    case Shape::atari: return {81, 100};
    case Shape::gbc: return {57, 65};
    case Shape::n3ds: return {33, 33};
    case Shape::vita: return {22, 31.2f};
    case Shape::cassette: return {100.4f, 63.8f};
    case Shape::hucard: return {54, 84.5f};
    case Shape::aes: return {186, 140};
    case Shape::fds: return {76, 91};
    default: return {133, 133};
    }
}
inline float aspect(Shape shape) { const auto m = measure(shape); return m.w / m.h; }
inline Box label(Shape shape) {
    switch (shape) {
    case Shape::n64: return {27.5f, 6.5f, 88.5f, 61};
    case Shape::snes: return {11.9f, 5, 116.1f, 42.6f};
    case Shape::nes: return {48.5f, 0, 104, 91};
    case Shape::gameboy: return {7.5f, 17, 49.5f, 54};
    case Shape::gba: return {7.5f, 10.6f, 49.5f, 28.8f};
    case Shape::mega: return {17, 5, 91, 53};
    case Shape::card: return {1.6f, 2.2f, 19.9f, 27.4f};
    case Shape::floppy35: return {10, 38.5f, 80, 94};
    case Shape::umd: return {3.2f, 3.2f, 61.8f, 61.8f}; // Its window: the disc shows through it.
    case Shape::ds: return {2.6f, 4.6f, 30.4f, 27.6f};
    case Shape::famicom: return {16, 8, 92, 50};
    case Shape::atari: return {4.6f, 2, 76.4f, 98};
    case Shape::gbc: return {7.5f, 21.5f, 49.5f, 58.2f};
    case Shape::n3ds: return {2.7f, 2.7f, 28.7f, 30.2f};
    case Shape::vita: return {1.9f, 2.6f, 19.5f, 26.4f};
    case Shape::cassette: return {4.6f, 3.4f, 95.8f, 46};
    case Shape::hucard: return {0.5f, 0.5f, 53.5f, 84};
    case Shape::aes: return {49.3f, 0, 136.2f, 58.8f};
    case Shape::fds: return {7, 6, 69, 31.6f};
    default: return {8, 7, 125, 40};
    }
}
inline Tint plastic(Shape shape) {
    switch (shape) {
    case Shape::n64: return {0.62f, 0.63f, 0.65f};
    case Shape::snes: return {0.70f, 0.71f, 0.715f};
    case Shape::nes: return {0.55f, 0.55f, 0.545f};
    case Shape::gameboy: return {0.70f, 0.685f, 0.69f};
    case Shape::gba: return {0.29f, 0.29f, 0.285f};
    case Shape::mega: return {0.115f, 0.115f, 0.12f};
    case Shape::card: return {0.15f, 0.15f, 0.155f};
    case Shape::floppy35: return {0.17f, 0.18f, 0.20f};
    case Shape::umd: return {0.88f, 0.885f, 0.90f};
    case Shape::ds: return {0.30f, 0.30f, 0.31f};
    case Shape::famicom: return {0.93f, 0.72f, 0.10f}; // A Pegasus came in every colour.
    case Shape::atari: return {0.10f, 0.10f, 0.105f};
    case Shape::gbc: return {0.42f, 0.62f, 0.66f};
    case Shape::n3ds: return {0.86f, 0.86f, 0.85f};
    case Shape::vita: return {0.09f, 0.09f, 0.095f};
    case Shape::cassette: return {0.80f, 0.80f, 0.77f};
    case Shape::hucard: return {0.90f, 0.89f, 0.90f};
    case Shape::aes: return {0.085f, 0.085f, 0.09f};
    case Shape::fds: return {0.93f, 0.74f, 0.16f};
    default: return {0.105f, 0.11f, 0.125f};
    }
}

// How much of its side shows when it is looked at a little from below, millimetres.
inline float wall(Shape shape) {
    switch (shape) {
    case Shape::n64: return 3.6f;
    case Shape::snes: return 3.8f;
    case Shape::nes: return 3.4f;
    case Shape::gameboy: return 1.7f;
    case Shape::gba: return 1.5f;
    case Shape::mega: return 3.4f;
    case Shape::card: return 0.75f;
    case Shape::floppy35: return 1.5f;
    case Shape::umd: return 1.9f;
    case Shape::ds: return 1.2f;
    case Shape::famicom: case Shape::atari: return 3.4f;
    case Shape::gbc: return 1.7f;
    case Shape::n3ds: return 1.2f;
    case Shape::vita: return 0.75f;
    case Shape::cassette: return 2.4f;
    case Shape::aes: return 5;
    case Shape::fds: return 1.3f;
    default: return 0.55f;
    }
}
// Round the thing, for its side: the picture is this much larger at each edge.
inline float margin(Shape shape) { return wall(shape) * 1.5f; }

struct Vec { float x, y, z; };
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec unit(Vec v) { const float k = 1 / std::sqrt(std::max(1e-9f, dot(v, v))); return {v.x * k, v.y * k, v.z * k}; }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline float step(float from, float to, float x) { const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f); return t * t * (3 - 2 * t); }

enum Surface : uint8_t { plastic_face, steel, paper, film, hole };
struct Point { float nx = 0, ny = 0; float shade = 1; float grain = 0; float cover = 0; float label = 0; Surface surface = plastic_face; };

// What does not change with the light: made once for a shape.
struct Relief {
    int w = 0, h = 0; // With the margin.
    float scale = 1; // Pixels to a millimetre.
    std::vector<Point> points;
};

namespace detail {
inline float noise(uint32_t x, uint32_t y, uint32_t seed) {
    uint32_t n = x * 374761393u + y * 668265263u + seed * 2246822519u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return static_cast<float>((n ^ (n >> 16)) & 0xFFFF) / 65535.0f - 0.5f;
}
inline float smoothNoise(float x, float y, uint32_t seed) {
    const float fx = std::floor(x), fy = std::floor(y), tx = x - fx, ty = y - fy;
    const auto ix = static_cast<uint32_t>(static_cast<int32_t>(fx)), iy = static_cast<uint32_t>(static_cast<int32_t>(fy));
    const float sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
    return mix(mix(noise(ix, iy, seed), noise(ix + 1, iy, seed), sx), mix(noise(ix, iy + 1, seed), noise(ix + 1, iy + 1, seed), sx), sy);
}
// Distances to a shape's edge, millimetres; inside is negative.
inline float box(float x, float y, Box b, float radius) {
    const float qx = std::abs(x - (b.left + b.right) * 0.5f) - (b.right - b.left) * 0.5f + radius;
    const float qy = std::abs(y - (b.top + b.bottom) * 0.5f) - (b.bottom - b.top) * 0.5f + radius;
    return std::min(std::max(qx, qy), 0.0f) + std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) - radius;
}
inline float disc(float x, float y, float cx, float cy, float radius) { return std::hypot(x - cx, y - cy) - radius; }
inline float arrow(float x, float y, float cx, float cy, float half) { // A triangle pointing down.
    const float ax = std::abs(x - cx), top = cy - half * 0.55f;
    return std::max(top - y, (ax * 1.1f + (y - top) - 1.1f * half) / 1.487f);
}
// Two edges meeting in a rounded corner.
inline float both(float a, float b, float radius) {
    const float k = std::max(0.0f, radius - std::abs(a - b)) / radius;
    return std::max(a, b) + k * k * radius * 0.25f;
}
// A straight side of another shape: how much of a step `soft` wide the point is past.
inline float inside(float distance, float soft) { return step(soft * 0.5f, -soft * 0.5f, distance); }
// A plate's edge: a quarter of a circle, `radius` deep.
inline float rounded(float distance, float radius) {
    const float in = std::clamp(-distance, 0.0f, radius) - radius;
    return std::sqrt(std::max(0.0f, radius * radius - in * in)) - radius;
}
struct Sample { float height = 0; float outline = 1; float label = 1; Surface surface = plastic_face; };

inline Sample n64(float x, float y) {
    Sample s; const auto [w, h] = measure(Shape::n64);
    const float t = (x - w * 0.5f) / (w * 0.5f), wing = std::abs(x - w * 0.5f) - 36.5f;
    // One broad arc along the top; the wings stand a step lower than the middle and round off into the sides.
    const float crown = 7.4f * t * t + 1.3f * step(-0.5f, 0.5f, wing);
    s.outline = both(box(x, y, {0, -30, w, h}, 3.5f), crown - y, 9);
    if (wing > 0) {
        s.outline = std::max(s.outline, box(x, y, {0, -30, w, h - 2.4f}, 5));
        s.outline = std::max(s.outline, -box(x, y, {w * 0.5f + (x < w * 0.5f ? -60.0f : 55.6f), h - 9.5f, w * 0.5f + (x < w * 0.5f ? -55.6f : 60.0f), h + 6}, 0.9f)); // A foot cut away.
    }
    // The shell is a pillow: it falls off towards the arc and, on the wings, towards the sides.
    const float fall = step(20, 0, y - crown), side = step(0, 21.5f, wing);
    s.height = rounded(s.outline, 3.8f) - 2.4f * fall * fall - 2.6f * side * side - 0.9f * step(-0.6f, 0.6f, wing);
    s.height -= 0.8f * inside(std::abs(wing) - 0.2f, 0.5f);                                           // Two seams.
    if (wing > 0) { // The grip at the foot of each wing: a pocket with a soft upper edge.
        const float pocket = box(x, y, {w * 0.5f + (x < w * 0.5f ? -54.0f : 40.5f), 58.5f, w * 0.5f + (x < w * 0.5f ? -40.5f : 54.0f), h + 12}, 3.2f);
        s.height -= 0.75f * inside(pocket, 0.9f);
    }
    const auto l = label(Shape::n64);
    s.label = both(box(x, y, {l.left, -20, l.right, l.bottom}, 3), l.top + crown * 0.95f - y, 5);
    s.height -= 0.42f * inside(s.label - 0.95f, 0.5f);
    if (wing < 0) s.height -= 0.7f * inside(std::abs(y - 67.5f) - 0.2f, 0.5f);                        // The lip over the contacts.
    return s;
}
inline Sample snes(float x, float y) { // The European and Japanese one, after a flat scan.
    Sample s; const auto [w, h] = measure(Shape::snes);
    const float edge = w * 0.5f - std::abs(x - w * 0.5f), wing = 21.6f - edge; // Past the seam: positive.
    s.outline = box(x, y, {0, 0, w, h}, 1.6f);
    s.outline = std::max(s.outline, box(x, y, {0, 0, w, h + 20}, 3.2f));
    float ribs = 9;
    for (int i = 0; i < 5; ++i) ribs = std::min(ribs, box(edge, y, {-3, 6.4f + 4.15f * static_cast<float>(i), 4.6f, 8.6f + 4.15f * static_cast<float>(i)}, 1.0f));
    s.outline = std::max(s.outline, std::min(-(ribs + 0.1f), 1.1f - edge)); // The grips bite into its sides.
    // Its sides roll away from the front, its top a little less.
    const float roll = step(8.5f, 0, edge), top = step(7, 0, y);
    s.height = rounded(s.outline, 1.3f) - 2.6f * roll * roll - 1.0f * top * top;
    s.height -= 0.9f * inside(ribs, 0.6f);
    s.height -= 0.75f * inside(std::abs(wing) - 0.18f, 0.45f);
    s.label = box(x, y, label(Shape::snes), 3.4f);
    if (s.label < 1.6f) s.height = -0.1f;           // The label's bed runs flat over the seams.
    s.height -= 0.40f * inside(s.label - 0.8f, 0.45f);
    // The slot the console's catch slides into: a trough with fine ribs, the middle of it deeper.
    const float trough = box(x, y, {28.6f, 54.4f, 99.4f, 62.4f}, 3.6f), bed = box(x, y, {29.8f, 55.8f, 98.2f, 61.2f}, 2.4f);
    s.height -= 0.55f * inside(trough, 0.7f) + 1.3f * inside(bed, 0.7f);
    if (bed < 0) {
        const float middle = std::abs(x - w * 0.5f) - 12.9f;
        s.height += 0.50f * inside(std::abs(std::fmod(y - 55.0f, 1.12f) - 0.56f) - 0.28f, 0.4f);
        s.height -= 0.40f * inside(middle, 0.4f) + 0.30f * inside(std::abs(middle) - 0.12f, 0.3f);
    }
    for (const float at : {7.8f, w - 7.8f}) { // Its two screws, sunk, with their six-lobed heads.
        const float away = std::hypot(x - at, y - 82.3f), round = std::atan2(y - 82.3f, x - at);
        s.height -= 1.5f * inside(away - 2.6f, 0.4f);
        const float lobes = away - 1.75f - 0.22f * std::cos(6 * round);
        if (away < 2.45f) s.surface = steel;
        s.height += 0.55f * inside(lobes, 0.35f);
    }
    return s;
}
inline Sample nes(float x, float y) {
    Sample s; const auto [w, h] = measure(Shape::nes);
    s.outline = std::min(box(x, y, {0, 0, w, 109}, 1.2f), box(x, y, {6.7f, 0, w - 6.7f, h}, 1.4f));
    s.height = rounded(s.outline, 1.1f);
    const float strip = std::max(18.7f - x, x - 44.5f);
    s.height -= 0.9f * inside(std::abs(strip) - 0.15f, 0.45f);
    if (strip < 0) {
        if (y < 17.5f) s.height -= 2.2f * step(18.2f, 17, y);              // Its deeper top.
        const float row = std::fmod(y + 0.4f, 4.35f) - 2.175f;
        if (y < 120) s.height -= 0.85f * inside(1.72f - std::abs(row), 0.5f); // The ribs.
        s.height -= 0.6f * inside(std::abs(y - 120.6f) - 0.15f, 0.4f);
    }
    s.label = box(x, y, {48.5f, -20, 104, 91}, 1.6f);
    s.height -= 0.42f * inside(s.label - 0.8f, 0.45f);
    s.height -= 0.55f * inside(arrow(x, y, 60, 104, 5.2f), 0.4f);
    for (const float notch : {3.0f, 107.0f}) s.height -= 0.6f * inside(box(x, y, {notch, -1, notch + 10, 1.6f}, 0.4f), 0.4f);
    return s;
}
inline Sample gameboy(float x, float y) {
    Sample s; const auto [w, h] = measure(Shape::gameboy);
    s.outline = std::max(box(x, y, {0, 0, w, h}, 1.6f), -box(x, y, {w - 2.6f, -6, w + 6, 4.6f}, 0.5f)); // The switch's notch.
    for (const float side : {0.0f, w}) s.outline = std::max(s.outline, -box(x, y, {side - 0.7f, 21.5f, side + 0.7f, 23}, 0.2f));
    s.height = rounded(s.outline, 1.0f);
    const float edge = w * 0.5f - std::abs(x - w * 0.5f);
    for (int i = 0; i < 5; ++i) s.height -= 0.75f * inside(std::max(std::abs(y - 6.4f - 2.0f * static_cast<float>(i)) - 0.42f, edge - 5.0f), 0.45f);
    s.height -= 0.55f * inside(box(x, y, {7.2f, 3.6f, 49.8f, 14}, 5.2f), 0.6f);
    s.label = box(x, y, label(Shape::gameboy), 2.2f);
    s.height -= 0.40f * inside(s.label - 0.7f, 0.35f);
    s.height -= 0.34f * inside(std::abs(arrow(x, y, w * 0.5f, 59.6f, 4.2f)) - 0.12f, 0.3f);
    return s;
}
inline Sample gba(float x, float y) {
    Sample s; const auto [w, h] = measure(Shape::gba);
    const float t = (x - w * 0.5f) / (w * 0.5f);
    s.outline = std::min(box(x, y, {0, 1.2f + 0.6f * t * t, w, 9.4f}, 1.5f), box(x, y, {1.6f, 0.9f * t * t, w - 1.6f, h}, 1.4f));
    s.height = rounded(s.outline, 1.1f);
    // A lens cut into its top, over the label.
    const float lens = std::max(disc(x, y, w * 0.5f, 33.5f, 31.6f), 8.6f - y > 0 ? -1.0f : y - 8.6f);
    s.height -= 0.75f * inside(lens, 0.5f) * step(1.6f, 3.4f, y);
    s.label = box(x, y, label(Shape::gba), 1.3f);
    s.height -= 0.36f * inside(s.label - 0.45f, 0.35f);
    s.height -= 0.42f * inside(arrow(x, y, w * 0.5f, 32.2f, 2.7f), 0.3f);
    return s;
}
inline Sample mega(float x, float y) {
    Sample s; const auto [w, h] = measure(Shape::mega);
    s.outline = std::max(box(x, y, {0, 0, w, h + 20}, 13), box(x, y, {0, -20, w, h}, 2));
    if (y > 58) s.outline = std::max(s.outline, box(x, y, {4, -20, w - 4, h}, 2)); // Its foot is narrower.
    s.height = rounded(s.outline, 2.4f);
    const float edge = w * 0.5f - std::abs(x - w * 0.5f);
    for (int i = 0; i < 4; ++i) s.height -= 0.8f * inside(std::max(std::abs(edge - 4.2f - 2.7f * static_cast<float>(i)) - 0.5f, std::abs(y - 34) - 17), 0.6f);
    s.label = box(x, y, label(Shape::mega), 4);
    s.height -= 0.42f * inside(s.label - 0.95f, 0.45f);
    s.height -= 0.6f * inside(std::abs(y - 58) - 0.2f, 0.5f);
    return s;
}
inline Sample card(float x, float y) { // Switch and Switch 2: the same but for the plastic.
    Sample s; const auto [w, h] = measure(Shape::card);
    s.outline = box(x, y, {0, 0, w, h}, 2.0f);
    s.height = rounded(s.outline, 0.42f);
    // The sticker's bed, a step down with walls of its own; the slot over it, for a nail; the arrow that says which way in.
    s.label = box(x, y, label(Shape::card), 0.95f);
    s.height -= 0.30f * inside(s.label - 0.20f, 0.20f);
    s.height -= 0.34f * inside(std::max(box(x, y, {7.4f, 1.35f, 14.1f, 2.9f}, 0.25f), 0.15f - s.label), 0.16f);
    s.height -= 0.36f * inside(arrow(x, y, w * 0.5f, 29.25f, 1.75f), 0.14f);
    return s;
}
inline Sample umd(float x, float y) { // PSP: a small disc for good in a white shell, round above, with two shoulders below.
    Sample s; const auto [w, h] = measure(Shape::umd);
    const float cx = w * 0.5f, cy = 32.5f, away = std::hypot(x - cx, y - cy);
    const float foot = std::hypot(x - cx, y - (h - 78)) - 78; // Its lower edge is a shallow arc.
    const float block = both(box(x, y, {0, cy, w, h + 20}, 0.5f), foot, 4);
    s.outline = std::max(std::min(away - cx, y > cy ? block : 99.0f), foot);
    s.height = rounded(s.outline, 1.4f);
    s.label = away - 29.3f;
    s.height -= 0.55f * inside(away - 30.1f, 0.5f);                                   // The window sits in a step.
    s.height += 0.22f * inside(std::abs(away - 29.7f) - 0.22f, 0.3f);
    for (const float side : {8.6f, w - 8.6f}) s.height -= 0.16f * inside(box(x, y, {side - 4.2f, 53.6f, side + 4.2f, 56.6f}, 1.2f), 0.4f); // The marks.
    return s;
}
inline Sample ds(float x, float y) { // DS and 3DS.
    Sample s; const auto [w, h] = measure(Shape::ds);
    s.outline = box(x, y, {0, 0, w, h}, 1.3f);
    s.outline = std::max(s.outline, -box(x, y, {w - 1.5f, h - 9, w + 4, h + 4}, 0.3f)); // It goes in one way only.
    s.height = rounded(s.outline, 0.6f);
    for (int i = 0; i < 3; ++i) s.height -= 0.24f * inside(box(x, y, {w * 0.5f - 7, 1.0f + 1.05f * static_cast<float>(i), w * 0.5f + 7, 1.5f + 1.05f * static_cast<float>(i)}, 0.2f), 0.2f);
    s.label = box(x, y, label(Shape::ds), 1.0f);
    s.height -= 0.24f * inside(s.label - 0.3f, 0.22f);
    s.height -= 0.34f * inside(arrow(x, y, w * 0.5f, 31.0f, 2.1f), 0.18f);
    return s;
}
inline Sample floppy35(float x, float y) {
    Sample s; const auto [w, h] = measure(Shape::floppy35);
    s.outline = std::max(box(x, y, {0, 0, w, h}, 1.8f), (x - y - (w - 4.6f)) * 0.7071f); // One corner is cut.
    s.height = rounded(s.outline, 0.7f);
    // The bay the shutter slides in, and the shutter: folded steel with a window.
    s.height -= 0.42f * inside(box(x, y, {17, -5, 76.5f, 32.4f}, 1.0f), 0.35f);
    const float shutter = box(x, y, {18, -0.2f, 58, 31.6f}, 0.9f), window = box(x, y, {40.5f, 5.2f, 51.5f, 28.6f}, 0.9f);
    if (shutter < 0.12f) {
        s.height += 0.36f * inside(shutter, 0.24f);
        if (window < 0) { s.height -= 0.36f * inside(window, 0.2f); }
        if (shutter < 0 && window > 0) s.surface = steel;
        s.height -= 0.16f * inside(std::abs(y - 2.2f) - 0.1f, 0.4f); // Where it is folded over the edge.
        s.height -= 0.14f * inside(box(x, y, {22.5f, 5.2f, 34.5f, 28.6f}, 1.4f), 0.5f); // A pressed field.
    }
    // The label's recess runs to the lower edge.
    s.label = box(x, y, {10, 38.5f, 80, h + 20}, 1.6f);
    s.height -= 0.30f * inside(s.label - 0.6f, 0.4f);
    s.label = std::max(s.label, y - (h - 0.5f));
    // The write-protect hole, the grips at its sides and the arrow that says which way in.
    const float tab = box(x, y, {83, 84.5f, 87, 89.5f}, 0.3f);
    if (tab < 0) s.surface = hole;
    s.height -= 1.4f * inside(tab, 0.3f);
    s.height -= 0.35f * inside(arrow(x, 16 - y, 8.4f, 8, 3.2f), 0.3f);
    for (const float side : {2.8f, w - 2.8f}) for (int i = 0; i < 5; ++i) s.height -= 0.3f * inside(box(x, y, {side - 1.6f, 44 + 3.0f * static_cast<float>(i), side + 1.6f, 45.3f + 3.0f * static_cast<float>(i)}, 0.4f), 0.4f);
    return s;
}
inline Sample floppy525(float x, float y) {
    Sample s; const auto [w, h] = measure(Shape::floppy525);
    s.outline = std::max(box(x, y, {0, 0, w, h}, 0.8f), -box(x, y, {w - 3.4f, 18, w + 5, 24.4f}, 0.4f)); // The notch.
    for (const float notch : {w * 0.5f - 14, w * 0.5f + 14}) s.outline = std::max(s.outline, -disc(x, y, notch, h + 0.3f, 2));
    s.height = rounded(s.outline, 0.35f);
    s.height -= 0.10f * inside(std::abs(box(x, y, {2.2f, 2.2f, w - 2.2f, h - 2.2f}, 0.5f)) - 0.1f, 0.4f); // The welded seam.
    const float cx = w * 0.5f, cy = h * 0.5f, hub = std::hypot(x - cx, y - cy);
    const float opening = hub - 17.2f, slot = box(x, y, {cx - 6.4f, cy + 24, cx + 6.4f, cy + 59}, 6.4f), index = disc(x, y, cx + 22.5f, cy + 11, 3.1f);
    const float cut = std::min({opening, slot, index});
    s.height -= 0.45f * inside(cut, 0.35f);
    if (cut < 0) s.surface = film;
    if (hub < 17.0f) { s.surface = paper; s.height += 0.12f * inside(std::max(hub - 17.0f, 14.4f - hub), 0.3f); } // The hub's ring.
    s.outline = std::max(s.outline, 14.4f - hub);
    s.label = box(x, y, label(Shape::floppy525), 1.2f);
    s.height += 0.10f * inside(s.label, 0.25f); // Stuck on, not let in.
    return s;
}
inline Sample famicom(float x, float y) { // The Famicom's and the Pegasus's.
    Sample s; const auto [w, h] = measure(Shape::famicom);
    const float edge = w * 0.5f - std::abs(x - w * 0.5f);
    s.outline = std::min(box(x, y, {0, 0, w, 59}, 2.2f), box(x, y, {3.4f, 20, w - 3.4f, h}, 1.4f)); // Its foot goes into the console.
    const float roll = step(6, 0, edge), top = step(6, 0, y);
    s.height = rounded(s.outline, 1.6f) - 1.2f * roll * roll - 0.9f * top * top;
    // Grips up both sides, a step over the foot, the maker's plate under the label.
    for (int i = 0; i < 6; ++i) s.height -= 0.7f * inside(std::max(std::abs(y - 15 - 5.6f * static_cast<float>(i)) - 0.9f, std::abs(edge - 7.2f) - 4.4f), 0.6f);
    s.height -= 1.0f * inside(58.6f - y, 0.8f);
    s.height -= 0.30f * inside(box(x, y, {38, 52.6f, 70, 56.4f}, 1.6f), 0.4f);
    s.label = box(x, y, label(Shape::famicom), 2.2f);
    s.height -= 0.45f * inside(s.label - 0.8f, 0.45f);
    return s;
}
inline Sample atari(float x, float y) { // Atari 2600: a black brick, its label over all of its front.
    Sample s; const auto [w, h] = measure(Shape::atari);
    s.outline = box(x, y, {0, 0, w, h}, 1.6f);
    s.height = rounded(s.outline, 1.5f);
    const float edge = w * 0.5f - std::abs(x - w * 0.5f);
    for (int i = 0; i < 24; ++i) s.height -= 0.5f * inside(std::max(std::abs(y - 4 - 4.0f * static_cast<float>(i)) - 0.75f, edge - 2.6f), 0.5f); // Ribbed sides.
    s.label = box(x, y, label(Shape::atari), 1.2f);
    s.height -= 0.35f * inside(s.label - 0.5f, 0.4f);
    return s;
}
inline Sample gbc(float x, float y) { // Game Boy Color: clear plastic, no notch, a bulging name plate.
    Sample s; const auto [w, h] = measure(Shape::gbc);
    s.outline = box(x, y, {0, 0, w, h}, 2.2f);
    s.outline = std::min(s.outline, std::max(box(x, y, {-0.1f, -2, w + 0.1f, 16}, 1), std::max(disc(x, y, w * 0.5f, 90, 90), -y)));
    s.height = rounded(s.outline, 1.1f);
    const float edge = w * 0.5f - std::abs(x - w * 0.5f);
    for (int i = 0; i < 5; ++i) s.height -= 0.7f * inside(std::max(std::abs(y - 6 - 2.1f * static_cast<float>(i)) - 0.42f, edge - 2.6f), 0.45f);
    const float plate = std::max(disc(x, y, w * 0.5f, 60, 56.6f), std::max(disc(x, y, w * 0.5f, -37, 55.4f), edge > 5 ? -1.0f : 5 - edge));
    s.height += 0.55f * inside(plate, 0.9f);
    s.height -= 0.30f * inside(std::abs(plate) - 0.12f, 0.35f);
    s.label = box(x, y, label(Shape::gbc), 2.0f);
    s.height -= 0.40f * inside(s.label - 0.7f, 0.35f);
    s.height -= 0.34f * inside(std::abs(arrow(x, y, w * 0.5f, 61.8f, 2.4f)) - 0.12f, 0.3f);
    return s;
}
inline Sample n3ds(float x, float y) { // The DS's, with an ear so that it stays out of a DS.
    Sample s; const auto [w, h] = measure(Shape::n3ds);
    s.outline = std::max(box(x, y, {0, 0, 31.3f, h}, 1.5f), (y - x - (h - 1.6f)) * 0.7071f);
    s.outline = std::min(s.outline, std::max(box(x, y, {20, 0, w, 6.2f}, 1.0f), (x + y - (w + 4.4f)) * 0.7071f));
    s.height = rounded(s.outline, 0.6f);
    s.height -= 0.20f * inside(std::abs(box(x, y, {1.0f, -8, 30.3f, h - 1.0f}, 1.2f)) - 0.08f, 0.2f) * step(26.5f, 28, y); // A seam round its foot.
    s.label = std::max(box(x, y, label(Shape::n3ds), 0.9f), (y - x - 26.2f) * 0.7071f);
    s.height -= 0.24f * inside(s.label - 0.3f, 0.22f);
    return s;
}
inline Sample vita(float x, float y) {
    Sample s; const auto [w, h] = measure(Shape::vita);
    const float t = (x - w * 0.5f) / (w * 0.5f);
    s.outline = both(box(x, y, {0, -10, w, h}, 1.0f), 1.5f * t * t - y, 1.2f);
    s.outline = std::max(s.outline, (y - x - (h - 2.6f)) * 0.7071f);
    if (y > 9) s.outline = std::max(s.outline, box(x, y, {0.55f, -20, w - 0.35f, h}, 0.8f)); // A little narrower below its shoulders.
    s.height = rounded(s.outline, 0.45f);
    s.label = both(box(x, y, {1.9f, -8, 19.5f, 26.4f}, 0.8f), 2.6f + 1.1f * t * t - y, 0.8f);
    s.height -= 0.26f * inside(s.label - 0.25f, 0.2f);
    s.height -= 0.34f * inside(arrow(x, y, w * 0.5f, 28.7f, 2.3f), 0.16f);
    return s;
}
inline Sample cassette(float x, float y) { // A compact cassette: a home computer's games.
    Sample s; const auto [w, h] = measure(Shape::cassette);
    const float across = std::abs(x - w * 0.5f);
    s.outline = box(x, y, {0, 0, w, h}, 2.4f);
    s.height = rounded(s.outline, 0.9f);
    const float swell = std::max((across - 31.5f - (y - 47.6f) * 0.16f), 47.6f - y); // Thicker where the heads reach in.
    s.height += 1.1f * inside(swell, 0.9f) - 1.1f;
    s.label = box(x, y, label(Shape::cassette), 3.2f);
    s.height -= 0.16f * inside(s.label - 0.3f, 0.35f);
    for (const float at : {w * 0.5f - 21.25f, w * 0.5f + 21.25f}) { // The reels' hubs, six teeth each.
        const float away = std::hypot(x - at, y - 28.4f), round = std::atan2(y - 28.4f, x - at);
        const float bore = away - 5.6f, teeth = std::max(away - 5.2f, std::abs(std::remainder(round, 1.0471976f)) * away - 0.75f);
        s.height += 0.5f * inside(std::abs(away - 6.4f) - 0.7f, 0.4f);
        s.label = std::max(s.label, 7.2f - away);
        if (bore < 0 && !(teeth < 0 && away > 3.7f)) s.surface = hole;
        s.height -= 1.6f * inside(bore, 0.4f);
    }
    const float window = box(x, y, {w * 0.5f - 11, 23.6f, w * 0.5f + 11, 33.2f}, 1.0f);
    s.label = std::max(s.label, -window);
    s.height -= 0.35f * inside(window, 0.4f);
    if (window < 0) s.surface = film;
    for (const float at : {13.0f, 23.6f}) { // Holes for the capstans, pins for the shell.
        const float peg = at < 20 ? box(across, y, {at - 1.9f, 56.6f, at + 1.9f, 60}, 0.7f) : disc(across, y, at, 58.6f, 2.3f);
        if (peg < 0) s.surface = hole;
        s.height -= 1.2f * inside(peg, 0.3f);
    }
    for (const float at : {4.2f, w - 4.2f}) for (const float down : {4.2f, h - 4.2f}) { // Screws.
        const float away = std::hypot(x - at, y - down);
        s.label = std::max(s.label, 2.4f - away);
        s.height -= 0.45f * inside(away - 1.7f, 0.3f);
        if (away < 1.6f) { s.surface = steel; s.height -= 0.35f * inside(std::min(box(x, y, {at - 1.1f, down - 0.22f, at + 1.1f, down + 0.22f}, 0.1f), box(x, y, {at - 0.22f, down - 1.1f, at + 0.22f, down + 1.1f}, 0.1f)), 0.2f); }
    }
    return s;
}
inline Sample hucard(float x, float y) { // PC Engine, TurboGrafx: a bank card with its contacts bare.
    Sample s; const auto [w, h] = measure(Shape::hucard);
    s.outline = box(x, y, {0, 0, w, h}, 1.6f);
    s.height = rounded(s.outline, 0.4f);
    s.label = box(x, y, label(Shape::hucard), 1.3f);
    s.height -= 0.18f * inside(box(x, y, {1.6f, -6, w - 1.6f, 32.8f}, 2.6f), 0.35f);      // The board under black lacquer.
    s.height += 0.10f * inside(box(x, y, {2.4f, 35.4f, w - 2.4f, 77.4f}, 0.3f), 0.2f);     // The sticker.
    for (int i = 0; i < 5; ++i) s.height += 0.22f * inside(box(x, y, {w * 0.5f - 7.6f + 0.5f * static_cast<float>(4 - i), 79.0f + 0.95f * static_cast<float>(i), w * 0.5f + 7.6f - 0.5f * static_cast<float>(4 - i), 79.4f + 0.95f * static_cast<float>(i)}, 0.2f), 0.25f);
    return s;
}
inline Sample aes(float x, float y) { // Neo Geo AES: the largest of them all.
    Sample s; const auto [w, h] = measure(Shape::aes);
    const float across = std::abs(x - w * 0.5f);
    const float shoulder = 5.2f * step(44.5f, 54, across); // Its middle stands higher.
    s.outline = both(box(x, y, {1.5f + 1.5f * step(h, 0, y), -20, w - 1.5f - 1.5f * step(h, 0, y), h}, 2.6f), shoulder - y, 3);
    s.outline = std::min(s.outline, box(x, y, {0, 110, w, h}, 1.6f));
    s.height = rounded(s.outline, 2.2f) - 1.4f * step(44, 52, across) * step(24, 6, y);
    s.height -= 1.1f * inside(109 - y, 1.0f) * 0.6f;
    for (int i = 0; i < 4; ++i) s.height -= 0.9f * inside(std::abs(y - 115 - 5.6f * static_cast<float>(i)) - 0.55f, 0.7f); // The grip across its foot.
    for (const float at : {-70.0f, 0.0f, 70.0f}) s.height -= 1.0f * inside(std::max(std::abs(x - w * 0.5f - at) - 1.1f, 110 - y), 0.7f);
    s.label = box(x, y, {49.3f, -20, 136.2f, 58.8f}, 2.4f);
    s.height -= 0.6f * inside(s.label - 1.1f, 0.6f);
    return s;
}
inline Sample fds(float x, float y) { // Famicom Disk System: a yellow diskette with its film bare.
    Sample s; const auto [w, h] = measure(Shape::fds);
    s.outline = box(x, y, {0, 0, w, h}, 2.2f);
    for (const float side : {0.0f, w}) s.outline = std::max(s.outline, -box(x, y, {side - 1.6f, 71, side + 1.6f, 76}, 0.6f));
    s.height = rounded(s.outline, 0.8f);
    s.height -= 0.22f * inside(std::abs(box(x, y, {2.6f, 2.6f, w - 2.6f, h - 2.6f}, 1.4f)) - 0.12f, 0.3f);
    s.label = box(x, y, label(Shape::fds), 1.0f);
    s.height -= 0.30f * inside(s.label - 0.5f, 0.35f);
    const float cx = w * 0.5f, hub = std::hypot(x - cx, y - 47.5f), slot = box(x, y, {cx - 6, 59.5f, cx + 6, 80}, 5);
    s.height -= 0.55f * inside(std::min(hub - 9.4f, slot), 0.35f);
    if (std::min(hub - 9.2f, slot) < 0) s.surface = film;
    if (hub < 7.2f) { s.surface = steel; s.height += 0.25f * inside(hub - 7.0f, 0.3f); }
    if (std::min(disc(x, y, cx, 47.5f, 1.9f), disc(x, y, cx + 4.2f, 47.5f, 0.9f)) < 0) { s.surface = hole; s.height -= 0.5f; }
    // The maker's name, sunk: here only its plate.
    for (const float side : {-1.0f, 1.0f}) s.height -= 0.45f * inside(box(x, y, {cx + side * 21.5f - 11.5f, 81.6f, cx + side * 21.5f + 11.5f, 86.8f}, 1.1f), 0.35f);
    return s;
}
inline Sample at(Shape shape, float x, float y) {
    switch (shape) {
    case Shape::n64: return n64(x, y);
    case Shape::snes: return snes(x, y);
    case Shape::nes: return nes(x, y);
    case Shape::gameboy: return gameboy(x, y);
    case Shape::gba: return gba(x, y);
    case Shape::mega: return mega(x, y);
    case Shape::card: return card(x, y);
    case Shape::floppy35: return floppy35(x, y);
    case Shape::umd: return umd(x, y);
    case Shape::ds: return ds(x, y);
    case Shape::famicom: return famicom(x, y);
    case Shape::atari: return atari(x, y);
    case Shape::gbc: return gbc(x, y);
    case Shape::n3ds: return n3ds(x, y);
    case Shape::vita: return vita(x, y);
    case Shape::cassette: return cassette(x, y);
    case Shape::hucard: return hucard(x, y);
    case Shape::aes: return aes(x, y);
    case Shape::fds: return fds(x, y);
    default: return floppy525(x, y);
    }
}
// Rows shared out among a few threads: the picture is wanted this frame.
template <typename Work> void eachRow(int rows, const Work& work) {
    const int hands = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 1, 1, 6);
    std::vector<std::thread> others;
    const auto part = [&](int hand) { for (int row = rows * hand / hands; row < rows * (hand + 1) / hands; ++row) work(row); };
    for (int hand = 1; hand < hands; ++hand) others.emplace_back(part, hand);
    part(0);
    for (auto& other : others) other.join();
}
inline void blur(std::vector<float>& values, int w, int h, int radius) { // A box, twice: near enough to a bell.
    std::vector<float> line(static_cast<size_t>(std::max(w, h)));
    const auto run = [&](size_t start, size_t stride, int count) {
        float sum = 0; const float k = 1.0f / static_cast<float>(2 * radius + 1);
        const auto get = [&](int i) { return values[start + stride * static_cast<size_t>(std::clamp(i, 0, count - 1))]; };
        for (int i = -radius; i <= radius; ++i) sum += get(i);
        for (int i = 0; i < count; ++i) { line[static_cast<size_t>(i)] = sum * k; sum += get(i + radius + 1) - get(i - radius); }
        for (int i = 0; i < count; ++i) values[start + stride * static_cast<size_t>(i)] = line[static_cast<size_t>(i)];
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) run(static_cast<size_t>(y) * static_cast<size_t>(w), 1, w);
        for (int x = 0; x < w; ++x) run(static_cast<size_t>(x), static_cast<size_t>(w), h);
    }
}
}

// `side`: the longer side in pixels.
inline Relief build(Shape shape, int side) {
    using namespace detail;
    Relief out;
    const auto m = measure(shape);
    out.scale = static_cast<float>(side) / std::max(m.w, m.h);
    const float rim = margin(shape);
    out.w = static_cast<int>(std::lround((m.w + 2 * rim) * out.scale)); out.h = static_cast<int>(std::lround((m.h + 2 * rim) * out.scale));
    const size_t w = static_cast<size_t>(out.w), h = static_cast<size_t>(out.h), count = w * h;
    out.points.resize(count);
    std::vector<float> height(count), wide(count);
    constexpr int fine = 2; // Samples a pixel, each way.
    const float pixel = 1 / out.scale;
    // Its grain is the size of the thing: a game card's is finer than a cartridge's.
    const float unit_mm = std::max(m.w, m.h) / 116;
    eachRow(out.h, [&](int line) { const auto row = static_cast<size_t>(line); for (size_t column = 0; column < w; ++column) {
        const float x = (static_cast<float>(column) + 0.5f) * pixel - rim, y = (static_cast<float>(row) + 0.5f) * pixel - rim;
        auto& p = out.points[row * w + column];
        float raised = 0;
        for (int k = 0; k < fine * fine; ++k) {
            const auto s = at(shape, x + (static_cast<float>(k % fine) - 0.5f) * 0.5f * pixel, y + (static_cast<float>(k / fine) - 0.5f) * 0.5f * pixel);
            p.cover += std::clamp(0.5f - s.outline * out.scale, 0.0f, 1.0f); p.label += std::clamp(0.5f - s.label * out.scale, 0.0f, 1.0f);
            // The sticker lies in its recess: its own edge catches the light.
            raised += s.height + 0.10f * unit_mm * inside(s.label, 0.12f * unit_mm);
            if (k == 0) p.surface = s.surface;
        }
        constexpr float share = 1.0f / (fine * fine);
        p.cover *= share; p.label *= share;
        height[row * w + column] = raised * share;
        const auto ux = static_cast<uint32_t>(column), uy = static_cast<uint32_t>(row);
        if (p.surface == steel) p.grain = 0.62f * smoothNoise(static_cast<float>(column) / 90, static_cast<float>(row), 3) + 0.38f * smoothNoise(static_cast<float>(column) / 22, static_cast<float>(row) * 0.5f, 4);
        else if (p.surface == film) p.grain = smoothNoise(std::hypot(x - m.w * 0.5f, y - m.h * 0.5f) * 5, 0.5f, 5); // Rings.
        else p.grain = 0.45f * noise(ux, uy, 1) + 0.55f * smoothNoise(x / (0.30f * unit_mm), y / (0.30f * unit_mm), 2) + 0.10f * smoothNoise(x / (2.4f * unit_mm), y / (2.4f * unit_mm), 6);
    } });
    wide = height; blur(wide, out.w, out.h, std::max(1, static_cast<int>(std::lround(1.1f * unit_mm * out.scale))));
    eachRow(out.h, [&](int line) { const auto row = static_cast<size_t>(line); for (size_t column = 0; column < w; ++column) {
        const size_t i = row * w + column, l = column ? i - 1 : i, r = column + 1 < w ? i + 1 : i, u = row ? i - w : i, d = row + 1 < h ? i + w : i;
        auto& p = out.points[i];
        p.nx = (height[l] - height[r]) * out.scale * 0.5f; p.ny = (height[u] - height[d]) * out.scale * 0.5f;
        // Steps are steeper than a picture can show: past about 60° they only add noise.
        const float slope = std::hypot(p.nx, p.ny), most = 1.7f;
        if (slope > most) { p.nx *= most / slope; p.ny *= most / slope; }
        // Hollows are darker, and what rises to the lamp's side throws a short shadow.
        float shade = 1 - std::clamp((wide[i] - height[i]) * 0.62f / unit_mm, 0.0f, 0.55f);
        for (int k = 1; k <= 7; ++k) {
            const auto step_px = static_cast<int>(std::lround(static_cast<float>(k) * 0.30f * unit_mm * out.scale));
            const int sx = static_cast<int>(column) - step_px * 5 / 8, sy = static_cast<int>(row) - step_px;
            if (step_px < 1 || sx < 0 || sy < 0) continue;
            const float over = height[static_cast<size_t>(sy) * w + static_cast<size_t>(sx)] - height[i] - static_cast<float>(step_px) * pixel * 0.9f;
            if (over > 0) shade = std::min(shade, 1 - std::clamp(over * 2.2f / unit_mm, 0.0f, 0.45f));
        }
        p.shade = shade;
    } });
    return out;
}

struct Sheet { std::vector<uint8_t> body, over; }; // Premultiplied BGRA, the relief's size.

// The relief under the light. `lean`: how far it is tilted, -1..1 each way (as recomps_ui::Motion).
inline void light(const Relief& relief, Shape shape, Tint tint, float lean_x, float lean_y, Sheet& sheet) {
    static const auto encode = [] { std::array<uint8_t, 4096> table{}; for (size_t i = 0; i < table.size(); ++i) table[i] = static_cast<uint8_t>(std::lround(std::pow(static_cast<float>(i) / 4095, 1 / 2.2f) * 255)); return table; }();
    const auto byte = [&](float v) { return encode[static_cast<size_t>(std::clamp(v, 0.0f, 1.0f) * 4095)]; };
    const auto linear = [](float v) { return std::pow(v, 2.2f); };
    const size_t count = relief.points.size();
    sheet.body.resize(count * 4); sheet.over.resize(count * 4);
    const Vec shell{linear(tint.r), linear(tint.g), linear(tint.b)};
    const float w = static_cast<float>(relief.w), h = static_cast<float>(relief.h), longer = std::max(w, h);
    const float tx = lean_x * 0.30f, ty = lean_y * 0.30f;
    const Vec lamp{-1.25f, -1.75f, 2.3f};
    const float haze = 0.30f + 0.35f * std::min(1.0f, 3 * shell.y); // A dark mould is glossier in its own way: the room shows in it less.
    const float bump = shape == Shape::floppy525 ? 0.07f : shape == Shape::umd ? 0.02f : shape == Shape::card || shape == Shape::ds ? 0.075f : 0.125f; // How rough the mould was.
    // The room: bright above, a tall window at the upper left, dark below.
    const auto room = [](float x, float y, float soft) {
        const float sky = 0.34f + 0.40f * step(0.55f, -0.75f, y);
        const float window = step(0.34f + soft, 0.34f - soft, std::abs(x + 0.30f)) * step(0.80f + soft, 0.80f - soft, std::abs(y + 0.35f));
        return sky + window * 1.5f / (1 + 2.2f * soft);
    };
    const float thick = wall(shape) * relief.scale, side_x = -lean_x * thick * 0.9f, side_y = (1 - 0.75f * lean_y) * thick * 0.8f;
    const float socket = shape == Shape::n64 ? 0.29f : shape == Shape::snes ? 0.36f : shape == Shape::nes ? 0.41f : shape == Shape::mega ? 0.40f :
                         shape == Shape::gameboy || shape == Shape::gba ? 0.43f : 0.0f;
    const float pins = shape == Shape::n64 ? 25 : shape == Shape::snes ? 31 : shape == Shape::nes ? 36 : 32;
    detail::eachRow(relief.h, [&](int row) { for (int column = 0; column < relief.w; ++column) {
        const size_t i = static_cast<size_t>(row) * static_cast<size_t>(relief.w) + static_cast<size_t>(column);
        const auto& p = relief.points[i];
        auto* const body = &sheet.body[i * 4]; auto* const over = &sheet.over[i * 4];
        // Its side, below and away from where it leans: the face's outline, moved.
        float side = 0, depth = 0;
        if (p.cover < 1) {
            constexpr int steps = 7;
            for (int k = 1; k <= steps && side < 1; ++k) {
                const float t = static_cast<float>(k) / steps;
                const int sx = column - static_cast<int>(std::lround(side_x * t)), sy = row - static_cast<int>(std::lround(side_y * t));
                if (sx < 0 || sy < 0 || sx >= relief.w || sy >= relief.h) continue;
                const float seen = relief.points[static_cast<size_t>(sy) * static_cast<size_t>(relief.w) + static_cast<size_t>(sx)].cover;
                if (seen > side) { side = seen; depth = t; }
            }
        }
        const auto put_side = [&](float r, float g, float b, float cover) { // Under the face's own soft edge.
            const float rest = (1 - cover) * side;
            if (rest <= 0) return;
            const float along = (static_cast<float>(column) / relief.scale - margin(shape)) / measure(shape).w;
            float level = 0.30f - 0.14f * depth + 0.05f * p.grain;
            // The opening with the contacts in it, in the lower edge.
            if (socket > 0 && side_y > 1 && static_cast<float>(row) > h * 0.80f && std::abs(along - 0.5f) < socket && depth > 0.18f && depth < 0.92f) {
                level = 0.02f;
                const float pin = std::fmod((along - 0.5f + socket) / (2 * socket) * pins, 1.0f), a = std::abs(along - 0.5f) / socket;
                if (a < 0.90f && depth > 0.40f && depth < 0.80f && pin > 0.24f && pin < 0.76f) { r = 0.34f; g = 0.22f; b = 0.07f; level = 0.75f - 0.45f * depth + 0.25f * p.grain; } // Gold.
                else r = g = b = 0.5f;
            }
            body[0] = static_cast<uint8_t>(std::min(255.0f, static_cast<float>(body[0]) + static_cast<float>(byte(b * level)) * rest));
            body[1] = static_cast<uint8_t>(std::min(255.0f, static_cast<float>(body[1]) + static_cast<float>(byte(g * level)) * rest));
            body[2] = static_cast<uint8_t>(std::min(255.0f, static_cast<float>(body[2]) + static_cast<float>(byte(r * level)) * rest));
            body[3] = static_cast<uint8_t>(std::min(255.0f, static_cast<float>(body[3]) + rest * 255));
        };
        if (p.cover <= 0) { std::fill_n(body, 4, uint8_t{0}); std::fill_n(over, 4, uint8_t{0}); put_side(shell.x, shell.y, shell.z, 0); continue; }
        const float x = (static_cast<float>(column) * 2 - w) / longer, y = (static_cast<float>(row) * 2 - h) / longer;
        const Vec to_lamp = unit({lamp.x - x, lamp.y - y, lamp.z}), eye = unit({-x * 0.45f, -y * 0.45f, 2.2f});
        const Vec half = unit({to_lamp.x + eye.x, to_lamp.y + eye.y, to_lamp.z + eye.z});
        // `rough`: 0 mirror .. 1 chalk. A rough face scatters the lamp wide and faint (Trowbridge-Reitz).
        const auto shine = [&](Vec n, float rough) {
            const float a = rough * rough, c = std::max(0.0f, dot(n, half)), k = c * c * (a * a - 1) + 1;
            return a * a / (3.14159f * k * k);
        };
        const auto put = [&](uint8_t* to, float r, float g, float b, float alpha) {
            to[0] = static_cast<uint8_t>(static_cast<float>(byte(b)) * alpha); to[1] = static_cast<uint8_t>(static_cast<float>(byte(g)) * alpha);
            to[2] = static_cast<uint8_t>(static_cast<float>(byte(r)) * alpha); to[3] = static_cast<uint8_t>(alpha * 255);
        };
        float r = 0, g = 0, b = 0;
        if (p.surface == steel) {
            // Brushed along its length: the scratches spread the reflection up and down, so it is a bright upright
            // band that slides as the thing leans; each scratch has a tilt of its own.
            const Vec n = unit({p.nx + tx + 0.02f * p.grain, p.ny + ty + 0.30f * p.grain, 1});
            const float k = 2 * dot(n, eye), rx = n.x * k - eye.x, ry = n.y * k - eye.y;
            float seen = 0;
            for (const float spread : {-0.55f, -0.18f, 0.18f, 0.55f}) seen += room(rx + 0.55f * x, ry + spread, 0.22f) * 0.25f;
            const Vec along = unit({n.x, 0, n.z}); const Vec flat = unit({half.x, 0, half.z});
            const float band = std::pow(std::max(0.0f, dot(along, flat)), 90.0f);
            const float level = (0.50f * seen + 0.42f * band) * (0.90f + 0.34f * p.grain) * p.shade;
            r = level * 0.90f; g = level * 0.92f; b = level * 0.96f;
        } else if (p.surface == hole) {
            r = g = b = 0.004f;
        } else {
            Vec base = shell; float rough = 0.50f, relief_k = bump;
            if (p.surface == film) { base = {0.020f, 0.013f, 0.009f}; rough = 0.20f; relief_k = 0.012f; }
            if (p.surface == paper) { base = {0.30f, 0.31f, 0.33f}; rough = 0.45f; relief_k = 0.05f; }
            const float grain_x = p.grain * relief_k, grain_y = detail::noise(static_cast<uint32_t>(column), static_cast<uint32_t>(row), 7) * relief_k;
            const Vec n = unit({p.nx + tx + grain_x, p.ny + ty + grain_y, 1});
            const float key = std::max(0.0f, dot(n, to_lamp)), sky = 0.5f - 0.5f * n.y * 0.9f;
            const float diffuse = (0.92f * key + 0.30f * sky) * p.shade;
            const Vec smooth = unit({p.nx + tx + 0.4f * grain_x, p.ny + ty + 0.4f * grain_y, 1});
            const float k = 2 * dot(n, eye), rx = n.x * k - eye.x, ry = n.y * k - eye.y;
            const float fresnel = 0.04f + 0.30f * std::pow(1 - std::clamp(dot(n, eye), 0.0f, 1.0f), 4.0f);
            const float spec = (0.055f * shine(smooth, rough) * key * 3.1f + fresnel * room(rx, ry, 0.30f + 0.5f * rough)) * p.shade * p.shade;
            if (p.surface == film) { // Polished in rings, as a record: the lamp makes a wedge of light across them.
                const float cx = static_cast<float>(column) - w * 0.5f, cy = static_cast<float>(row) - h * 0.5f, away = std::max(1.0f, std::hypot(cx, cy));
                const float across = (-cy * (half.x + tx) + cx * (half.y + ty)) / away;
                const float wedge = std::exp(-across * across / 0.010f) * (0.75f + 0.5f * p.grain);
                r = base.x + 0.20f * wedge; g = base.y + 0.17f * wedge; b = base.z + 0.15f * wedge;
                put(body, r * p.shade, g * p.shade, b * p.shade, p.cover); std::fill_n(over, 4, uint8_t{0}); continue;
            }
            r = base.x * diffuse + spec * haze; g = base.y * diffuse + spec * haze; b = base.z * diffuse + spec * haze * 1.02f;
        }
        put(body, r, g, b, p.cover * (1 - p.label));
        put_side(shell.x, shell.y, shell.z, p.cover);
        if (p.label <= 0) { std::fill_n(over, 4, uint8_t{0}); continue; }
        // The sticker: smooth, a little wavy, varnished.
        const Vec n = unit({p.nx * 0.35f + tx + p.grain * 0.018f, p.ny * 0.35f + ty + p.grain * 0.012f, 1});
        const float k = 2 * dot(n, eye), rx = n.x * k - eye.x, ry = n.y * k - eye.y;
        const float gleam = std::clamp(0.030f * shine(n, 0.30f) + 0.085f * (room(rx + 0.4f * x, ry + 0.4f * y, 0.16f) - 0.34f), 0.0f, 0.55f);
        const float dim = std::clamp(1 - (0.16f + 1.02f * std::max(0.0f, dot(n, to_lamp)) * p.shade), 0.0f, 0.6f);
        const auto white = static_cast<uint8_t>(gleam * p.label * 255);
        over[0] = over[1] = over[2] = white;
        over[3] = static_cast<uint8_t>(std::max(static_cast<float>(white), std::clamp(dim + gleam, 0.0f, 1.0f) * p.label * 255));
    } });
}
}
