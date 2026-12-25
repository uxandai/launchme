#pragma once
// Opcje uruchamiania → Wersje: one game started in several ways (online without anything, mods with options or a
// program of their own), each under the player's own name. One tile, one play time; Graj asks which every time.
#include <string>
#include <vector>

namespace launch_sets {
inline constexpr size_t most = 5, max_name = 60, max_options = 1000; // max_options: bytes, a library-state.ini field.
// Its options take the place of the game's own. program empty: the same as the game's.
struct Set {
    std::wstring name, options, program;
    bool operator==(const Set&) const = default;
};
struct Sets {
    std::wstring original;  // The player's name for the game as it is; empty: "Oryginał".
    std::vector<Set> sets;  // Never empty when kept.
    int last = 0;           // Started last: 0 the original, 1… a set.
    bool operator==(const Sets&) const = default;
};
}
