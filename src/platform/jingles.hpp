#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

// launchme's own short tunes, made here (16-bit mono, 48 kHz): the start, the exit (the same notes back
// down), the logo's (src/ui/boot_logo_renderer.cpp keeps its times) and the achievement card's, usual and
// rare (src/ui/achievement_toast_view.hpp keeps theirs: the picture lands, the card opens, light crosses it).
namespace jingles {

enum class Tune { start, exit, logo, achievement, rare_achievement };
inline constexpr int rate = 48000;

namespace detail {
struct Note { double at, hertz, length, level; };
// A soft bell: a few partials, the higher ones gone sooner.
inline void bell(std::vector<double>& out, const Note& note) {
    constexpr double ratio[] = {1.0, 2.0, 3.01, 4.17, 0.5}, share[] = {1.0, 0.42, 0.16, 0.09, 0.30}, decay[] = {1.0, 1.7, 2.6, 4.2, 0.9};
    const auto first = static_cast<size_t>(note.at * rate), count = static_cast<size_t>(note.length * rate);
    for (size_t i = 0; i < count && first + i < out.size(); ++i) {
        const double t = static_cast<double>(i) / rate, left = 1.0 - static_cast<double>(i) / static_cast<double>(count);
        const double open = std::min(1.0, t * 220.0) * std::min(1.0, left * 6.0);
        double wave = 0;
        for (int k = 0; k < 5; ++k) wave += share[k] * std::exp(-t * 3.4 * decay[k] / note.length) * std::sin(2.0 * std::numbers::pi * note.hertz * ratio[k] * t);
        out[first + i] += wave * open * note.level;
    }
}
} // namespace detail

inline std::vector<int16_t> samples(Tune tune, double volume = 1.0) {
    using detail::Note;
    constexpr double d4 = 293.66, a4 = 440.0, d5 = 587.33, e5 = 659.26, f5 = 739.99, a5 = 880.0, d3 = 146.83, d6 = 1174.66, e6 = 1318.51;
    std::vector<Note> notes;
    double seconds = 1.9;
    if (tune == Tune::start) notes = {{0.00, d4, 1.5, 0.55}, {0.11, a4, 1.4, 0.50}, {0.22, d5, 1.4, 0.55}, {0.36, f5, 1.5, 0.60}, {0.00, d3, 1.8, 0.35}};
    else if (tune == Tune::exit) { notes = {{0.00, f5, 0.60, 0.50}, {0.10, d5, 0.65, 0.48}, {0.20, a4, 0.70, 0.48}, {0.32, d4, 0.66, 0.55}}; seconds = 0.99; }
    else if (tune == Tune::achievement) {
        notes = {{0.00, d4, 0.7, 0.34}, {0.10, a5, 1.1, 0.42}, {0.27, d6, 1.5, 0.52}, {0.27, a5, 1.3, 0.22}, {0.27, f5, 1.3, 0.24}, {0.72, 2 * d6, 0.7, 0.07}};
        seconds = 1.8;
    } else if (tune == Tune::rare_achievement) {
        // The same call, answered higher, over a full chord, with a glitter after it.
        notes = {{0.00, d4, 0.8, 0.36}, {0.10, a5, 1.0, 0.40}, {0.24, d6, 1.1, 0.44}, {0.40, 2 * f5, 1.3, 0.42}, {0.58, 2 * a5, 1.9, 0.36},
                 {0.58, d5, 2.2, 0.34}, {0.58, f5, 2.1, 0.28}, {0.58, a5, 2.1, 0.26}, {0.58, d3, 2.4, 0.40},
                 {0.86, 2 * d6, 0.8, 0.08}, {0.96, 2 * e6, 0.7, 0.06}, {1.06, 4 * f5, 0.7, 0.06}, {1.18, 4 * a5, 0.9, 0.05}};
        seconds = 3.0;
    } else {
        // The arch is drawn (a rising sweep), the threshold lands, the name comes letter by letter, the gate opens.
        notes = {{0.72, d3, 2.4, 0.60}, {0.72, d4, 2.2, 0.50}, {0.74, a4, 2.0, 0.40}, {0.92, d5, 1.6, 0.36}, {1.06, e5, 1.5, 0.30}, {1.20, f5, 1.6, 0.38}, {2.05, a5, 1.2, 0.26}, {2.13, 2 * d5, 1.1, 0.20}};
        seconds = 3.4;
    }
    std::vector<double> out(static_cast<size_t>(seconds * rate), 0.0);
    for (const auto& note : notes) detail::bell(out, note);
    if (tune == Tune::logo) {
        // Air through a filter that opens with the arch, and again as the gate is passed.
        uint32_t noise = 0x9E3779B9u;
        double low = 0, band = 0;
        for (size_t i = 0; i < out.size(); ++i) {
            const double t = static_cast<double>(i) / rate;
            const double arch = t < 0.76 ? std::pow(t / 0.76, 1.6) : std::exp(-(t - 0.76) * 14.0);
            const double gate = t < 2.05 ? 0.0 : std::exp(-std::pow((t - 2.55) / 0.30, 2.0));
            const double open = std::max(arch, gate), cutoff = 220.0 + 2600.0 * open;
            noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
            const double air = static_cast<double>(noise) / 2147483648.0 - 1.0, f = 2.0 * std::sin(std::numbers::pi * cutoff / rate);
            low += f * band;
            band += f * (air - low - 0.55 * band);
            out[i] += band * open * (gate > arch ? 0.10 : 0.16);
        }
    }
    // A small room: two quiet echoes.
    for (const auto& [delay, amount] : {std::pair{0.083, 0.22}, std::pair{0.137, 0.16}}) {
        const auto back = static_cast<size_t>(delay * rate);
        for (size_t i = back; i < out.size(); ++i) out[i] += out[i - back] * amount;
    }
    std::vector<int16_t> pcm(out.size());
    const size_t fade = static_cast<size_t>(0.05 * rate);
    for (size_t i = 0; i < out.size(); ++i) {
        const double end = std::min(1.0, static_cast<double>(out.size() - i) / static_cast<double>(fade));
        pcm[i] = static_cast<int16_t>(std::clamp(std::tanh(out[i] * 0.55) * 15500.0 * end * volume, -32767.0, 32767.0));
    }
    return pcm;
}

} // namespace jingles
