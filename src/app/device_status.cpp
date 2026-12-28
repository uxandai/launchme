// The battery and the Wi-Fi on the home screen, for handhelds and laptops: the first items of the bar of hints, which
// every layout has at the bottom. A computer without a battery shows neither.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../platform/power.hpp"
#include "../platform/wifi.hpp"

namespace {
constexpr uint64_t every_ms = 15000;
struct Reading { std::optional<BatteryStatus> battery; std::optional<int> wifi; };
}

// The studio asks too: it shows their switches only where there is a battery, also when both are off.
bool Launcher::deviceStatusWanted() const { return settings_.show_battery || settings_.show_wifi || theme_.open; }

void Launcher::tickDeviceStatus() {
    const auto now = GetTickCount64();
    if (device_status_busy_ || now < device_status_at_ || !deviceStatusWanted() || desktop_mode_ || screen_ != ScreenMode::shelves || device_status_fixed_) return;
    device_status_busy_ = true;
    runOnWorker([wifi = settings_.show_wifi] {
        Reading out;
        out.battery = batteryStatus();
        if (out.battery && wifi) out.wifi = wifiStrength();
        return out;
    }, [](Launcher& app, std::optional<Reading> read) {
        app.device_status_busy_ = false;
        app.device_status_at_ = GetTickCount64() + every_ms;
        if (!read || (read->battery == app.device_battery_ && read->wifi == app.device_wifi_)) return;
        app.device_battery_ = read->battery;
        app.device_wifi_ = read->wifi;
        if (app.themeStudioOpen()) app.themeBuildOptions();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

void Launcher::deviceStatusHints(std::vector<InputHint>& hints) const {
    if (!device_battery_ || screen_ != ScreenMode::shelves || desktop_mode_) return;
    std::vector<InputHint> status;
    if (settings_.show_wifi) status.push_back({HintButton::wifi, {}, {}, !device_wifi_, device_wifi_.value_or(0)});
    if (settings_.show_battery) status.push_back({HintButton::battery, std::to_wstring(device_battery_->percent) + L"%", {}, false, device_battery_->percent, device_battery_->charging});
    hints.insert(hints.begin(), status.begin(), status.end());
}
