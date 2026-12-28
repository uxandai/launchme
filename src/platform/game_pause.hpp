#pragma once
#include "../model/game_session.hpp"

#include <filesystem>
#include <memory>

// A game held still while the in-game overlay is over it (Settings → Tryb gry → Opcje nakładki). Unlike quick resume it
// is short and guards itself: the game goes on when the overlay closes, when the launcher's window stops answering, when
// the game is brought to the front and when the launcher ends, however it ends. Every now and then it runs for a moment,
// because some engines close themselves after half a minute of a thread that does not move. A game with an anti-cheat is
// never touched. Windows only.
namespace game_pause {
// How long it stands at a time, and how long it runs in between.
inline constexpr unsigned rest_ms = 15000, breath_ms = 200;
struct Request {
    GameProcess process;
    void* window = nullptr;       // The game's (HWND): told first that it is behind, and waited for while it owns the screen.
    void* owner = nullptr;        // The launcher's: the game goes on when it stops answering.
    std::filesystem::path journal; // Names the game held, for the next start to wake it (recover).
    unsigned rest = rest_ms;
    bool in_front = false;        // It keeps the focus under the overlay: being in front is no sign the player went back.
};
class Pause {
public:
    virtual ~Pause() = default; // The game goes on at once.
    virtual void padHeld(bool held) = 0; // A button held down: no moment of running, the game could take it for its own.
    virtual bool holding() const = 0;
};
// Null where games cannot be held.
std::unique_ptr<Pause> begin(Request request);
// At the start: a game the last run left standing goes on.
void recover(const std::filesystem::path& journal);

}
