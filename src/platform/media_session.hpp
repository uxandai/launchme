#pragma once

#include <string>

namespace media_session {

struct State {
    bool active = false;
    bool playing = false;
    bool can_play_pause = false;
    bool can_next = false;
    bool can_previous = false;
    std::wstring title;
    std::wstring artist;
    std::wstring app_name;
    bool operator==(const State&) const = default;
};

enum class Command { play_pause, next, previous };

// Polls the active OS media session (Windows SMTC / Linux MPRIS). Safe to call from a worker thread.
State poll();
// Sends a transport command to the active OS media session. Safe to call from a worker thread.
bool send(Command command);

} // namespace media_session
