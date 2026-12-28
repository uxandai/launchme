#pragma once
// Numbers shared by the counter over a game (hud_renderer.cpp) and the drawer's performance tiles.
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>

namespace hud_detail {
inline constexpr int hot_celsius = 85; // Shown in the soft warning red used for destructive actions.
inline std::wstring fpsNumber(double value) { return value > 0 ? std::to_wstring(static_cast<int>(std::lround(value))) : L"-"; }
inline std::wstring frametimeNumber(double ms) {
    if (!(ms > 0)) return L"-";
    wchar_t text[32]{};
    swprintf(text, 32, L"%.1f", std::clamp(ms, 0.0, 999.9));
    return text;
}
}
