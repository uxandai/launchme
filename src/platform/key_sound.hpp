#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

// The on-screen keyboard's own sounds, made here (16-bit mono, 48 kHz): short soft taps apart from the
// interface's move. Letters differ a little from one to the next, so that fast typing does not drone.
namespace key_sound {

enum class Key { letter, space, erase, shift, done };
inline constexpr int rate = 48000;

inline std::vector<int16_t> samples(Key key, unsigned turn = 0) {
    struct Voice { double from, to, seconds, body; };
    constexpr double steps[] = {1.0, 1.045, 0.965, 1.02, 0.985};
    const double step = key == Key::letter ? steps[turn % 5] : 1.0;
    const Voice voice = key == Key::space ? Voice{520, 430, 0.060, 0.9} : key == Key::erase ? Voice{760, 500, 0.050, 0.8} :
                        key == Key::shift ? Voice{980, 1240, 0.055, 0.6} : key == Key::done ? Voice{784, 784, 0.170, 0.85} : Voice{1080, 900, 0.038, 0.75};
    const int count = static_cast<int>(voice.seconds * rate);
    std::vector<int16_t> pcm(static_cast<size_t>(count));
    double phase = 0;
    uint32_t noise = 0x2545F491u + turn;
    for (int i = 0; i < count; ++i) {
        const double t = static_cast<double>(i) / rate, share = static_cast<double>(i) / count;
        double hertz = std::lerp(voice.from, voice.to, share) * step;
        if (key == Key::done && share > 0.38) hertz = 1174.7; // Two notes: what was typed is taken.
        phase += hertz / rate;
        noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
        const double tap = (static_cast<double>(noise) / 2147483648.0 - 1.0) * std::exp(-t * 900.0) * 0.35; // The finger on the key.
        const double envelope = std::min(1.0, t * 1500.0) * std::pow(1.0 - share, 2.6);
        const double wave = std::sin(2.0 * std::numbers::pi * phase) * voice.body + 0.12 * std::sin(4.0 * std::numbers::pi * phase) + tap;
        pcm[static_cast<size_t>(i)] = static_cast<int16_t>(std::clamp(wave * envelope * 5200.0, -32767.0, 32767.0));
    }
    return pcm;
}

} // namespace key_sound
