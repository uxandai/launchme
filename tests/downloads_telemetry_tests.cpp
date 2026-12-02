#include "../src/ui/downloads_view.hpp"

#include <cmath>
#include <iostream>

int main() {
    using namespace downloads_ui;

    // 1. Scale ceiling rounds cleanly above peak speed.
    {
        Telemetry t;
        if (std::abs(t.scaleCeilingMbps() - 10.0f) > 0.01f) return 1;
        t.peak_bps = 47.9 * 1024.0 * 1024.0;
        if (std::abs(t.scaleCeilingMbps() - 60.0f) > 0.01f) return 2;
        t.peak_bps = 12.0 * 1024.0 * 1024.0;
        if (std::abs(t.scaleCeilingMbps() - 20.0f) > 0.01f) return 3;
        t.peak_bps = 1250.0 * 1024.0 * 1024.0;
        if (t.scaleCeilingMbps() < 1400.0f) return 4;
    }

    // 2. TelemetryTracker derives speed from byte deltas, holds across short polls, and builds the ring.
    {
        TelemetryTracker tracker;
        const uint64_t mib = 1024ull * 1024ull;
        tracker.update(1000, {{"steam:1", 10 * mib, 1000 * mib, 0, true}});
        if (!tracker.state().samples.empty()) return 10; // Baseline sample only; no delta yet.

        tracker.update(2000, {{"steam:1", 50 * mib, 1000 * mib, 0, true}}); // +40 MiB in 1 s
        if (tracker.state().samples.size() != 1) return 11;
        if (std::abs(tracker.state().samples[0] - 40.0f) > 1.0f) return 12;
        if (std::abs(tracker.speedFor("steam:1") - 40.0 * mib) > mib) return 13;

        // Same counter 1 s later (poll pause): rate holds instead of dropping to zero.
        tracker.update(3000, {{"steam:1", 50 * mib, 1000 * mib, 0, true}});
        if (tracker.state().samples.size() != 2 || tracker.state().samples[1] < 35.0f) return 14;

        // Next jump: +60 MiB over 2 s since last change -> 30 MiB/s blended with 40 MiB/s.
        tracker.update(4000, {{"steam:1", 110 * mib, 1000 * mib, 0, true}});
        if (tracker.state().samples.size() != 3) return 15;
        if (tracker.state().peak_bps < 39.0 * mib || tracker.state().avg_bps <= 0.0) return 16;

        // Ring caps cleanly at Telemetry::sample_count.
        uint64_t t_ms = 5000;
        uint64_t bytes = 110 * mib;
        for (int i = 0; i < 45; ++i) {
            bytes += 25 * mib;
            tracker.update(t_ms, {{"steam:1", bytes, 10000 * mib, 0, true}});
            t_ms += 1000;
        }
        if (tracker.state().samples.size() != Telemetry::sample_count) return 17;

        // Idle for > 30 s then new download starts a fresh session.
        tracker.update(t_ms, {});
        if (tracker.state().current_bps != 0.0) return 18;
        tracker.update(t_ms + 35000, {{"steam:2", 0, 500 * mib, 12.0 * mib, true}});
        if (tracker.state().samples.size() != 1) return 19;
        if (std::abs(tracker.state().samples[0] - 12.0f) > 0.5f) return 20;
    }

    // 3. StorageSummary shares and remaining percentage.
    {
        StorageSummary s;
        s.root = L"D:\\";
        s.label = L"Games";
        s.capacity = 2000ull * 1024 * 1024 * 1024;
        s.free = 1200ull * 1024 * 1024 * 1024;
        s.queued = 200ull * 1024 * 1024 * 1024;
        if (!s.valid()) return 30;
        if (std::abs(s.usedShare() - 0.40f) > 0.01f) return 31;
        if (std::abs(s.queuedShare() - 0.10f) > 0.01f) return 32;
        if (s.freePercentAfter() != 50) return 33;
    }

    // 4. Formatting helpers (Polish comma vs English dot).
    {
        if (formatSpeed(47.3 * 1024.0 * 1024.0, true) != L"47,3 MB/s") return 40;
        if (formatSpeed(47.3 * 1024.0 * 1024.0, false) != L"47.3 MB/s") return 41;
        if (formatSpeed(512.0 * 1024.0, true) != L"512 KB/s") return 42;
        if (formatEta(18) != L"18 s") return 43;
        if (formatEta(125) != L"2 min 5 s") return 44;
        if (formatEta(3660) != L"1 h 1 min") return 45;
        if (formatStorageSize(1288490189ull, true) != L"1,2 GB") return 46;
    }

    std::cout << "Downloads telemetry tests passed\n";
    return 0;
}
