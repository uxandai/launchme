#pragma once
#include "background_work.hpp"
#include "fullscreen_compat.hpp"
#include "game_activity.hpp"
#include "../model/game_fps.hpp"

// Owns no UI pointers. All process inspection and ETW setup/teardown runs on an
// owned worker; the UI consumes only a small latest-value snapshot.
class GameOverlayMonitor {
public:
    struct Snapshot {
        std::optional<GameWindow> target;
        game_fps::Reading fps;
        uint64_t revision = 0;
        // Whether the game holds the display in true exclusive fullscreen, where nothing of ours is seen (Windows).
        fullscreen_compat::Answer exclusive = fullscreen_compat::Answer::unknown;
        std::wstring stranger; // A game was started, and this program in front was not taken for it (for the log).
        bool exclusive_traced = true; // false: Windows gave no frames to look at, and its own word also covers fullscreen that works.
    };
    GameOverlayMonitor();
    ~GameOverlayMonitor();
    void start(BackgroundWork& work);
    void stop();
    void configure(bool enabled, bool fps, HWND retained = nullptr);
    void candidates(std::vector<Game> games);
    void started(std::optional<StartedGame> game); // Whose window it may be when no game of the library is recognized.
    void scaler(uint32_t pid); // Lossless Scaling's process while its picture is over the game; 0: none. Its frames are counted apart.
    Snapshot snapshot() const;
private:
    struct State;
    std::shared_ptr<State> state_;
};
