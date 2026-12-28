#pragma once
// The keyboard over a game that minimizes itself as soon as another window has the focus: the in-game overlay then stands
// over it without the focus, and what is typed is taken here on its way to the game and handed to the overlay instead.
// What to take is pure (Filter); the hook is Windows only.
#include <bitset>
#include <cstdint>
#include <memory>

namespace overlay_keyboard {

struct Key {
    uint16_t code = 0; // A virtual key.
    bool down = false;
    bool shift = false, control = false, alt = false, alt_gr = false, windows = false; // Held at that moment.
};
struct Chord { bool shift = false, control = false; uint16_t code = 0; }; // The overlay's own shortcut; code 0: none.

class Filter {
public:
    explicit Filter(Chord chord = {}) : chord_(chord) {}
    // Down before the overlay opened: the game's until it is let go, or it would stay down there.
    void held(uint16_t code) { if (code < theirs_.size()) theirs_.set(code); }
    // True: the overlay's, the game never sees it. `open`: the overlay is still there; after it only the keys it took
    // are held back, until they are let go, so the Esc that closed it does not go on in the game.
    bool take(const Key& key, bool open);
    bool idle() const { return ours_.none(); }
private:
    Chord chord_;
    std::bitset<256> ours_, theirs_;
};

class Capture {
public:
    virtual ~Capture() = default;
    virtual void close() = 0;      // The overlay is gone.
    virtual bool idle() const = 0; // Nothing taken is still down: it may go.
};
// Windows puts a window of its own in the place of one that has not answered for five seconds, a game held still among
// them: true when `front` is the one that stands for `game`.
bool standsFor(void* front, void* game);
// On the thread that made `overlay` (it needs its messages). Null: refused, or not Windows.
std::unique_ptr<Capture> capture(void* overlay, void* game, Chord chord);

} // namespace overlay_keyboard
