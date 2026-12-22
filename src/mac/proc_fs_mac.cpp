// proc_fs.hpp on macOS: the process list, programs and arguments from sysctl and libproc instead of /proc.
#include "../platform/proc_fs.hpp"

#include <libproc.h>
#include <sys/proc_info.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>

namespace proc_fs {
namespace {
std::optional<kinfo_proc> info(uint32_t pid) {
    int query[4]{CTL_KERN, KERN_PROC, KERN_PROC_PID, static_cast<int>(pid)};
    kinfo_proc result{};
    size_t size = sizeof(result);
    if (::sysctl(query, 4, &result, &size, nullptr, 0) != 0 || size < sizeof(result) || result.kp_proc.p_pid != static_cast<pid_t>(pid)) return {};
    return result;
}
struct Started { std::vector<std::string> arguments, environment; };
std::optional<Started> startArguments(uint32_t pid) {
    int limit = 0;
    size_t size = sizeof(limit);
    int most[2]{CTL_KERN, KERN_ARGMAX};
    if (::sysctl(most, 2, &limit, &size, nullptr, 0) != 0 || limit <= 0) return {};
    std::string text(static_cast<size_t>(limit), '\0');
    int query[3]{CTL_KERN, KERN_PROCARGS2, static_cast<int>(pid)};
    size = text.size();
    if (::sysctl(query, 3, text.data(), &size, nullptr, 0) != 0 || size < sizeof(int)) return {};
    text.resize(size);
    // argc, the program's path, zero padding, the arguments, then the environment up to an empty string.
    int count = 0;
    std::memcpy(&count, text.data(), sizeof(count));
    size_t at = text.find('\0', sizeof(int));
    if (at == std::string::npos) return {};
    while (at < text.size() && text[at] == '\0') ++at;
    Started result;
    while (at < text.size()) {
        const auto end = std::min(text.find('\0', at), text.size());
        if (count > 0) { result.arguments.push_back(text.substr(at, end - at)); --count; }
        else if (end == at) break;
        else result.environment.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    return result;
}
bool wineLoader(const std::string& name) {
    return name == "wine" || name == "wine64" || name == "wine-preloader" || name == "wine64-preloader" || name == "wineloader";
}
}

std::optional<Stat> stat(uint32_t pid) {
    const auto found = pid ? info(pid) : std::nullopt;
    if (!found) return {};
    Stat result;
    result.pid = pid;
    result.parent = static_cast<uint32_t>(found->kp_eproc.e_ppid);
    result.group = static_cast<uint32_t>(found->kp_eproc.e_pgid);
    const pid_t session = ::getsid(static_cast<pid_t>(pid));
    result.session = session > 0 ? static_cast<uint32_t>(session) : 0;
    result.state = found->kp_proc.p_stat == SZOMB ? 'Z' : found->kp_proc.p_stat == SSTOP ? 'T' : found->kp_proc.p_stat == SRUN ? 'R' : 'S';
    // Microseconds since 1970: only its identity is used, as the clock ticks on Linux.
    result.start = static_cast<uint64_t>(found->kp_proc.p_starttime.tv_sec) * 1000000 + static_cast<uint64_t>(found->kp_proc.p_starttime.tv_usec);
    return result;
}

std::vector<uint32_t> processes() {
    std::vector<uint32_t> result;
    const int count = ::proc_listallpids(nullptr, 0);
    if (count <= 0) return result;
    std::vector<pid_t> pids(static_cast<size_t>(count) + 64); // Some may start meanwhile.
    const int got = ::proc_listallpids(pids.data(), static_cast<int>(pids.size() * sizeof(pid_t)));
    for (int i = 0; i < got && i < static_cast<int>(pids.size()); ++i)
        if (pids[static_cast<size_t>(i)] > 0) result.push_back(static_cast<uint32_t>(pids[static_cast<size_t>(i)]));
    return result;
}

std::vector<uint32_t> named(std::string_view name) {
    int query[4]{CTL_KERN, KERN_PROC, KERN_PROC_UID, static_cast<int>(::getuid())};
    size_t size = 0;
    if (::sysctl(query, 4, nullptr, &size, nullptr, 0) != 0 || !size) return {};
    std::vector<kinfo_proc> list(size / sizeof(kinfo_proc) + 32); // Some may start meanwhile.
    size = list.size() * sizeof(kinfo_proc);
    if (::sysctl(query, 4, list.data(), &size, nullptr, 0) != 0) return {};
    std::vector<uint32_t> result;
    for (size_t i = 0; i < size / sizeof(kinfo_proc) && i < list.size(); ++i) {
        const auto& process = list[i].kp_proc;
        const std::string_view comm(process.p_comm, ::strnlen(process.p_comm, sizeof(process.p_comm)));
        if (process.p_pid > 0 && comm.substr(0, 15) == name) result.push_back(static_cast<uint32_t>(process.p_pid));
    }
    return result;
}

std::optional<uint32_t> owner(uint32_t pid) {
    const auto found = info(pid);
    if (!found) return {};
    return static_cast<uint32_t>(found->kp_eproc.e_ucred.cr_uid);
}

std::optional<std::filesystem::path> image(uint32_t pid) {
    char buffer[PROC_PIDPATHINFO_MAXSIZE]{};
    if (::proc_pidpath(static_cast<int>(pid), buffer, sizeof(buffer)) <= 0) return {};
    std::filesystem::path path(buffer);
    if (!wineLoader(path.filename().string())) return path;
    const auto arguments = commandLine(pid);
    if (!arguments || arguments->empty()) return path;
    // Wine's Mac loader keeps its own name first and the Windows program after it.
    for (const auto& argument : *arguments) {
        if (argument.size() < 3 || argument[1] != ':' || argument[2] != '\\') continue;
        auto program = argument;
        if (program[0] == 'Z' || program[0] == 'z') {
            program.erase(0, 2);
            for (auto& ch : program) if (ch == '\\') ch = '/';
        }
        return std::filesystem::path(program);
    }
    return path;
}

std::optional<std::vector<std::string>> commandLine(uint32_t pid) {
    auto found = startArguments(pid);
    if (!found) return {};
    return std::move(found->arguments);
}
std::vector<std::string> environment(uint32_t pid) {
    auto found = startArguments(pid);
    return found ? std::move(found->environment) : std::vector<std::string>{};
}

std::string name(uint32_t pid) {
    const auto found = info(pid);
    if (!found) return {};
    std::string text(found->kp_proc.p_comm, ::strnlen(found->kp_proc.p_comm, sizeof(found->kp_proc.p_comm)));
    return text.substr(0, 15); // As Linux's comm.
}
}
