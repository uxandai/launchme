#include "display_mode.hpp"
#include "hdr_display.hpp"

#ifdef _WIN32
#include <Windows.h>

#include <map>
#include <mutex>
#include <string>

namespace display_mode {
namespace {
// The monitor's EDID as Windows keeps it: the target's device path ("\\?\DISPLAY#GSM5B7F#5&…#{guid}") names its
// key under Enum\DISPLAY. Read once per monitor.
std::vector<uint8_t> edidOf(const std::wstring& device_path) {
    static std::mutex lock;
    static std::map<std::wstring, std::vector<uint8_t>> cache;
    const std::lock_guard guard(lock);
    if (const auto found = cache.find(device_path); found != cache.end()) return found->second;
    std::vector<uint8_t> edid;
    std::vector<std::wstring> parts;
    for (size_t start = 0;;) {
        const size_t hash = device_path.find(L'#', start);
        parts.push_back(device_path.substr(start, hash == std::wstring::npos ? std::wstring::npos : hash - start));
        if (hash == std::wstring::npos) break;
        start = hash + 1;
    }
    if (parts.size() >= 3) {
        const std::wstring key = L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY\\" + parts[1] + L"\\" + parts[2] + L"\\Device Parameters";
        DWORD size = 0;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"EDID", RRF_RT_REG_BINARY, nullptr, nullptr, &size) == ERROR_SUCCESS && size >= 128 && size <= 4096) {
            edid.resize(size);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"EDID", RRF_RT_REG_BINARY, nullptr, edid.data(), &size) != ERROR_SUCCESS) edid.clear();
            else edid.resize(size);
        }
    }
    cache[device_path] = edid;
    return edid;
}

// The EDID of the display shown as `gdi_name` ("\\.\DISPLAY1"), through the active display paths.
std::vector<uint8_t> edidFor(const wchar_t* gdi_name) {
    UINT32 path_count = 0, mode_count = 0;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) return {};
        paths.resize(path_count); modes.resize(mode_count);
        const LONG status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr);
        if (status == ERROR_SUCCESS) break;
        if (status != ERROR_INSUFFICIENT_BUFFER) return {};
    }
    paths.resize(path_count);
    for (const auto& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME; source.header.size = sizeof(source);
        source.header.adapterId = path.sourceInfo.adapterId; source.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || _wcsicmp(source.viewGdiDeviceName, gdi_name) != 0) continue;
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME; target.header.size = sizeof(target);
        target.header.adapterId = path.targetInfo.adapterId; target.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) return {};
        return edidOf(target.monitorDevicePath);
    }
    return {};
}

// Windows' Settings → Display → Graphics → "Variable refresh rate": on unless turned off ("VRROptimizeEnable=0").
bool windowsVrrAllowed() {
    wchar_t value[1024]{};
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences", L"DirectXUserGlobalSettings",
                     RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS) return true;
    return std::wstring(value).find(L"VRROptimizeEnable=0") == std::wstring::npos;
}
}

std::optional<Info> query(void* window) {
    const HMONITOR monitor = window ? MonitorFromWindow(static_cast<HWND>(window), MONITOR_DEFAULTTOPRIMARY)
                                    : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW monitor_info{}; monitor_info.cbSize = sizeof(monitor_info);
    if (!monitor || !GetMonitorInfoW(monitor, &monitor_info)) return std::nullopt;
    DEVMODEW mode{}; mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsW(monitor_info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) return std::nullopt;
    Info info;
    info.width = static_cast<int>(mode.dmPelsWidth);
    info.height = static_cast<int>(mode.dmPelsHeight);
    info.hz = mode.dmDisplayFrequency > 1 ? static_cast<int>(mode.dmDisplayFrequency) : 0;
    if (const auto hdr = hdr_display::query(window)) info.hdr = hdr->enabled;
    if (const auto range = edidVrr(edidFor(monitor_info.szDevice))) {
        info.vrr_range = *range;
        info.vrr = windowsVrrAllowed() ? Vrr::on : Vrr::off;
    }
    return info;
}
}
#else
namespace display_mode {
std::optional<Info> query(void*) { return std::nullopt; }
}
#endif
