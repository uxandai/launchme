// Windows side of power_plan.hpp. The power mode ("Best power efficiency" … "Best performance") is an overlay on the
// Balanced plan; powrprof.dll has its functions since Windows 10 1709, without a header, so they are looked up by name.
// With another plan active the overlay means nothing: the three classic plans are the modes then, those that exist.
#include "power_plan.hpp"
#include "handheld.hpp"

#include <Windows.h>
#include <powrprof.h>
#include <winioctl.h>

#include <algorithm>
#include <cmath>
#include <mutex>

namespace power_plan {
namespace {
constexpr GUID efficiency_overlay{0x961cc777, 0x2547, 0x4f9d, {0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a}};
constexpr GUID performance_overlay{0xded574b5, 0x45a0, 0x4f42, {0x87, 0x37, 0x46, 0x34, 0x5c, 0x09, 0xc2, 0x38}};
constexpr GUID balanced_overlay{};
constexpr GUID saver_plan{0xa1841308, 0x3541, 0x4fab, {0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a}};
constexpr GUID balanced_plan{0x381b4222, 0xf694, 0x41f0, {0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e}};
constexpr GUID performance_plan{0x8c5e7fda, 0xe8bf, 0x4a96, {0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c}};

using ReadOverlay = DWORD(WINAPI*)(GUID*);
using WriteOverlay = DWORD(WINAPI*)(GUID);
template <class Function> Function powerFunction(const char* name) {
    static const HMODULE library = LoadLibraryExW(L"powrprof.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); // Never unloaded.
    return library ? reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(library, name))) : nullptr;
}

std::optional<GUID> activePlan() {
    GUID* active = nullptr;
    if (PowerGetActiveScheme(nullptr, &active) != ERROR_SUCCESS || !active) return std::nullopt;
    const GUID plan = *active;
    LocalFree(active);
    return plan;
}
bool planExists(const GUID& plan) {
    for (ULONG index = 0;; ++index) {
        GUID found{};
        DWORD size = sizeof(found);
        if (PowerEnumerate(nullptr, nullptr, nullptr, ACCESS_SCHEME, index, reinterpret_cast<UCHAR*>(&found), &size) != ERROR_SUCCESS) return false;
        if (IsEqualGUID(found, plan)) return true;
    }
}
const GUID& planOf(Mode mode) { return mode == Mode::saver ? saver_plan : mode == Mode::performance ? performance_plan : balanced_plan; }

void readModes(Status& status) {
    const auto plan = activePlan();
    if (!plan) return;
    if (IsEqualGUID(*plan, balanced_plan)) {
        const auto ask = powerFunction<ReadOverlay>("PowerGetEffectiveOverlayScheme");
        GUID overlay{};
        if (!ask || !powerFunction<WriteOverlay>("PowerSetActiveOverlayScheme") || ask(&overlay) != ERROR_SUCCESS) return;
        status.modes = {Mode::saver, Mode::balanced, Mode::performance};
        // "Better performance", the step between, is Balanced here.
        status.mode = IsEqualGUID(overlay, efficiency_overlay) ? Mode::saver : IsEqualGUID(overlay, performance_overlay) ? Mode::performance : Mode::balanced;
        return;
    }
    for (const auto mode : {Mode::saver, Mode::balanced, Mode::performance}) {
        if (IsEqualGUID(*plan, planOf(mode))) status.mode = mode;
        if (planExists(planOf(mode))) status.modes.push_back(mode);
    }
}

// ---- ASUS ROG Ally ----
// The ASUS System Control Interface driver takes the firmware's DEVS (set) and DSTS (read) calls from any program;
// Armoury Crate and G-Helper set the same limits this way.
constexpr DWORD asus_control = 0x0022240C;
constexpr uint32_t asus_set = 0x53564544, asus_get = 0x53545344;
constexpr uint32_t asus_mode = 0x00120075, asus_sustained = 0x001200A3, asus_slow = 0x001200A0, asus_fast = 0x001200C1;
class Asus {
public:
    Asus() : driver_(CreateFileW(L"\\\\.\\ATKACPI", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~Asus() { if (*this) CloseHandle(driver_); }
    Asus(const Asus&) = delete;
    Asus& operator=(const Asus&) = delete;
    explicit operator bool() const { return driver_ != INVALID_HANDLE_VALUE; }
    std::optional<uint32_t> get(uint32_t device) const {
        const auto answer = call(asus_get, device, 0);
        if (!answer || !(*answer & 0x10000)) return std::nullopt; // Bit 16: the firmware knows this one.
        return *answer & 0xFFFF;
    }
    bool set(uint32_t device, uint32_t value) const { return call(asus_set, device, value) == 1u; }

private:
    std::optional<uint32_t> call(uint32_t method, uint32_t device, uint32_t value) const {
        uint32_t request[4]{method, 8, device, value}, answer[4]{}; // The method, its arguments' length, the arguments.
        DWORD returned = 0;
        if (!DeviceIoControl(driver_, asus_control, request, sizeof request, answer, sizeof answer, &returned, nullptr)) return std::nullopt;
        return answer[0];
    }
    HANDLE driver_;
};

bool pluggedIn() {
    SYSTEM_POWER_STATUS power{};
    return GetSystemPowerStatus(&power) && power.ACLineStatus == 1;
}
std::mutex limit_mutex;
std::optional<int> limit_set; // The firmware does not say which limit is on: the one set here.

void readLimit(Status& status) {
    static const auto model = handheld::model();
    const auto limits = allyLimits(model, status.plugged);
    if (!limits) return;
    const Asus asus;
    if (!asus || !asus.get(asus_sustained) || !asus.get(asus_slow)) return;
    std::lock_guard lock(limit_mutex);
    status.limit = Limit{limits->minimum, limits->maximum, limit_set};
}
}

Status read() {
    Status status;
    status.battery = batteryStatus();
    status.plugged = pluggedIn();
    SYSTEM_BATTERY_STATE state{};
    if (status.battery && CallNtPowerInformation(SystemBatteryState, nullptr, 0, &state, sizeof state) == 0 && state.BatteryPresent) {
        const auto rate = static_cast<LONG>(state.Rate); // Milliwatts, below 0 going out; the lowest value: not known.
        if (state.Rate != 0x80000000 && std::abs(rate) >= 500) {
            status.watts = std::abs(rate) / 1000.0;
            const double left = rate < 0 ? state.RemainingCapacity : state.MaxCapacity > state.RemainingCapacity ? state.MaxCapacity - state.RemainingCapacity : 0;
            const double hours = left / 1000.0 / status.watts;
            if (hours > 0 && hours < 48) status.minutes = static_cast<int>(std::lround(hours * 60));
        }
    }
    readModes(status);
    readLimit(status);
    return status;
}

bool setMode(Mode mode) {
    if (mode == Mode::custom) return false;
    const auto plan = activePlan();
    if (!plan) return false;
    if (!IsEqualGUID(*plan, balanced_plan)) return planExists(planOf(mode)) && PowerSetActiveScheme(nullptr, &planOf(mode)) == ERROR_SUCCESS;
    const auto set = powerFunction<WriteOverlay>("PowerSetActiveOverlayScheme");
    return set && set(mode == Mode::saver ? efficiency_overlay : mode == Mode::performance ? performance_overlay : balanced_overlay) == ERROR_SUCCESS;
}

bool setLimit(std::optional<int> watts) {
    const auto limits = allyLimits(handheld::model(), pluggedIn());
    if (!limits) return false;
    const Asus asus;
    if (!asus) return false;
    std::lock_guard lock(limit_mutex);
    if (!watts) { // Its operating mode chosen again puts the firmware's own limits back.
        const auto mode = asus.get(asus_mode);
        if (!mode || !asus.set(asus_mode, *mode)) return false;
        limit_set.reset();
        return true;
    }
    const int value = std::clamp(*watts, limits->minimum, limits->maximum);
    if (!asus.set(asus_sustained, static_cast<uint32_t>(value)) || !asus.set(asus_slow, static_cast<uint32_t>(std::max(value, limits->slow_minimum)))) return false;
    asus.set(asus_fast, static_cast<uint32_t>(std::max(value, limits->fast_minimum))); // Not on every model.
    limit_set = value;
    return true;
}
}
