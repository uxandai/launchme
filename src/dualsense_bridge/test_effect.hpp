#pragma once

namespace pad_test {
enum Effect { stop, microphone, speaker, sweep, resistance, breakaway, vibration };
constexpr int duration(int effect) {
    return effect == microphone ? 10000 : effect == speaker || effect == sweep ? 4000 :
           effect >= resistance && effect <= vibration ? 6000 : 0;
}
constexpr bool audio(int effect) { return effect == speaker || effect == sweep; }
}
