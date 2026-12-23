// The strength of the Wi-Fi network (src/platform/wifi.hpp). CoreWLAN gives the level without asking for the location;
// only the network's name would need that.
#include "../platform/wifi.hpp"

#import <CoreWLAN/CoreWLAN.h>

std::optional<int> wifiStrength() {
    @autoreleasepool {
        CWInterface* interface_now = [[CWWiFiClient sharedWiFiClient] interface];
        if (!interface_now || ![interface_now powerOn]) return std::nullopt;
        const NSInteger level = [interface_now rssiValue];
        if (level >= 0) return std::nullopt; // 0: not connected.
        return wifi::percentOf(static_cast<int>(level));
    }
}
