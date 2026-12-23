#pragma once
// The computer's Wi-Fi and Bluetooth as switches, for the drawer's Sieć page (src/app/drawer_page.cpp): whether there
// is one, whether it is on, and turning it on or off without administrator rights.
//   Windows  Windows.Devices.Radios, as the switches of the quick settings.
//   Linux    NetworkManager and BlueZ over D-Bus.
//   macOS    CoreWLAN; Bluetooth has no public switch there, so its row opens System Settings.
// Networks are never listed and never named: every system asks for the location for that (see wifi.hpp).
#include <optional>

namespace radios {
enum class Kind { wifi, bluetooth };
struct Radio {
    bool present = false, on = false;
    bool switchable = false; // Launchme can turn it on and off (not a hardware switch, not another's rule).
    bool known = true;       // False: there is one, but the system does not tell its state (macOS' Bluetooth).
    bool operator==(const Radio&) const = default;
};
struct Status {
    Radio wifi, bluetooth;
    std::optional<int> signal; // The network's strength, 0..100; empty while not connected.
    bool operator==(const Status&) const = default;
};
// Both ask the system: call them on a worker.
Status read();
bool set(Kind kind, bool on);
}
