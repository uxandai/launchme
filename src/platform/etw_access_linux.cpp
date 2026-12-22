// Linux: and macOS: there is no ETW; the frames come from the game's own start (game_hud.hpp), so nothing is ever missing or grantable.
#include "etw_access.hpp"

namespace etw_access {
State state() { return State::unknown; }
bool grant() { return false; }
}
