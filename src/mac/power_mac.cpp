// power.hpp on macOS: IOKit for sleep and the battery; restart and shutdown go through loginwindow, so running
// apps are asked to close, as from the Apple menu.
#include "../platform/power.hpp"
#include "../platform/process_spawn.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>
#include <IOKit/pwr_mgt/IOPMLib.h>

#include <algorithm>
#include <cmath>
#include <string>

std::vector<PowerAction> availablePowerActions() { // Hibernation is the system's own choice during sleep.
    return {PowerAction::sleep, PowerAction::restart, PowerAction::shutdown};
}

bool performPowerAction(PowerAction action) {
    if (action == PowerAction::hibernate) return false;
    if (action == PowerAction::sleep) {
        const auto port = IOPMFindPowerManagement(MACH_PORT_NULL);
        if (!port) return false;
        const auto result = IOPMSleepSystem(port);
        IOServiceClose(port);
        return result == kIOReturnSuccess;
    }
    const std::string event = action == PowerAction::restart ? "aevtrrst" : "aevtrsdn"; // kAERestart, kAEShutDown.
    const std::vector<std::string> command{"/usr/bin/osascript", "-e", "tell application \"loginwindow\" to «event " + event + "»"};
    pid_t pid = 0;
    if (process_spawn::spawn(command, {}, pid) != 0) return false;
    const auto status = process_spawn::waitExit(pid, std::chrono::seconds(20));
    if (!status) { process_spawn::reapLater(pid); return true; } // It waits for an app that asks to save.
    return *status == 0;
}

void keepAwake(Awake awake) {
    static IOPMAssertionID held = kIOPMNullAssertionID;
    static Awake current = Awake::none;
    if (awake == current) return;
    IOPMAssertionID next = kIOPMNullAssertionID;
    if (awake != Awake::none &&
        IOPMAssertionCreateWithName(awake == Awake::screen ? kIOPMAssertPreventUserIdleDisplaySleep : kIOPMAssertPreventUserIdleSystemSleep, kIOPMAssertionLevelOn,
                                    awake == Awake::screen ? CFSTR("A game is running") : CFSTR("Launchme is downloading"), &next) != kIOReturnSuccess) next = kIOPMNullAssertionID;
    if (held != kIOPMNullAssertionID) IOPMAssertionRelease(held);
    held = next;
    current = awake;
}

std::optional<BatteryStatus> batteryStatus() {
    std::optional<BatteryStatus> result;
    const CFTypeRef snapshot = IOPSCopyPowerSourcesInfo();
    const CFArrayRef sources = snapshot ? IOPSCopyPowerSourcesList(snapshot) : nullptr;
    for (CFIndex i = 0; sources && !result && i < CFArrayGetCount(sources); ++i) {
        const CFDictionaryRef source = IOPSGetPowerSourceDescription(snapshot, CFArrayGetValueAtIndex(sources, i));
        if (!source) continue;
        const auto type = static_cast<CFStringRef>(CFDictionaryGetValue(source, CFSTR(kIOPSTypeKey)));
        if (!type || !CFEqual(type, CFSTR(kIOPSInternalBatteryType))) continue;
        const auto number = [&](CFStringRef key) {
            int value = 0;
            const auto item = static_cast<CFNumberRef>(CFDictionaryGetValue(source, key));
            return item && CFNumberGetValue(item, kCFNumberIntType, &value) ? value : 0;
        };
        const int now = number(CFSTR(kIOPSCurrentCapacityKey)), full = number(CFSTR(kIOPSMaxCapacityKey));
        if (full <= 0) continue;
        const auto charging = static_cast<CFBooleanRef>(CFDictionaryGetValue(source, CFSTR(kIOPSIsChargingKey)));
        result = BatteryStatus{std::clamp(static_cast<int>(std::lround(100.0 * now / full)), 0, 100), charging && CFBooleanGetValue(charging)};
    }
    if (sources) CFRelease(sources);
    if (snapshot) CFRelease(snapshot);
    return result;
}
