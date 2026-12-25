#pragma once
// Epic's giveaways in the library (src/app/giveaways.cpp).
#include "../net/promos.hpp"

#include <cstdint>
#include <vector>

namespace launcher_state {
struct Giveaways {
    std::vector<promos::Offer> offers; // Free now.
    bool loading = false, turned = false; // turned: the next look is for a change of the day, past the cache.
    uint64_t next = 0;                 // GetTickCount64 of the next look.
    // "Odbierz" was pressed: its page is open, and the account's library is read when the player comes back.
    promos::Offer claim;
    uint64_t claim_until = 0, synced = 0;
    bool claim_left = false;
};
}
