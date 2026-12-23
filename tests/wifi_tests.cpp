// The Wi-Fi mark (src/platform/wifi.hpp): levels as percent and arcs, and Linux's table of adapters.
#include "../src/platform/wifi.hpp"
#include <iostream>
#include <string>
static int run() {
    if (wifi::percentOf(-40) != 100 || wifi::percentOf(-50) != 100 || wifi::percentOf(-70) != 50 || wifi::percentOf(-90) != 0 || wifi::percentOf(-120) != 0) return 1;
    if (wifi::bars(0) != 1 || wifi::bars(34) != 2 || wifi::bars(66) != 2 || wifi::bars(67) != 3) return 2;
    const char* head = "Inter-| sta-|   Quality        |   Discarded packets               | Missed | WE\n face | tus | link level noise |  nwid  crypt   frag  retry   misc | beacon | 22\n";
    if (wifi::parseProcWireless(head) || wifi::parseProcWireless("") || wifi::parseProcWireless("wlan0: \n") || wifi::parseProcWireless("wlan0: 0000\n")) return 3;
    const std::string one = std::string(head) + " wlan0: 0000   58.  -70.  -256        0      0      0      0      0        0\n";
    if (wifi::parseProcWireless(one) != 50) return 4;
    if (wifi::parseProcWireless(one + " wlan1: 0000   70.  -45.  -256 0 0 0 0 0 0") != 100 || wifi::parseProcWireless(std::string(head) + " wlan0: 0000    0.     0.     0. 0 0") ) return 5;
    return 0;
}
int main() { const int result = run(); if (result) std::cerr << "wifi_tests failed at " << result << '\n'; return result; }
