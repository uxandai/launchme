// Launch options left out on a computer that cannot use them (src/model/launch_machine.hpp).
#include "../src/model/launch_machine.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "launch machine: line " << __LINE__ << ": " #condition "\n"; return 1; } } while (false)

int main() {
    using namespace launch_machine;
    namespace catalog = launch_options_catalog;
    const auto left_out = [](const char* id, const Machine& machine) { const auto* option = catalog::find(id); return !option || missing(*option, machine) != nullptr; };
    // Nothing known: nothing left out.
    for (const auto& option : catalog::options()) CHECK(!missing(option, {}));
    Machine radeon; radeon.gpus = {{amd, 0x744C}};
    CHECK(left_out("nvapi", radeon) && left_out("smooth_motion", radeon) && left_out("dlss_upgrade", radeon) && left_out("dri_prime", radeon));
    CHECK(!left_out("radv_sam", radeon) && !left_out("fsr4_rdna3", radeon) && !left_out("fsr4_upgrade", radeon) && !left_out("sync", radeon) && !left_out("wayland", radeon));
    Machine geforce; geforce.gpus = {{nvidia, 0x2684}};
    CHECK(!left_out("nvapi", geforce) && !left_out("smooth_motion", geforce) && left_out("radv_sam", geforce) && left_out("fsr4_upgrade", geforce));
    CHECK(left_out("mesa_glthread", geforce) && left_out("prime_offload", geforce));
    Machine laptop; laptop.gpus = {{intel, 0x7D55}, {nvidia, 0x2860}};
    CHECK(!left_out("prime_offload", laptop) && !left_out("nvapi", laptop) && !left_out("mesa_glthread", laptop) && left_out("radv_sam", laptop));
    Machine desktop; desktop.desktop_known = true;
    CHECK(left_out("wayland", desktop) && left_out("kwin_hacks", desktop) && !left_out("nvapi", desktop));
    desktop.wayland = desktop.kde = true;
    CHECK(!left_out("wayland", desktop) && !left_out("kwin_hacks", desktop));
    Machine bare; bare.tools_known = true;
    CHECK(left_out("mangohud", bare) && left_out("gamescope", bare) && left_out("gamemode", bare) && left_out("lsfg", bare));
    bare.mangohud = true; CHECK(!left_out("mangohud", bare));

    const auto root = std::filesystem::temp_directory_path() / "launchme-machine-test";
    std::error_code ec; std::filesystem::remove_all(root, ec);
    const auto card = [&](const char* name, const char* vendor, const char* device) {
        std::filesystem::create_directories(root / name / "device");
        std::ofstream(root / name / "device" / "vendor") << vendor << '\n';
        std::ofstream(root / name / "device" / "device") << device << '\n';
    };
    card("card1", "0x10de", "0x2684"); card("card0", "0x8086", "0x7d55"); card("card0-HDMI-A-1", "0x1002", "0x0001"); card("renderD128", "0x1002", "0x0001");
    const auto gpus = readGpus(root);
    std::filesystem::remove_all(root, ec);
    CHECK(gpus.size() == 2 && std::find(gpus.begin(), gpus.end(), Gpu{nvidia, 0x2684}) != gpus.end() && std::find(gpus.begin(), gpus.end(), Gpu{intel, 0x7D55}) != gpus.end());
    CHECK(readGpus(root).empty());
    std::cout << "Launch options: only what this computer can use passed\n";
    return 0;
}
