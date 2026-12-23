#pragma once
// The strength of the wireless network this computer is on, for the home screen's status (src/app/device_status.cpp).
// Never its name: macOS and Windows ask for the location for that, and the mark does not need it.
#include <optional>
#include <string_view>

// 0..100; empty without a wireless adapter or while it is not connected. Asks the system: call it on a worker.
std::optional<int> wifiStrength();

namespace wifi {
// dBm as people see it: -50 and better is full, -90 is nothing.
constexpr int percentOf(int dbm) { return dbm >= -50 ? 100 : dbm <= -90 ? 0 : (dbm + 90) * 100 / 40; }
constexpr int bars(int percent) { return percent >= 67 ? 3 : percent >= 34 ? 2 : 1; } // The arcs lit, of three.
std::optional<int> parseProcWireless(std::string_view text); // Linux's /proc/net/wireless; the best of several adapters.
}
