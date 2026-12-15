#pragma once
#include <algorithm>
#include <cstddef>

namespace mist_layout {
// The selected poster stays anchored while the titles to its right make room for a banner.
struct Row {
    float height;
    bool compact;
    bool wide;
    float top() const { return std::clamp(height * 0.16f, 122.0f, 162.0f); }
    float size() const { return std::clamp(height * 0.35f, 220.0f, 350.0f); }
    float bottom() const { return top() + size(); }
    float aspect(bool focus) const { return wide && focus ? 2.0f : 2.0f / 3; }
    float left(size_t i, size_t selected) const {
        const float gap = compact ? 9.0f : 20.0f;
        const float extra = wide && i > selected ? size() * (aspect(true) - aspect(false)) : 0;
        return 72.0f + (static_cast<float>(i) - static_cast<float>(selected)) * (size() * aspect(false) + gap) + extra;
    }
};
}
