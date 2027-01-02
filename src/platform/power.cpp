#include "power.hpp"

#ifdef _WIN32
#include <Windows.h>
#include <objbase.h>
#include <powrprof.h>
#include <shellapi.h>
#include <string>
#endif

namespace {
windows_hibernation::State hibernationState(const SYSTEM_POWER_CAPABILITIES& caps) {
    return windows_hibernation::classify(caps.SystemS4, caps.HiberFilePresent, caps.HiberFileType == HIBERFILE_TYPE_REDUCED);
}

bool enableShutdownPrivilege() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return false;
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    const bool found = LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid);
    const bool adjusted = found && AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr) &&
                          GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return adjusted;
}
}

std::vector<PowerAction> availablePowerActions() {
    std::vector<PowerAction> actions;
    SYSTEM_POWER_CAPABILITIES capabilities{};
    const bool known = GetPwrCapabilities(&capabilities);
    // Modern Standby (S0 low power idle) machines sleep through SetSuspendState too.
    if (!known || capabilities.SystemS3 || capabilities.AoAc) actions.push_back(PowerAction::sleep);
    if (known && hibernationState(capabilities) == windows_hibernation::State::on) actions.push_back(PowerAction::hibernate);
    actions.push_back(PowerAction::restart);
    actions.push_back(PowerAction::shutdown);
    return actions;
}

namespace windows_hibernation {
State read() {
    SYSTEM_POWER_CAPABILITIES caps{};
    return GetPwrCapabilities(&caps) ? hibernationState(caps) : State::unknown;
}

Result change(State confirmed) {
    if (confirmed == State::unsupported || confirmed == State::unknown || read() != confirmed) return Result::failed;
    wchar_t system[MAX_PATH]{};
    const UINT length = GetSystemDirectoryW(system, MAX_PATH);
    if (!length || length >= MAX_PATH) return Result::failed;
    const std::wstring path = std::wstring(system) + L"\\powercfg.exe";
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = path.c_str();
    info.lpDirectory = system;
    info.lpParameters = confirmed == State::on ? L"/hibernate off" :
                        confirmed == State::reduced ? L"/hibernate /type full" : L"/hibernate on";
    info.nShow = SW_HIDE;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const BOOL started = ShellExecuteExW(&info);
    const bool cancelled = !started && GetLastError() == ERROR_CANCELLED;
    if (SUCCEEDED(com)) CoUninitialize();
    if (!started || !info.hProcess) return cancelled ? Result::cancelled : Result::failed;
    DWORD code = 1;
    const bool ok = WaitForSingleObject(info.hProcess, 60000) == WAIT_OBJECT_0 && GetExitCodeProcess(info.hProcess, &code) && !code;
    CloseHandle(info.hProcess);
    const State expected = confirmed == State::on ? State::off : State::on;
    return ok && read() == expected ? Result::changed : Result::failed;
}
}

bool performPowerAction(PowerAction action) {
    if (!enableShutdownPrivilege()) return false;
    constexpr DWORD reason = SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED;
    switch (action) {
    case PowerAction::sleep: return SetSuspendState(FALSE, FALSE, FALSE) != FALSE;
    case PowerAction::hibernate: return SetSuspendState(TRUE, FALSE, FALSE) != FALSE;
    // Hybrid shutdown matches the Start menu (fast startup) instead of a full cold boot.
    case PowerAction::shutdown: return InitiateShutdownW(nullptr, nullptr, 0, SHUTDOWN_POWEROFF | SHUTDOWN_HYBRID, reason) == ERROR_SUCCESS;
    case PowerAction::restart: return InitiateShutdownW(nullptr, nullptr, 0, SHUTDOWN_RESTART, reason) == ERROR_SUCCESS;
    }
    return false;
}

// The drawer clock's battery test (BatteryFlag 128: no system battery; 255: unknown).
std::optional<BatteryStatus> batteryStatus() {
    SYSTEM_POWER_STATUS power{};
    if (!GetSystemPowerStatus(&power) || power.BatteryFlag == 255 || (power.BatteryFlag & 128) || power.BatteryLifePercent > 100)
        return std::nullopt;
    return BatteryStatus{power.BatteryLifePercent, (power.BatteryFlag & 8) != 0};
}

void keepAwake(Awake awake) {
    SetThreadExecutionState(awake == Awake::none ? ES_CONTINUOUS : awake == Awake::computer ? ES_CONTINUOUS | ES_SYSTEM_REQUIRED :
                            ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
}
