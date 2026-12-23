#pragma once
// The times of launchme's logo at the start of Tryb TV, in seconds: the arch draws itself, its threshold
// slides in, the name comes letter by letter, then the way leads through the gate to the home screen.
// Drawn in boot_logo_renderer.cpp, run in src/app/boot_video.cpp, heard in jingles.hpp.
namespace boot_logo {
inline constexpr float arch = 0.74f, threshold = 0.70f, threshold_for = 0.22f, letters = 0.90f, letter_step = 0.055f, letter_for = 0.34f;
inline constexpr float leaves = 2.05f, name_goes = 0.24f, gate = 2.20f, total = 3.0f;
}
