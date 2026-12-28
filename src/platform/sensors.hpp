#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// CPU and GPU temperatures for the drawer dashboard, read without admin rights or
// drivers: ACPI thermal zones through PDH ("\Thermal Zone Information(*)\Temperature",
// Kelvin) and the WDDM 2.4+ adapter performance data Task Manager shows
// (D3DKMT_ADAPTER_PERFDATA::Temperature, tenths of °C). On Linux: hwmon in /sys/class/hwmon
// (k10temp, zenpower, coretemp; amdgpu, nouveau, radeon, xe) and NVML for NVIDIA's driver.
// The conversions below are pure, so tests check them without touching the machine's sensors.
namespace sensors {

struct Reading {
    bool sampled = false;        // False until the first poll finished (nothing to show yet).
    std::optional<int> cpu, gpu; // Whole °C; empty = no usable sensor.
    // Memory in use and installed, MB: the system's RAM and the graphics card's own (Linux: /proc/meminfo,
    // amdgpu's mem_info_vram_* or NVML).
    std::optional<int> ram_used, ram_total, vram_used, vram_total;
    std::optional<int> cpu_load, gpu_load; // Whole percent; only when asked for (Reader::read), from the second poll on.
    bool operator==(const Reading&) const = default;
};

// Firmware thermal zones on desktops often report a fixed placeholder (e.g. 290 K = 17 °C);
// a CPU is never colder than the room it runs in, so such values count as "no sensor".
inline constexpr int cpu_plausible_min = 20;
inline constexpr int plausible_max = 130;

// Thermal zone Kelvin -> rounded °C; empty for zero/negative/non-finite or implausible values.
std::optional<int> celsiusFromKelvin(double kelvin);
// Adapter tenths of °C -> rounded °C; 0 means the driver does not report a temperature.
std::optional<int> celsiusFromDeci(uint64_t tenths);
// The processor's time since the system started, all cores together, in any unit.
struct CpuTimes { uint64_t idle = 0, total = 0; };
// Percent of the time between two readings the processor was busy; empty without any time between them.
std::optional<int> cpuLoad(CpuTimes before, CpuTimes now);
// One program's share of one of the graphics card's engines, as the counter "\GPU Engine(*)\Utilization Percentage" gives it:
// "pid_4242_luid_0x00000000_0x0000C5D2_phys_0_eng_0_engtype_3D".
struct EngineUse { std::wstring instance; double percent = 0; };
// As Task Manager: every engine's programs added up, then the busiest engine. Empty without one that can be read.
std::optional<int> busiestEngine(std::span<const EngineUse> programs);
// hwmon millidegrees -> rounded °C; empty for zero/negative, below `minimum` or implausible values.
std::optional<int> celsiusFromMilli(int64_t millidegrees, int minimum = 1);
// Hottest usable sensor; empty when none is usable.
std::optional<int> hottest(std::span<const std::optional<int>> values);
// MSI Afterburner (when it runs) publishes its monitoring sources in the shared memory "MAHMSharedMemory"
// (the MAHM interface RivaTuner's tools use): a header, then one entry per source with its name and value.
// `memory` is that block as mapped; the layout is read from the header's own sizes. Takes only the CPU
// temperature ("CPU temperature", or the hottest "CPU… temperature"): the one number Windows does not give without a
// kernel driver. Everything else is read by launchme itself. Returns whether it found a value.
bool parseAfterburner(const void* memory, size_t size, Reading& reading);
// Opens the mapping, if Afterburner is running, and merges what it knows into `reading`. Windows; elsewhere false.
bool readAfterburner(Reading& reading);
// "54 °C", or "-" for no reading.
std::wstring format(std::optional<int> celsius);
// "34%", or "-" for no reading.
std::wstring formatLoad(std::optional<int> percent);
// "5.1 / 8 GB" (MB in, one decimal below 10 GB, none above), or "-" without both numbers.
std::wstring formatMemory(std::optional<int> used_mb, std::optional<int> total_mb);

// Linux: the CPU package (Tdie/Tctl, "Package id N"; ACPI thermal zones only without a CPU
// driver) and the hottest GPU (amdgpu/radeon edge, else junction; nouveau, xe) under a
// /sys/class/hwmon folder (a fixture in tests).
std::optional<int> hwmonCpu(const std::filesystem::path& hwmon);
std::optional<int> hwmonGpu(const std::filesystem::path& hwmon);
// Linux: RAM in use (MemTotal − MemAvailable) and installed, MB, from /proc/meminfo's text.
std::optional<std::pair<int, int>> meminfoUsage(std::string_view text);
// Linux: VRAM in use and installed, MB, of the awake card with the most of it under a /sys/class/drm
// folder (mem_info_vram_used / mem_info_vram_total: amdgpu; a sleeping card is not woken).
std::optional<std::pair<int, int>> drmVram(const std::filesystem::path& drm);

// Keeps the PDH query and the gdi32 entry points (Linux: NVML) between polls. Not thread-safe:
// create and use one on the polling worker.
class Reader {
public:
    Reader();
    ~Reader();
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    // `loads`: the processor's and the graphics card's load too (Windows; elsewhere they stay empty).
    Reading read(bool loads = false);

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace sensors
