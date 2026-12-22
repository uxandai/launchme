#include "launch_machine.hpp"

#include <algorithm>
#include <fstream>
#include <string>
#include <string_view>

namespace launch_machine {
using launch_options_catalog::Section;
using launch_options_catalog::Text;

bool Machine::has(uint16_t vendor) const {
    return std::any_of(gpus.begin(), gpus.end(), [&](const Gpu& gpu) { return gpu.vendor == vendor; });
}

std::vector<Gpu> readGpus(const std::filesystem::path& root) {
    std::vector<Gpu> found;
    std::error_code ec;
    for (std::filesystem::directory_iterator at(root, ec), end; !ec && at != end; at.increment(ec)) {
        const auto name = at->path().filename().string();
        if (!name.starts_with("card") || name.size() < 5 || !std::all_of(name.begin() + 4, name.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
        const auto number = [&](const char* file) -> uint16_t {
            std::ifstream in(at->path() / "device" / file);
            unsigned value = 0;
            return in >> std::hex >> value && value <= 0xFFFF ? static_cast<uint16_t>(value) : uint16_t{0};
        };
        const Gpu gpu{number("vendor"), number("device")};
        if (gpu.vendor && std::find(found.begin(), found.end(), gpu) == found.end()) found.push_back(gpu);
    }
    return found;
}

namespace {
constexpr Text no_nvidia{L"Tylko karty NVIDIA", L"NVIDIA cards only"};
constexpr Text no_amd{L"Tylko karty AMD", L"AMD cards only"};
constexpr Text no_mesa{L"Tylko sterowniki Mesa (AMD, Intel)", L"Mesa drivers only (AMD, Intel)"};
constexpr Text one_gpu{L"Tylko komputery z dwiema kartami", L"Computers with two graphics cards only"};
constexpr Text no_wayland{L"Tylko sesja Wayland", L"A Wayland session only"};
constexpr Text no_kde{L"Tylko pulpit KDE", L"The KDE desktop only"};
constexpr Text no_tool{L"Narzędzie nie jest zainstalowane", L"The tool is not installed"};
}

const Text* missing(const launch_options_catalog::Option& option, const Machine& machine) {
    const std::string_view id = option.id;
    if (!machine.gpus.empty()) {
        const bool mesa = machine.has(amd) || machine.has(intel);
        if (id == "prime_offload") return machine.has(nvidia) && machine.gpus.size() > 1 ? nullptr : machine.has(nvidia) ? &one_gpu : &no_nvidia;
        if (id == "dri_prime") return mesa && machine.gpus.size() > 1 ? nullptr : &one_gpu;
        if (option.section == Section::nvidia || id == "dlss_swapper" || id == "smooth_motion") { if (!machine.has(nvidia)) return &no_nvidia; }
        else if (id.starts_with("radv_") || id == "anisotropy" || id.starts_with("fsr4_") || id == "mlfg") { if (!machine.has(amd)) return &no_amd; }
        else if (option.section == Section::mesa && !mesa) return &no_mesa;
    }
    if (machine.desktop_known) {
        if ((id == "wayland" || id == "wayland_frame_fix") && !machine.wayland) return &no_wayland;
        if (id == "kwin_hacks" && !machine.kde) return &no_kde;
    }
    if (machine.tools_known) {
        struct Tool { std::string_view id; bool Machine::* here; };
        static constexpr Tool tools[]{{"gamemode", &Machine::gamemode}, {"mangohud", &Machine::mangohud}, {"gamescope", &Machine::gamescope}, {"lsfg", &Machine::lsfg},
            {"game_performance", &Machine::game_performance}, {"dlss_swapper", &Machine::dlss_swapper}, {"sandbox_no_network", &Machine::bubblewrap},
            {"sandbox_isolate_home", &Machine::bubblewrap}};
        for (const auto& tool : tools) if (id == tool.id && !(machine.*tool.here)) return &no_tool;
    }
    return nullptr;
}
} // namespace launch_machine
