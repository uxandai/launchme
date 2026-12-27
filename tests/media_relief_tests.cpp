// The disc's light and the cartridges' and diskettes' surfaces (src/ui/disc_light.hpp, media_relief.hpp): whole,
// with a hole for the label, and answering to the way they lean.
#include "../src/ui/disc_light.hpp"
#include "../src/ui/media_relief.hpp"

#include <iostream>

namespace {
int fail(const char* what, int which = 0) { std::cerr << what << " (" << which << ")\n"; return 1; }
long difference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    long sum = 0;
    for (size_t i = 0; i < a.size(); ++i) sum += std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i]));
    return sum / static_cast<long>(std::max<size_t>(1, a.size() / 1000));
}
}

int main() {
    using namespace media_relief;
    for (int i = 0; i < shape_count; ++i) {
        const auto shape = static_cast<Shape>(i);
        const auto relief = build(shape, 200);
        const auto size = measure(shape);
        const float rim = margin(shape), scale = 200 / std::max(size.w, size.h);
        if (std::abs(static_cast<float>(relief.w) - (size.w + 2 * rim) * scale) > 1 || std::abs(static_cast<float>(relief.h) - (size.h + 2 * rim) * scale) > 1) return fail("Wrong proportions", i);
        const auto at = [&](const std::vector<uint8_t>& pixels, float x, float y) {
            return &pixels[(static_cast<size_t>((y + rim) * relief.scale) * static_cast<size_t>(relief.w) + static_cast<size_t>((x + rim) * relief.scale)) * 4];
        };
        Sheet still, leant;
        light(relief, shape, plastic(shape), 0, 0, still);
        light(relief, shape, plastic(shape), 0.8f, -0.6f, leant);
        const auto place = label(shape);
        // Compact cassette's centre is the transparent tape window; sample the label strip above it.
        const float x = (place.left + place.right) * 0.5f;
        const float y = shape == Shape::cassette ? place.top + (place.bottom - place.top) * 0.25f : (place.top + place.bottom) * 0.5f;
        if (at(still.body, x, y)[3] != 0) return fail("The label does not show", i);
        if (place.right + 1.0f * size.w / 100 < size.w - 0.5f && at(still.body, place.right + 1.0f * size.w / 100, y)[3] != 255) return fail("No frame round the label", i);
        if (at(still.over, x, y)[3] > 150) return fail("The label is buried in shadow", i);
        for (size_t p = 0; p < still.over.size(); p += 4)
            if (still.over[p] > still.over[p + 3] || still.body[p] > still.body[p + 3]) return fail("Not premultiplied", i);
        // (A thin one's side is less than a pixel here.)
        if (wall(shape) > 1 && (at(still.body, size.w * 0.5f, size.h + wall(shape) * 0.4f)[3] < 200 || at(still.body, size.w * 0.5f, -rim * 0.6f)[3] != 0)) return fail("Its side is not below it", i);
        if (difference(still.body, leant.body) < 1000) return fail("The light does not move", i);
    }
    // A disc: grey metal with colours in it, others when it leans; the lacquer only adds light.
    disc_light::Sheet flat, leant;
    disc_light::bake(flat, 96, 0, 0); disc_light::bake(leant, 96, 0.7f, 0.2f);
    int coloured = 0;
    for (size_t p = 0; p < flat.bare.size(); p += 4) {
        const auto [low, high] = std::minmax({flat.bare[p], flat.bare[p + 1], flat.bare[p + 2]});
        coloured += high - low > 40;
        if (flat.bare[p + 3] != 255 || flat.gloss[p] > flat.gloss[p + 3]) return fail("The disc is not whole");
    }
    if (coloured < 200 || coloured > 6000) return fail("A disc without its rainbow, or nothing but it", coloured);
    if (difference(flat.bare, leant.bare) < 2000) return fail("The rainbow does not move");
    return 0;
}
