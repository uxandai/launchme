#pragma once
// The mode of the display a window is on, for the Guide overlay's glass game bar: resolution, refresh rate, HDR
// and variable refresh (VRR). VRR has no Windows query: the monitor's EDID says whether it can (AMD FreeSync's
// vendor block or the HDMI Forum's VRR range), and Windows' own "Variable refresh rate" switch whether it is
// allowed. The GPU driver's own switch (G-SYNC, FreeSync) stays unknown. Linux: nothing (nullopt).
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace display_mode {
struct Range {
    int min = 0, max = 0; // Hz.
    bool operator==(const Range&) const = default;
};
enum class Vrr { unknown, off, on };
struct Info {
    int width = 0, height = 0, hz = 0;
    bool hdr = false;
    Vrr vrr = Vrr::unknown;
    Range vrr_range; // When the EDID gives it.
    bool operator==(const Info&) const = default;
};

// The display a window is on (null: the primary one).
std::optional<Info> query(void* window);

// The variable refresh range an EDID announces: AMD's FreeSync block (OUI 00-00-1A) or the HDMI Forum's
// VRRmin/VRRmax (HF-VSDB, OUI C4-5D-D8, or its HF-SCDB twin), in the CTA-861 extensions. nullopt: none.
inline std::optional<Range> edidVrr(const std::vector<uint8_t>& edid) {
    static constexpr uint8_t header[8]{0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    if (edid.size() < 128 || !std::equal(header, header + 8, edid.begin())) return std::nullopt;
    const size_t blocks = std::min<size_t>(edid[126], edid.size() / 128 - 1);
    std::optional<Range> found;
    // The HDMI Forum's payload, from its version byte: VRRmin in byte 6 (6 bits), VRRmax in bytes 6-7 (10 bits).
    const auto hdmi = [&](const uint8_t* x, size_t length) {
        if (length < 8) return;
        const int low = x[6] & 0x3F, high = ((x[6] & 0xC0) << 2) | x[7];
        if (high > low && low > 0 && !found) found = Range{low, high};
    };
    for (size_t block = 1; block <= blocks; ++block) {
        const uint8_t* b = edid.data() + block * 128;
        if (b[0] != 0x02) continue; // CTA-861 only.
        const size_t end = std::min<size_t>(b[2] >= 4 ? b[2] : 4, 127);
        for (size_t at = 4; at < end;) {
            const int tag = b[at] >> 5;
            const size_t length = b[at] & 0x1F;
            if (at + 1 + length > end) break;
            const uint8_t* data = b + at + 1;
            if (tag == 3 && length >= 3) { // Vendor-specific: the OUI first, least significant byte first.
                const uint32_t oui = data[0] | data[1] << 8 | data[2] << 16;
                if (oui == 0x00001A && length >= 7 && data[5] > 0 && data[6] > data[5]) found = Range{data[5], data[6]}; // FreeSync.
                else if (oui == 0xC45DD8) hdmi(data + 3, length - 3);
            } else if (tag == 7 && length >= 4 && data[0] == 0x79) hdmi(data + 3, length - 3); // HF-SCDB: two bytes, then the same.
            at += 1 + length;
        }
    }
    return found;
}
}
