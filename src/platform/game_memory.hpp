#pragma once
#include "../model/game_session.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

// What running and suspended games hold in RAM and in the graphics card's own memory, as Task Manager counts them
// (Windows) or from Linux process and driver statistics (zero when unavailable). Slow enough for a worker.
namespace game_memory {
struct Usage {
    uint64_t ram = 0, vram = 0;
    bool operator==(const Usage&) const = default;
};
// One answer for each game's processes, in order.
std::vector<Usage> of(const std::vector<std::vector<GameProcess>>& games);
// The graphics card's own memory: in use by everything, and all of it; zeros where there is none.
struct Card { uint64_t used = 0, total = 0; };
Card card();
// Which of the suspended games to close when the card is nearly full: the one holding the most of it, when that would
// help (1 GB); -1: none.
int worthClosing(const std::vector<Usage>& suspended, const Card& card);
// The process an instance of the "GPU Process Memory" counter is about ("pid_1234_luid_0x…_phys_0"); 0: none.
uint32_t counterProcess(std::wstring_view instance);
}
