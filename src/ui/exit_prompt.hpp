#pragma once

#include "../i18n/i18n.hpp"
#include "settings_view.hpp"

#include <array>

// Asked when the launcher closes while quick resume keeps games suspended.
// One short question and three stacked buttons; drawing and hit-testing share this layout.
namespace exit_prompt {
enum class Choice { resume, keep, cancel };
inline constexpr auto question = trKey(L"Wznowić gry przed wyjściem?");
inline constexpr auto save_note = trKey(L"Wybrana wersja zastąpi drugą. Przed pobraniem utworzymy kopię lokalnych zapisów.");
inline constexpr std::array<const wchar_t*, 3> labels{trKey(L"Wznów gry"), trKey(L"Zostaw wstrzymane"), trKey(L"Anuluj")};
inline constexpr int count = static_cast<int>(labels.size());
struct Layout {
    float width, height;
    bool has_body = false;
    static constexpr float button_height = 56, button_step = 66;
    settings_ui::Rect panel() const {
        const float w = std::min(has_body ? 560.0f : 500.0f, width - 64);
        const float h = has_body ? 378.0f : 302.0f;
        return {(width - w) * 0.5f, (height - h) * 0.5f, (width + w) * 0.5f, (height + h) * 0.5f};
    }
    settings_ui::Rect body() const {
        const auto p = panel();
        return {p.left + 28, p.top + 74, p.right - 28, p.top + 148};
    }
    settings_ui::Rect button(float index) const {
        const auto p = panel();
        const float top = p.top + (has_body ? 160.0f : 88.0f) + index * button_step;
        return {p.left + 26, top, p.right - 26, top + button_height};
    }
    int hit(float x, float y) const {
        for (int i = 0; i < count; ++i) if (button(static_cast<float>(i)).contains(x, y)) return i;
        return -1;
    }
};
} // namespace exit_prompt
