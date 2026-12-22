#pragma once
// Linux bubblewrap (bwrap) sandbox command builder.
// Pure argument construction (portable and unit-tested on both Windows and Linux):
// - gamescope and gamemoderun stay OUTSIDE bwrap; the runner/game runs INSIDE.
// - "no_network": --unshare-net (loopback only).
// - "isolate_home": mounts a dedicated per-game sandbox home as $HOME and hides real $HOME/other drives.
// - Runs under `env -i` with an explicit whitelist of display/audio/locale/launch env vars so
//   tokens and credentials in the user's session never leak into the game.
// - Preserves NixOS `/.host-etc`, `/run/current-system`, `/run/opengl-driver*` and never binds `/dev/uinput`.
#include <map>
#include <string>
#include <vector>

namespace linux_sandbox {

struct HostLayout {
    std::string home;                   // Real $HOME
    std::string xdg_runtime_dir;        // e.g. /run/user/1000
    std::string display;                // e.g. :0
    std::string wayland_display;        // e.g. wayland-0
    std::vector<std::string> system_dirs; // Existing top-level RO dirs (/usr, /etc, /lib, /nix, /.host-etc...)
    std::vector<std::string> device_dirs; // Existing device dirs (/dev/dri, /dev/input, /dev/snd)
    std::vector<std::string> run_dirs;    // Existing /run dirs (/run/udev, /run/opengl-driver*, /run/current-system)
    std::map<std::string, std::string> host_env;
};

struct SandboxPlan {
    bool no_network = false;
    bool isolate_home = false;
    std::string sandbox_home;              // Dedicated folder mounted as $HOME when isolate_home is true
    std::string umu_data;                  // The host's umu folder (Steam runtime), shown in the sandbox home; empty: none
    std::string working_dir;               // --chdir inside sandbox
    std::vector<std::string> rw_binds;     // Game install folder, Wine prefix, shader cache
    std::vector<std::string> ro_binds;     // Proton/Wine build root, runtime assets
    std::map<std::string, std::string> launch_env; // Game/runner explicit env vars (WINEPREFIX, DXVK_*, etc.)
    std::vector<std::string> inner_argv;   // Command to execute inside bwrap
};

// Returns true if `env_key` is safe to pass from the host session into a sandboxed game.
bool isAllowedHostEnv(const std::string& key);

// Builds the full `env -i ... bwrap ... -- <inner_argv>` argument vector.
std::vector<std::string> buildBwrapCommand(const HostLayout& host, const SandboxPlan& plan);

#ifndef _WIN32
// Inspects the live Linux host filesystem/environment and checks whether `bwrap` is usable.
HostLayout probeHost();
bool bwrapAvailable(std::string* reason = nullptr);
#endif

} // namespace linux_sandbox
