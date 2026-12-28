#pragma once
// Gablota's consoles in 3D in Launcher (src/app/console_pack.cpp).
#include "../ui/console_model.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace launcher_state {
struct ConsolePackState {
    bool busy = false;
    uint64_t received = 0, total = 0;
    std::wstring failure;       // Why the last download did not end well.
    bool renewed = false;       // An older pack was already asked for again in this run.
    mutable int present = -1;   // consolePackPresent's answer (-1: look again).
    std::map<std::string, console_model::Exhibit> models; // Read so far; empty: missing or damaged.
    std::string reading;        // The one a worker reads now.
};
} // namespace launcher_state
