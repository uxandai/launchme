#include "wifi.hpp"
#include "ascii_text.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>

namespace wifi {
// "wlan0: 0000   58.  -52.  -256        0      0 …": status, link quality, level in dBm.
std::optional<int> parseProcWireless(std::string_view text) {
    std::optional<int> best;
    while (!text.empty()) {
        const auto end = text.find('\n');
        const std::string line(text.substr(0, end));
        text = end == text.npos ? std::string_view{} : text.substr(end + 1);
        const auto colon = line.find(':');
        if (colon == line.npos) continue; // The two lines of headings have none.
        const char* at = line.c_str() + colon + 1;
        char* next = nullptr;
        std::strtol(at, &next, 16);
        if (next == at) continue;
        double values[2]{};
        bool read = true;
        for (auto& value : values) {
            at = next;
            while (*at == ' ' || *at == '.') ++at;
            value = std::strtod(at, &next);
            read = read && next != at;
        }
        if (!read || values[1] >= 0 || values[1] < -200) continue; // Not connected, or a driver without levels.
        best = std::max(best.value_or(0), percentOf(static_cast<int>(values[1])));
    }
    return best;
}
}

#ifdef _WIN32
#include <windows.h>
#include <wlanapi.h>

// wlanapi.dll is not on every edition of Windows, so it is asked for only here.
std::optional<int> wifiStrength() {
    const HMODULE library = LoadLibraryExW(L"wlanapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return std::nullopt;
    const auto open = reinterpret_cast<decltype(&WlanOpenHandle)>(reinterpret_cast<void*>(GetProcAddress(library, "WlanOpenHandle")));
    const auto close = reinterpret_cast<decltype(&WlanCloseHandle)>(reinterpret_cast<void*>(GetProcAddress(library, "WlanCloseHandle")));
    const auto list = reinterpret_cast<decltype(&WlanEnumInterfaces)>(reinterpret_cast<void*>(GetProcAddress(library, "WlanEnumInterfaces")));
    const auto ask = reinterpret_cast<decltype(&WlanQueryInterface)>(reinterpret_cast<void*>(GetProcAddress(library, "WlanQueryInterface")));
    const auto release = reinterpret_cast<decltype(&WlanFreeMemory)>(reinterpret_cast<void*>(GetProcAddress(library, "WlanFreeMemory")));
    std::optional<int> best;
    HANDLE client = nullptr;
    DWORD version = 0;
    if (open && close && list && ask && release && open(2, nullptr, &version, &client) == ERROR_SUCCESS) {
        WLAN_INTERFACE_INFO_LIST* found = nullptr;
        if (list(client, nullptr, &found) == ERROR_SUCCESS && found) {
            for (DWORD i = 0; i < found->dwNumberOfItems; ++i) {
                const auto& one = found->InterfaceInfo[i];
                if (one.isState != wlan_interface_state_connected) continue;
                DWORD size = 0;
                void* data = nullptr;
                if (ask(client, &one.InterfaceGuid, wlan_intf_opcode_rssi, nullptr, &size, &data, nullptr) != ERROR_SUCCESS || !data) continue;
                if (size >= sizeof(LONG)) best = std::max(best.value_or(0), wifi::percentOf(static_cast<int>(*static_cast<const LONG*>(data))));
                release(data);
            }
            release(found);
        }
        close(client, nullptr);
    }
    FreeLibrary(library);
    return best;
}
#elif !defined(__APPLE__) // macOS: src/mac/wifi_mac.mm.
#include "file_io.hpp"
std::optional<int> wifiStrength() { return wifi::parseProcWireless(file_io::readText("/proc/net/wireless", 16 * 1024)); }
#endif
