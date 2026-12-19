#pragma once
#include <array>
#include <cstdint>
#include <span>

namespace dualsense_input {
// A 0x31 report can also contain compressed microphone audio. Only the low
// nibble selects the payload, the high nibble counts Bluetooth packets.
inline bool control(std::span<const std::uint8_t> report) {
    if (report.size() != 78 || report[0] != 0x31 || (report[1] & 15) != 1 || (report[9] & 15) > 8)
        return false;
    std::uint32_t crc = 0xffffffff;
    const auto add = [&](std::uint8_t byte) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    };
    add(0xa1); // HIDP input prefix, stripped by Windows.
    for (auto byte : report.first(74)) add(byte);
    for (int i = 0; i < 4; ++i)
        if (report[74 + i] != static_cast<std::uint8_t>(~crc >> (8 * i))) return false;
    return true;
}

inline constexpr std::uint64_t stale_ms = 180;

inline constexpr auto neutralUsb() {
    std::array<std::uint8_t, 64> report{};
    report[0] = 1;
    report[1] = report[2] = report[3] = report[4] = 128;
    report[8] = 8; // Hat released.
    report[33] = report[37] = 0x80; // Both touch contacts up.
    report[53] = 0xf0; // No battery estimate.
    return report;
}
}
