#pragma once
// The times of launchme's logo at the start of Tryb TV, in seconds: the arch draws itself, its threshold
// slides in, the name comes letter by letter; it goes to black, and the home screen or the profiles come
// out of it. Quick on purpose: under two seconds. Drawn in boot_logo_renderer.cpp, run in
// src/app/boot_video.cpp, heard in jingles.hpp.
namespace boot_logo {
inline constexpr float arch = 0.50f, threshold = 0.47f, threshold_for = 0.15f, letters = 0.58f, letter_step = 0.035f, letter_for = 0.26f;
inline constexpr float leaves = 1.25f, leaves_for = 0.18f, opens = leaves + leaves_for, total = opens + 0.38f;
// A longer frame slows it down; how long the logo waits for the home screen's first cover.
inline constexpr float longest_frame = 0.034f, longest_hold = 0.8f;
}
