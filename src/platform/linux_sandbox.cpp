#include "linux_sandbox.hpp"

#include <algorithm>
#include <set>

#ifndef _WIN32
#include "process_spawn.hpp"
#include <cstdlib>
#include <filesystem>
#include <unistd.h>
#endif

extern char** environ;

namespace linux_sandbox {
namespace {

bool isSystemPath(const std::string& p) {
    constexpr const char* prefixes[] = {
        "/usr/", "/etc/", "/opt/", "/bin/", "/sbin/", "/lib/", "/lib32/", "/lib64/", "/libx32/", "/nix/", "/.host-etc/"
    };
    for (const char* pre : prefixes) {
        if (p == std::string(pre).substr(0, std::string(pre).size() - 1) || p.starts_with(pre)) return true;
    }
    return false;
}

std::string x11SocketPath(const std::string& display) {
    if (display.empty() || display[0] != ':') return {};
    size_t end = 1;
    while (end < display.size() && display[end] >= '0' && display[end] <= '9') ++end;
    if (end == 1) return {};
    return "/tmp/.X11-unix/X" + display.substr(1, end - 1);
}

} // namespace

bool isAllowedHostEnv(const std::string& key) {
    constexpr const char* exact[] = {
        "DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR", "XDG_SESSION_TYPE",
        "PULSE_SERVER", "PIPEWIRE_REMOTE", "PIPEWIRE_RUNTIME_DIR", "ALSA_CONFIG_PATH",
        "LANG", "LC_ALL", "LC_CTYPE", "TZ", "TERM", "PATH",
        "SDL_VIDEODRIVER", "SDL_AUDIODRIVER", "MESA_VK_DEVICE_SELECT", "DRI_PRIME",
        "VK_ICD_FILENAMES", "VK_DRIVER_FILES", "LIBGL_DRIVERS_PATH", "__NV_PRIME_RENDER_OFFLOAD",
        "__GLX_VENDOR_LIBRARY_NAME", "NVIDIA_DRIVER_CAPABILITIES"
    };
    for (const char* k : exact) {
        if (key == k) return true;
    }
    return false;
}

std::vector<std::string> buildBwrapCommand(const HostLayout& host, const SandboxPlan& plan) {
    std::vector<std::string> cmd;
    cmd.push_back("env");
    cmd.push_back("-i");

    // 1. Clean environment: only whitelisted host display/audio/locale vars + explicit launch vars.
    std::map<std::string, std::string> final_env;
    for (const auto& [k, v] : host.host_env) {
        if (isAllowedHostEnv(k)) final_env[k] = v;
    }
    for (const auto& [k, v] : plan.launch_env) {
        final_env[k] = v;
    }
    if (plan.isolate_home && !plan.sandbox_home.empty()) {
        final_env["HOME"] = plan.sandbox_home;
        final_env["XDG_CONFIG_HOME"] = plan.sandbox_home + "/.config";
        final_env["XDG_DATA_HOME"] = plan.sandbox_home + "/.local/share";
        final_env["XDG_CACHE_HOME"] = plan.sandbox_home + "/.cache";
    } else if (!host.home.empty() && !final_env.contains("HOME")) {
        final_env["HOME"] = host.home;
    }
    for (const auto& [k, v] : final_env) {
        cmd.push_back(k + "=" + v);
    }

    // 2. Bubblewrap arguments.
    cmd.push_back("bwrap");
    cmd.push_back("--die-with-parent");
    cmd.push_back("--proc"); cmd.push_back("/proc");
    cmd.push_back("--dev"); cmd.push_back("/dev");
    cmd.push_back("--tmpfs"); cmd.push_back("/tmp");
    cmd.push_back("--tmpfs"); cmd.push_back("/run");

    if (plan.no_network) cmd.push_back("--unshare-net");

    std::set<std::string> seen_ro, seen_rw;
    const auto addRo = [&](const std::string& p) {
        if (p.empty() || !seen_ro.insert(p).second) return;
        cmd.push_back("--ro-bind"); cmd.push_back(p); cmd.push_back(p);
    };
    // A socket that is not there (no PipeWire, no PulseAudio) must not stop the game: bwrap ends on a missing --ro-bind.
    const auto addSocket = [&](const std::string& p) {
        if (p.empty() || !seen_ro.insert(p).second) return;
        cmd.push_back("--ro-bind-try"); cmd.push_back(p); cmd.push_back(p);
    };
    const auto addRw = [&](const std::string& p) {
        if (p.empty() || !seen_rw.insert(p).second) return;
        cmd.push_back("--bind"); cmd.push_back(p); cmd.push_back(p);
    };

    for (const auto& d : host.system_dirs) addRo(d);
    for (const auto& d : host.device_dirs) {
        // Never expose /dev/uinput (can inject input into other desktop apps).
        if (d.empty() || d == "/dev/uinput") continue;
        cmd.push_back("--dev-bind"); cmd.push_back(d); cmd.push_back(d);
    }
    for (const auto& d : host.run_dirs) addRo(d);

    // Display & audio sockets.
    if (!host.xdg_runtime_dir.empty()) {
        // There and the user's own: gamescope and Wine's Wayland driver make sockets of their own in it.
        cmd.push_back("--perms"); cmd.push_back("0700"); cmd.push_back("--dir"); cmd.push_back(host.xdg_runtime_dir);
        // WAYLAND_DISPLAY may also be a whole path.
        if (!host.wayland_display.empty())
            addSocket(host.wayland_display.front() == '/' ? host.wayland_display : host.xdg_runtime_dir + "/" + host.wayland_display);
        addSocket(host.xdg_runtime_dir + "/pipewire-0");
        addSocket(host.xdg_runtime_dir + "/pulse");
    }
    if (const auto x11 = x11SocketPath(host.display); !x11.empty()) addSocket(x11);
    if (const auto it = host.host_env.find("XAUTHORITY"); it != host.host_env.end() && !it->second.empty()) {
        addSocket(it->second);
    }

    // Home handling.
    if (plan.isolate_home && !plan.sandbox_home.empty()) {
        addRw(plan.sandbox_home);
        if (!plan.umu_data.empty()) { // Not downloaded again into every game's home (nor at all without a network).
            cmd.push_back("--bind-try"); cmd.push_back(plan.umu_data); cmd.push_back(plan.sandbox_home + "/.local/share/umu");
        }
    } else if (!host.home.empty()) {
        addRw(host.home);
    }

    // Runner/tool read-only binds and game/prefix read-write binds.
    for (const auto& p : plan.ro_binds) {
        if (!isSystemPath(p)) addRo(p);
    }
    for (const auto& p : plan.rw_binds) {
        if (!isSystemPath(p)) addRw(p);
    }

    if (!plan.working_dir.empty()) {
        cmd.push_back("--chdir");
        cmd.push_back(plan.working_dir);
    }

    cmd.push_back("--");
    for (const auto& a : plan.inner_argv) cmd.push_back(a);
    return cmd;
}

#ifndef _WIN32
HostLayout probeHost() {
    HostLayout h;
    if (const char* v = std::getenv("HOME")) h.home = v;
    if (const char* v = std::getenv("XDG_RUNTIME_DIR")) h.xdg_runtime_dir = v;
    if (const char* v = std::getenv("DISPLAY")) h.display = v;
    if (const char* v = std::getenv("WAYLAND_DISPLAY")) h.wayland_display = v;
    std::error_code ec;
    for (const char* d : {"/usr", "/etc", "/opt", "/bin", "/sbin", "/lib", "/lib32", "/lib64", "/libx32", "/nix", "/.host-etc"}) {
        if (std::filesystem::exists(d, ec)) h.system_dirs.emplace_back(d);
    }
    for (const char* d : {"/dev/dri", "/dev/input", "/dev/snd"}) {
        if (std::filesystem::exists(d, ec)) h.device_dirs.emplace_back(d);
    }
    for (const char* d : {"/run/udev", "/run/opengl-driver", "/run/opengl-driver-32", "/run/current-system"}) {
        if (std::filesystem::exists(d, ec)) h.run_dirs.emplace_back(d);
    }
    if (environ) {
        for (char** e = environ; *e; ++e) {
            const std::string_view sv(*e);
            const size_t eq = sv.find('=');
            if (eq == std::string_view::npos) continue;
            const std::string k(sv.substr(0, eq));
            if (isAllowedHostEnv(k)) h.host_env[k] = std::string(sv.substr(eq + 1));
        }
    }
    return h;
}

bool bwrapAvailable(std::string* reason) {
    process_spawn::Options opts;
    opts.search = true;
    pid_t pid = 0;
    const int err = process_spawn::spawn({"bwrap", "--ro-bind", "/", "/", "true"}, opts, pid);
    if (err != 0 || pid <= 0) {
        if (reason) *reason = "bwrap not installed or could not start";
        return false;
    }
    const auto code = process_spawn::waitExit(pid, std::chrono::milliseconds(3000));
    if (!code || *code != 0) {
        if (reason) *reason = "bwrap blocked by unprivileged user namespaces policy";
        return false;
    }
    return true;
}
#endif

} // namespace linux_sandbox
