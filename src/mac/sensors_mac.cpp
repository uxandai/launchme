// sensors.hpp on macOS: memory in use. Apple publishes no temperature interface, so those stay empty.
#include "../platform/sensors.hpp"

#include <mach/mach.h>
#include <sys/sysctl.h>
#include <unistd.h>

namespace sensors {
struct Reader::State {};
Reader::Reader() : state_(std::make_unique<State>()) {}
Reader::~Reader() = default;

Reading Reader::read(bool) {
    Reading result;
    result.sampled = true;
    uint64_t installed = 0;
    size_t size = sizeof(installed);
    vm_statistics64_data_t memory{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    const mach_port_t host = mach_host_self();
    if (::sysctlbyname("hw.memsize", &installed, &size, nullptr, 0) == 0 &&
        host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&memory), &count) == KERN_SUCCESS) {
        // Activity Monitor's "Memory Used": the apps' own pages, wired and compressed ones; the file cache is free.
        const uint64_t pages = static_cast<uint64_t>(memory.internal_page_count) - std::min<uint64_t>(memory.internal_page_count, memory.purgeable_count) +
            memory.wire_count + memory.compressor_page_count;
        result.ram_total = static_cast<int>(installed >> 20);
        result.ram_used = static_cast<int>(std::min(installed, pages * static_cast<uint64_t>(::getpagesize())) >> 20);
    }
    mach_port_deallocate(mach_task_self(), host);
    return result;
}
}
