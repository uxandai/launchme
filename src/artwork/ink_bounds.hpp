#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

struct InkBounds {
    uint32_t left = 0, top = 0, right = 0, bottom = 0; // Right/bottom exclusive.
    bool valid = false;
};

// PBGRA pixels from WIC: transparent gutters, opaque matte, and isolated noise
// are discarded. The returned source rectangle has no artificial padding.
inline InkBounds findInkBounds(std::span<const uint8_t> pixels, uint32_t width,
                               uint32_t height, uint32_t stride) {
    if (!width || !height || stride < width * 4 ||
        pixels.size() < static_cast<size_t>(stride) * height) return {};
    size_t opaque = 0;
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x)
            if (pixels[static_cast<size_t>(y) * stride + x * 4 + 3] >= 245) ++opaque;
    const bool matte = opaque > static_cast<size_t>(width) * height * 9 / 10;
    std::array<uint8_t, 4> corners[3];
    for (int channel = 0; channel < 3; ++channel) {
        corners[channel] = {pixels[channel], pixels[(width - 1) * 4 + channel],
                            pixels[static_cast<size_t>(height - 1) * stride + channel],
                            pixels[static_cast<size_t>(height - 1) * stride + (width - 1) * 4 + channel]};
        std::sort(corners[channel].begin(), corners[channel].end());
    }
    std::vector<uint32_t> columns(width), rows(height);
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            const auto* pixel = &pixels[static_cast<size_t>(y) * stride + x * 4];
            if (pixel[3] < 40) continue;
            if (matte && std::max({std::abs(int(pixel[0]) - corners[0][2]),
                                   std::abs(int(pixel[1]) - corners[1][2]),
                                   std::abs(int(pixel[2]) - corners[2][2])}) < 26) continue;
            ++columns[x]; ++rows[y];
        }
    }
    const auto x_min = std::max(2u, height / 320), y_min = std::max(2u, width / 320);
    uint32_t left = 0, top = 0, right = width, bottom = height;
    while (left < right && columns[left] < x_min) ++left;
    while (right > left && columns[right - 1] < x_min) --right;
    while (top < bottom && rows[top] < y_min) ++top;
    while (bottom > top && rows[bottom - 1] < y_min) --bottom;
    return left < right && top < bottom ? InkBounds{left, top, right, bottom, true} : InkBounds{};
}

// What a logo is drawn in, for a light page (Renderer::drawLogo): one light ink (it can be printed dark there),
// light with colours of its own (it needs a dark edge), or anything that already stands out on white.
enum class InkTone : uint8_t { strong, light, light_coloured };

// PBGRA pixels, within the ink's bounds.
inline InkTone inkTone(std::span<const uint8_t> pixels, uint32_t stride, const InkBounds& ink) {
    if (!ink.valid) return InkTone::strong;
    uint64_t count = 0, light = 0, coloured = 0;
    for (uint32_t y = ink.top; y < ink.bottom; ++y)
        for (uint32_t x = ink.left; x < ink.right; ++x) {
            const auto* pixel = &pixels[static_cast<size_t>(y) * stride + x * 4];
            const int alpha = pixel[3];
            if (alpha < 128) continue;
            const int high = std::max({pixel[0], pixel[1], pixel[2]}) * 255 / alpha, low = std::min({pixel[0], pixel[1], pixel[2]}) * 255 / alpha;
            ++count;
            if ((high + low) / 2 > 150) ++light;
            if (high - low > 46) ++coloured;
        }
    if (!count || light * 100 < count * 45) return InkTone::strong;
    return light * 100 > count * 88 && coloured * 100 < count * 6 ? InkTone::light : InkTone::light_coloured;
}

// How bright a full-screen picture is where words may lie on it, 0..1: halfway between its average and its darker
// parts (Renderer::lightVeil). `pixels` are BGRA; about four thousand of them are looked at.
inline float pictureBrightness(std::span<const uint8_t> pixels) {
    const size_t count = pixels.size() / 4;
    if (!count) return 0.35f;
    std::array<uint32_t, 256> levels{};
    const size_t step = std::max<size_t>(1, count / 4096) | 1; // Odd: not the same column of every row.
    uint64_t sum = 0, seen = 0;
    for (size_t i = 0; i < count; i += step, ++seen) {
        const auto* p = &pixels[i * 4];
        const uint32_t level = (p[0] * 29u + p[1] * 150u + p[2] * 77u) >> 8;
        ++levels[level]; sum += level;
    }
    uint64_t below = 0;
    size_t dark = 0;
    while (dark < 255 && (below += levels[dark]) * 4 < seen) ++dark;
    return (static_cast<float>(sum) / static_cast<float>(seen) + static_cast<float>(dark)) / 510.0f;
}
