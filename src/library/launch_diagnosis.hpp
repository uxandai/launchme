#pragma once
// Plain-language launch failure diagnosis: inspects exit code, runtime, log tail, and known
// system/compatibility signals (missing runtime DLLs, Vulkan/DXVK errors, missing BIOS, blocked
// anti-cheat, bubblewrap sandbox rejection, missing executable) and suggests a concrete fix.
#include <cstdint>
#include <string>
#include <string_view>

namespace launch_diagnosis {

enum class FixKind {
    none,
    install_vcredist,
    open_compat,
    open_bios,
    verify_files,
    open_log,
};

struct Context {
    int64_t exit_code = 0;
    double runtime_seconds = 0.0;
    std::string log_tail;
    bool executable_missing = false;
    bool linux_proton = false;
    bool anticheat_blocked = false;
    std::wstring anticheat_name;
    std::wstring missing_bios;
};

struct Result {
    bool matched = false;
    std::wstring title;
    std::wstring explanation;
    std::wstring fix_label;
    FixKind fix = FixKind::none;
};

Result diagnose(const Context& ctx);

} // namespace launch_diagnosis
