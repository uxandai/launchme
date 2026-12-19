#pragma once
#include "../model/devices.hpp"
#include <algorithm>
#include <chrono>

namespace devices {
struct ControllerTiming {
    // Measure arrivals at the reader, not the frame rate of read().
    using Clock = std::chrono::steady_clock;
    Clock::time_point start{}, last{};
    int gaps = 0, longest = 0;
    devices::ReportTiming timing;
    void observe() {
        const auto now = Clock::now();
        if (last == Clock::time_point{} || now - last > std::chrono::seconds(1)) {
            start = last = now;
            gaps = longest = 0;
            timing = {};
            return;
        }
        const auto ms = [](auto d) { return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(d).count()); };
        longest = std::max(longest, ms(now - last));
        last = now;
        ++gaps;
        const int elapsed = ms(now - start);
        if (elapsed < 1000) return;
        timing = {std::max(1, (elapsed + gaps / 2) / gaps), longest <= 16 ? 4 : longest <= 33 ? 3 : longest <= 80 ? 2 : 1};
        start = now;
        gaps = longest = 0;
    }
    ReportTiming current() const {
        return Clock::now() - last < std::chrono::milliseconds(180) ? timing : ReportTiming{};
    }
};
}
