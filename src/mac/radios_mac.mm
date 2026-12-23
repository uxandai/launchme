// macOS side of radios.hpp: CoreWLAN turns Wi-Fi on and off as the menu bar does. Bluetooth has no public switch.
#include "../platform/radios.hpp"
#include "../platform/wifi.hpp"

#import <CoreWLAN/CoreWLAN.h>

namespace radios {
Status read() {
    Status status;
    @autoreleasepool {
        if (CWInterface* wireless = [[CWWiFiClient sharedWiFiClient] interface]) {
            status.wifi = {true, static_cast<bool>([wireless powerOn]), true};
            if (status.wifi.on) status.signal = wifiStrength();
        }
    }
    status.bluetooth.present = true; // Every Mac of the last ten years.
    status.bluetooth.known = false;
    return status;
}

bool set(Kind kind, bool on) {
    if (kind != Kind::wifi) return false;
    @autoreleasepool {
        CWInterface* wireless = [[CWWiFiClient sharedWiFiClient] interface];
        return wireless && [wireless setPower:on ? YES : NO error:nil];
    }
}
}
