#pragma once
// How loud and how high a move's sound is, modelled on a console's home screen:
//  - a subsection or a less important element (menus, drawers, tabs, side buttons) sounds lower and a little quieter;
//  - in a run (a held direction, or moves faster than single presses) the first sound is whole, those after it
//    are barely heard and the one it stops on is whole again;
//  - the end of a list or grid has a low sound of its own, once per press.
// Pure rules, no audio: Audio (audio.cpp) plays what they return.
#include <cstdint>
#include <optional>

namespace navigation_sound {
enum class Weight { main, minor };
struct Tone {
    float pitch = 1, volume = 1; // Multipliers of the chosen sound's own speed and volume.
    bool operator==(const Tone&) const = default;
};

inline constexpr Tone main_tone{1.0f, 1.0f};
inline constexpr Tone minor_tone{0.84f, 0.78f}; // Three semitones down.
inline constexpr Tone edge_tone{0.56f, 0.9f};   // Ten semitones down.
inline constexpr float run_volume = 0.16f;      // Of the element's own volume.
inline constexpr uint64_t run_gap = 110;        // ms: moves closer than this are a run without a held direction (the wheel).
inline constexpr uint64_t settle_free = 170, settle_held = 450; // ms without a move after which a run has stopped.

inline Tone toneOf(Weight weight) { return weight == Weight::minor ? minor_tone : main_tone; }

class Run {
public:
    // A direction goes down (repeats of the same one change nothing); any id but 0.
    void hold(int id) {
        if (held_ == id) return;
        held_ = id;
        held_steps_ = 0;
        edge_played_ = false;
    }
    void release(int id) {
        if (held_ != id) return;
        released_run_ = true;
        held_ = 0;
        held_steps_ = 0;
        edge_played_ = false;
    }
    void releaseAll() { if (held_) release(held_); }
    Tone step(Weight weight, uint64_t now) {
        const bool running = held_ ? held_steps_ > 0 : last_ && now - last_ < run_gap;
        if (held_) ++held_steps_;
        released_run_ = false;
        last_ = now;
        edge_played_ = false;
        auto tone = toneOf(weight);
        landing_.reset();
        if (running) { landing_ = tone; tone.volume *= run_volume; }
        return tone;
    }
    // Nothing further that way; empty while the same press keeps pushing.
    std::optional<Tone> edge(uint64_t now) {
        const bool again = held_ ? edge_played_ : edge_played_ && now - last_ < run_gap;
        landing_.reset(); // The run ends on this sound instead.
        last_ = now;
        edge_played_ = true;
        if (again) return {};
        return edge_tone;
    }
    // Each frame: the whole sound of the element a run stopped on, once.
    std::optional<Tone> settle(uint64_t now) {
        if (!landing_) return {};
        // Once a held direction is let go: at once.
        const uint64_t wait = held_ ? settle_held : released_run_ ? 0 : settle_free;
        if (now - last_ < wait) return {};
        const auto tone = landing_;
        landing_.reset();
        return tone;
    }
    // Another screen or sound took over: the run ends silently.
    void drop() { landing_.reset(); }

private:
    int held_ = 0;
    int held_steps_ = 0;
    uint64_t last_ = 0;
    bool edge_played_ = false;
    bool released_run_ = false;
    std::optional<Tone> landing_;
};
}
