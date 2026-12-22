#include "../src/platform/linux_sandbox.hpp"

#include <algorithm>
#include <iostream>

int main() {
    using namespace linux_sandbox;
    const auto has = [](const std::vector<std::string>& v, const std::string& x) {
        return std::find(v.begin(), v.end(), x) != v.end();
    };

    HostLayout host;
    host.home = "/home/alice";
    host.xdg_runtime_dir = "/run/user/1000";
    host.display = ":0";
    host.wayland_display = "wayland-0";
    host.system_dirs = {"/usr", "/etc", "/lib", "/.host-etc"};
    host.device_dirs = {"/dev/dri", "/dev/input", "/dev/snd", "/dev/uinput"};
    host.run_dirs = {"/run/udev", "/run/current-system"};
    host.host_env = {
        {"DISPLAY", ":0"},
        {"WAYLAND_DISPLAY", "wayland-0"},
        {"SECRET_API_KEY", "must-not-leak"},
        {"GITHUB_TOKEN", "must-not-leak"},
    };

    SandboxPlan plan;
    plan.no_network = true;
    plan.isolate_home = true;
    plan.sandbox_home = "/home/alice/.local/share/launchme/sandbox-home/sample";
    plan.working_dir = "/games/sample";
    plan.ro_binds = {"/opt/proton-ge"};
    plan.rw_binds = {"/games/sample", "/prefixes/sample"};
    plan.launch_env = {{"WINEPREFIX", "/prefixes/sample"}};
    plan.inner_argv = {"umu-run", "/games/sample/game.exe"};

    const auto argv = buildBwrapCommand(host, plan);

    if (argv.size() < 20 || argv[0] != "env" || argv[1] != "-i") return 1;
    if (!has(argv, "--unshare-net")) return 2;
    if (!has(argv, "HOME=" + plan.sandbox_home)) return 3;
    if (has(argv, "HOME=/home/alice")) return 4;
    if (has(argv, "SECRET_API_KEY=must-not-leak") || has(argv, "GITHUB_TOKEN=must-not-leak")) return 5;
    if (!has(argv, "DISPLAY=:0") || !has(argv, "WINEPREFIX=/prefixes/sample")) return 6;
    if (has(argv, "/dev/uinput")) return 7; // Never expose /dev/uinput!
    if (!has(argv, "/.host-etc") || !has(argv, "/run/current-system")) return 8;
    if (!has(argv, "/tmp/.X11-unix/X0") || !has(argv, "/run/user/1000/wayland-0")) return 9;
    if (argv.back() != "/games/sample/game.exe") return 10;

    // Sockets that may not exist never stop the game; the host's Steam runtime is shown in the sandbox home.
    const auto before = [&](const std::string& path) { return *std::prev(std::find(argv.begin(), argv.end(), path)); };
    if (before("/run/user/1000/pipewire-0") != "--ro-bind-try" || before("/tmp/.X11-unix/X0") != "--ro-bind-try") return 11;
    plan.umu_data = "/home/alice/.local/share/umu";
    if (!has(buildBwrapCommand(host, plan), plan.sandbox_home + "/.local/share/umu")) return 12;

    std::cout << "Linux bubblewrap sandbox tests passed\n";
    return 0;
}
