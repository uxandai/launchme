// memory_usage.hpp on macOS: the kernel's own accounting of this process.
#include "../platform/memory_usage.hpp"

#include <mach/mach.h>
#include <malloc/malloc.h>
#include <sys/resource.h>

MemoryUsage currentMemoryUsage() {
    MemoryUsage usage;
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS) return usage;
    usage.private_bytes = static_cast<size_t>(info.phys_footprint); // What Activity Monitor calls Memory.
    usage.working_set = static_cast<size_t>(info.resident_size);
    // The GPU has no memory of its own here: what it uses is in the footprint already.
    if (count >= TASK_VM_INFO_REV5_COUNT) usage.gpu_shared = static_cast<size_t>(info.ledger_tag_graphics_footprint);
    return usage;
}

void trimProcessMemory() { malloc_zone_pressure_relief(nullptr, 0); }

// Darwin's background band: lowered CPU and I/O priority, and it can be left again.
void setBackgroundPriority(bool background) { ::setpriority(PRIO_DARWIN_PROCESS, 0, background ? PRIO_DARWIN_BG : 0); }
