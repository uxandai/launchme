// Another program's window to the front on macOS (process_freeze.hpp): a game after it was resumed.
#include "../platform/process_freeze.hpp"

#import <AppKit/AppKit.h>

namespace process_freeze {
bool focus(const std::vector<GameProcess>& processes) {
    @autoreleasepool {
        for (const auto& process : processes) {
            NSRunningApplication* const app = [NSRunningApplication runningApplicationWithProcessIdentifier:static_cast<pid_t>(process.pid)];
            // Only a program with windows: a game's helpers (a server, a crash reporter) have none to show.
            if (!app || app.terminated || app.activationPolicy == NSApplicationActivationPolicyProhibited || !alive({process})) continue;
            if (app.hidden) [app unhide];
            if (@available(macOS 14.0, *)) { // Activation is a hand-over there: the program in front gives it away.
                if (NSApp.active) [NSApp yieldActivationToApplication:app];
                if ([app activateFromApplication:NSRunningApplication.currentApplication options:NSApplicationActivateAllWindows]) return true;
            }
            if ([app activateWithOptions:NSApplicationActivateAllWindows]) return true;
        }
        return false;
    }
}
}
