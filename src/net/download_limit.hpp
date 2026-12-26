#pragma once
// The player's speed limit for large downloads (Settings → System): one allowance shared by every download
// running at once. 0: none.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace download_limit {
inline std::atomic_uint64_t bytes_per_second{0};

// After `bytes` arrived: waits until they fit in the limit. Ends early when cancelled or the limit is lifted.
inline void spend(uint64_t bytes, const std::function<bool()>& cancel = {}) {
    using Clock = std::chrono::steady_clock;
    static std::mutex mutex;
    static Clock::time_point paid; // Until when what arrived so far is paid for.
    const auto rate = bytes_per_second.load();
    if (!rate) return;
    Clock::time_point until;
    {
        std::lock_guard lock(mutex);
        // A sleep that ran late, or a slow moment, is made up for: up to a quarter of a second.
        paid = std::max(paid, Clock::now() - std::chrono::milliseconds(250)) + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(static_cast<double>(bytes) / static_cast<double>(rate)));
        until = paid;
    }
    while (Clock::now() < until && bytes_per_second.load() && !(cancel && cancel()))
        std::this_thread::sleep_for(std::min<Clock::duration>(until - Clock::now(), std::chrono::milliseconds(50)));
}
}
