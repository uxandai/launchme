#pragma once
// Linux only. The client inside the Flatpak data directory needs its sandbox and runtime.
#include "xdg_paths.hpp"
#include <string>
#include <vector>

namespace steam_flatpak {
inline constexpr auto app = "com.valvesoftware.Steam";

inline bool owns(const std::filesystem::path& root) {
    const auto home = xdg_paths::home();
    if (home.empty() || !root.is_absolute()) return false;
    const auto base = home / ".var/app" / app;
    auto path = root.lexically_normal();
    if (!path.has_filename()) path = path.parent_path();
    return path == base / ".local/share/Steam" || path == base / "data/Steam" ||
           path == base / ".steam/steam" || path == base / ".steam/root";
}

inline std::vector<std::string> command() {
    return {"flatpak", "run", app};
}

inline bool script(const std::filesystem::path& file) {
    return file.filename() == "steam.sh" && owns(file.parent_path());
}
}
