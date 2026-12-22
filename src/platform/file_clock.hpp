#pragma once
// A file's time on the system clock; Apple's libc++ has no std::chrono::clock_cast.
#include <chrono>
#include <filesystem>

namespace file_clock {
inline auto toSystem(std::filesystem::file_time_type time) {
#ifdef __APPLE__
    return std::filesystem::file_time_type::clock::to_sys(time);
#else
    return std::chrono::clock_cast<std::chrono::system_clock>(time);
#endif
}
}
