#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// Which suspended games leave RAM (Settings → Szybkie wznawianie): `in_ram` holds the bytes each has there, the one
// suspended first in front. The oldest go until the others fit in `keep`; 0 lets none stay.
namespace suspended_memory {
inline constexpr uint64_t worth_moving = 64ull << 20; // Less than this is what stays of a game already moved.
inline std::vector<size_t> toDisk(const std::vector<uint64_t>& in_ram, uint64_t keep) {
    uint64_t total = 0;
    for (const auto bytes : in_ram) total += bytes;
    std::vector<size_t> result;
    for (size_t i = 0; i < in_ram.size() && total > keep; ++i) {
        if (in_ram[i] < worth_moving) continue;
        result.push_back(i);
        total -= in_ram[i];
    }
    return result;
}
}
