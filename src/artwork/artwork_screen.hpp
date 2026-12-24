#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>

// The screen backgrounds and wallpapers are looked for: of what a source has, the picture that fills it best.
namespace artwork_screen {
struct Size { uint32_t width = 1920, height = 1080; };
inline std::atomic<uint64_t> current{(uint64_t{1920} << 32) | 1080};
inline void set(uint32_t width, uint32_t height) { if (width >= 320 && height >= 200) current.store((uint64_t{width} << 32) | height, std::memory_order_relaxed); }
inline Size get() { const auto both = current.load(std::memory_order_relaxed); return {static_cast<uint32_t>(both >> 32), static_cast<uint32_t>(both)}; }

// How much a picture has to grow to fill the screen (1 or less: sharp).
inline double growth(double width, double height, Size screen) {
    return width > 0 && height > 0 ? std::max(screen.width / width, screen.height / height) : 1e9;
}
// 0..1: sharp on the whole screen, and little of it cut off.
inline double fill(double width, double height, Size screen) {
    if (width <= 0 || height <= 0) return 0;
    const double shape = width / height, wanted = static_cast<double>(screen.width) / screen.height;
    return std::min(1.0, 1 / growth(width, height, screen)) * std::sqrt(std::min(shape, wanted) / std::max(shape, wanted));
}
// Steam's plain 1920×620 background would be blown up: its 3840×1240 copy is worth the download.
inline bool wantsWideHero(Size screen) { return growth(1920, 620, screen) > 1.3; }

// Wallhaven's words for the screen: shapes near its own, and pictures no smaller than it (up to 4K).
inline std::wstring wallhavenShape(Size screen) {
    const double shape = static_cast<double>(screen.width) / screen.height;
    const wchar_t* ratios = shape < 0.9 ? L"portrait" : shape < 1.45 ? L"4x3,3x2,5x4" : shape < 1.7 ? L"16x10,16x9" : shape < 2.0 ? L"16x9,16x10" : shape < 2.8 ? L"21x9" : L"32x9";
    return L"&ratios=" + std::wstring(ratios) + L"&atleast=" + std::to_wstring(std::min(screen.width, 3840u)) + L"x" + std::to_wstring(std::min(screen.height, 2160u));
}
}
