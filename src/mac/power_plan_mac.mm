// macOS side of power_plan.hpp: the battery with its draw, and whether Low Power Mode is on. Changing that takes an
// administrator's password (pmset), so the page only shows it and opens System Settings.
#include "../platform/power_plan.hpp"

#import <Foundation/Foundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/ps/IOPowerSources.h>

#include <cmath>

namespace power_plan {
namespace {
std::optional<double> number(io_service_t battery, CFStringRef key) {
    const CFTypeRef value = IORegistryEntryCreateCFProperty(battery, key, kCFAllocatorDefault, 0);
    if (!value) return std::nullopt;
    long long result = 0;
    const bool read = CFGetTypeID(value) == CFNumberGetTypeID() && CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberLongLongType, &result);
    CFRelease(value);
    return read ? std::optional<double>(static_cast<double>(result)) : std::nullopt;
}
}

Status read() {
    Status status;
    status.battery = batteryStatus();
    if (!status.battery) return status;
    const auto left = IOPSGetTimeRemainingEstimate(); // Seconds; below 0: on the charger, or not worked out yet.
    status.plugged = left == kIOPSTimeRemainingUnlimited;
    if (left > 0) status.minutes = static_cast<int>(std::lround(left / 60));
    if (const auto battery = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSmartBattery"))) {
        const auto amperes = number(battery, CFSTR("InstantAmperage")), volts = number(battery, CFSTR("Voltage")); // mA (below 0 going out), mV.
        if (amperes && volts) {
            const double watts = std::abs(*amperes) * *volts / 1e6;
            if (watts >= 0.5 && watts < 300) status.watts = watts;
        }
        IOObjectRelease(battery);
    }
    @autoreleasepool {
        if (@available(macOS 12.0, *)) status.low_power = [[NSProcessInfo processInfo] isLowPowerModeEnabled];
    }
    return status;
}
bool setMode(Mode) { return false; }
bool setLimit(std::optional<int>) { return false; }
}
