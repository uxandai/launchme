// Kafle and Blades (hub_layout.hpp, hub_renderer.cpp): the category's games in a row with the focused one unfolded,
// the places' tiles under it, always there. Blades shows the same page between upright tabs.
#include "launcher.hpp"
#include "../ui/hub_layout.hpp"

bool Launcher::hubActive() const {
    using Home = AppSettings::HomeLayout;
    return (settings_.home_layout == Home::hub || settings_.home_layout == Home::blades) && screen_ == ScreenMode::shelves && !desktop_mode_;
}
bool Launcher::bladesActive() const { return hubActive() && settings_.home_layout == AppSettings::HomeLayout::blades; }

hub_layout::Layout Launcher::hubLayout() const {
    const auto view = renderer_.viewport();
    if (bladesActive()) return blade_layout::Layout{view.width, view.height}.page();
    return {view.width, view.height};
}

void Launcher::hubTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const {
    hubLayout().target(index, selected_, x, y, size, aspect);
    delay = static_cast<float>(std::min<size_t>(index, 8)) * 0.03f;
}
