#include "launcher.hpp"
#include "../ui/strips_layout.hpp"

// Strips: the default home's rows and keys (Left/Right the strips, Up/Down and LB/RB the categories),
// drawn as strips from the top of the screen to its foot (src/ui/strips_renderer.cpp).
bool Launcher::stripsActive() const {
    return settings_.home_layout == AppSettings::HomeLayout::strips && screen_ == ScreenMode::shelves && !desktop_mode_;
}

void Launcher::stripsTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const {
    const auto view = renderer_.viewport();
    const strips_layout::Layout layout{view.width, view.height, settings_.strips_slanted};
    size = view.height;
    x = layout.left(index, selected_, cards_.size());
    y = 0;
    aspect = layout.stripWidth(index, selected_, cards_.size()) / std::max(1.0f, size);
    delay = static_cast<float>(std::min<size_t>(index, 8)) * 0.03f;
}
