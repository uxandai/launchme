// Motion between screens: what fades out over the next frame and where a new row of tiles comes in from
// (src/ui/motion_renderer.cpp draws it). Animacje przejść ekranów off: none of it.
#include "launcher.hpp"

#include <cmath>

bool Launcher::fadesWanted() const {
#ifdef LAUNCHME_UI_TEST
    if (!screen_motion_for_test_) return false;
#else
    if (!runtime_started_) return false;
#endif
    return settings_.screen_transitions && !library_transition_ && !closing_ && !launchAnimationActive() && boot_logo_seconds_ < 0;
}

// The windows that close at once. Those with a way out of their own (Edytuj metadane, the properties, Aurelia, the drawers…) are not here.
void Launcher::fadeWindows() {
    const bool open[]{exit_prompt_.has_value(), power_menu_.has_value(), tour_.open, whats_new_.open, theme_.open, companion_.picker.open, fileBrowserOpen(), libraryDialogOpen(),
                      identifyOpen(), bulkCoversOpen(), dualSenseSetupOpen(), gogInstallOpen(), emuSetupOpen(), recompOpen()};
    uint32_t now = 0;
    for (size_t i = 0; i < std::size(open); ++i) now |= open[i] ? 1u << i : 0u;
    if ((fade_windows_ & ~now) && fadesWanted()) ++fade_serial_;
    fade_windows_ = now;
}

// The old row fades with the last frame, the new one comes 32 px. A category after another in a moment (a held LB): from
// the third on they only fade.
void Launcher::slideRow(int direction) {
    if (!direction || !fadesWanted() || desktop_mode_ || xmbActive() || flixActive() || metroActive() || bladesActive()) return;
    slide_run_ = slide_age_ < 1 ? slide_run_ + 1 : 0;
    ++fade_serial_;
    const float way = slide_run_ < 2 ? 32.0f * static_cast<float>(direction) : 0.0f;
    slide_x_ = slide_down_ ? 0 : way;
    slide_y_ = slide_down_ ? way : 0;
    slide_age_ = 0;
}

std::pair<float, float> Launcher::slideShift() const {
    if (slide_age_ >= 1) return {0.0f, 0.0f};
    const float left = std::pow(1 - slide_age_, 3.0f);
    return {std::round(slide_x_ * left * 4) / 4, std::round(slide_y_ * left * 4) / 4};
}
