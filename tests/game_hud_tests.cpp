// The FPS reading outside Windows (game_hud.hpp): what a game is started with, macOS' log lines, MangoHud's file.
#include "../src/platform/game_hud.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
std::wstring value(const game_hud::Variables& variables, std::wstring_view name) {
    const auto found = std::find_if(variables.begin(), variables.end(), [&](const auto& one) { return one.first == name; });
    return found == variables.end() ? L"(none)" : found->second;
}
bool near(double a, double b, double by) { return std::abs(a - b) <= by; }
}

int main() {
    using namespace game_hud;
    Look look;
    if (!metal(look).empty() || !mango(look, "/tmp/f").empty()) return 1; // Nothing asked for, nothing set.
    look.measure = true; look.pins = {"fps", "ram"};
    // Only the reading: measured, nothing on the screen.
    if (value(metal(look), L"MTL_HUD_ENABLED") != L"1" || value(metal(look), L"MTL_HUD_LOG_ENABLED") != L"1" || value(metal(look), L"MTL_HUD_OPACITY") != L"0") return 2;
    if (const auto config = value(mango(look, "/tmp/f"), L"MANGOHUD_CONFIG"); config.find(L"no_display=1") == std::wstring::npos ||
        config.find(L"output_folder=/tmp/f") == std::wstring::npos || config.find(L"autostart_log=1") == std::wstring::npos) return 3;
    look.shown = true; look.size = 50; look.graph = true; look.limit = 60;
    if (value(metal(look), L"MTL_HUD_ELEMENTS") != L"fps,frameintervalgraph,memory" || value(metal(look), L"MTL_HUD_SCALE") != L"0.10" ||
        value(metal(look), L"MTL_HUD_OPACITY") != L"(none)") return 4;
    if (const auto config = value(mango(look, {}), L"MANGOHUD_CONFIG"); config.find(L"no_display=0") == std::wstring::npos || config.find(L"fps_limit=60") == std::wstring::npos ||
        config.find(L"font_size=12") == std::wstring::npos || config.find(L"output_folder") != std::wstring::npos || config.find(L"gpu_stats=0") == std::wstring::npos) return 5;
    {
        Look loads;
        loads.shown = loads.cpu_load = true;
        auto config = value(mango(loads, {}), L"MANGOHUD_CONFIG");
        if (config.find(L"no_display=0") == config.npos || config.find(L"cpu_stats,gpu_stats=0") == config.npos ||
            config.find(L"cpu_temp") != config.npos) return 31;
        loads.cpu_load = false; loads.gpu_load = true;
        config = value(mango(loads, {}), L"MANGOHUD_CONFIG");
        if (config.find(L"cpu_stats=0,gpu_stats,") == config.npos || config.find(L"gpu_temp") != config.npos) return 32;
        loads.gpu_load = false; loads.pins = {"cpu", "gpu"};
        config = value(mango(loads, {}), L"MANGOHUD_CONFIG");
        if (config.find(L"cpu_stats,cpu_temp,gpu_stats,gpu_temp") == config.npos) return 33;
    }
    // The corner, the background and the text's colour; the default background is MangoHud's 0.45.
    if (value(metal(look), L"MTL_HUD_ALIGNMENT") != L"topleft" || value(mango(look, {}), L"MANGOHUD_CONFIG").find(L"position=top-left,") == std::wstring::npos ||
        value(mango(look, {}), L"MANGOHUD_CONFIG").find(L"background_alpha=0.45,") == std::wstring::npos || value(mango(look, {}), L"MANGOHUD_CONFIG").find(L"text_color") != std::wstring::npos) return 15;
    {
        auto other = look; other.corner = AppSettings::HudCorner::bottom_right; other.background = 100; other.text_rgb = 0x0AF5C5; other.size = 150;
        const auto config = value(mango(other, {}), L"MANGOHUD_CONFIG");
        if (value(metal(other), L"MTL_HUD_ALIGNMENT") != L"bottomright" || value(metal(other), L"MTL_HUD_SCALE") != L"0.30" || config.find(L"position=bottom-right,") == std::wstring::npos ||
            config.find(L"background_alpha=1.00,") == std::wstring::npos || config.find(L"text_color=0AF5C5") == std::wstring::npos || config.find(L"font_size=36") == std::wstring::npos) return 16;
        other.background = 0;
        if (value(mango(other, {}), L"MANGOHUD_CONFIG").find(L"background_alpha=0.00,") == std::wstring::npos) return 17;
    }
    // The user's own widget keeps its look; only the reading and the limit are added.
    look.own = true;
    if (value(metal(look), L"MTL_HUD_ELEMENTS") != L"(none)" || value(metal(look), L"MTL_HUD_LOG_ENABLED") != L"1") return 6;
    if (const auto config = value(mango(look, "/tmp/f"), L"MANGOHUD_CONFIG"); !config.starts_with(L"read_cfg,") || config.find(L"no_display") != std::wstring::npos) return 7;
    look.measure = false; look.limit = 0;
    if (!metal(look).empty() || !mango(look, {}).empty()) return 8;

    // A line as macOS 14 writes it: first frame, missed, memory, then interval and GPU time of every frame.
    const auto frames = metalFrames("2026-12-22 16:15:59.296 Df My [odd] game[97147:415777e] (libMTLHud.dylib) metal-HUD: 64,0,24.08,16.00,0.07,17.00,0.07,15.00,0.07");
    if (!frames || frames->pid != 97147 || frames->first != 64 || frames->intervals.size() != 3 || !near(frames->intervals[1], 0.017, 1e-9) || frames->cut) return 9;
    if (metalFrames("metal-HUD: ") || metalFrames("something else") || metalFrames("a[1:2] metal-HUD: 1,2,3")) return 10;
    {
        game_fps::History history;
        MetalClock clock;
        MetalFrames second{1, 0, std::vector<double>(50, 0.02), false};
        for (int i = 0; i < 5; ++i) { second.first = static_cast<uint64_t>(i) * 50; clock.add(history, 1, second, 100.0 + i); }
        const auto reading = history.read(clock.now());
        if (reading.status != game_fps::Status::ready || !near(reading.fps, 50, 1.5)) return 11;
        // A shortened line stands for the whole second.
        game_fps::History fast;
        MetalClock fast_clock;
        MetalFrames part{1, 0, std::vector<double>(60, 1 / 120.0), true};
        for (int i = 0; i < 5; ++i) fast_clock.add(fast, 1, part, 100.0 + i);
        if (!near(fast.read(fast_clock.now()).fps, 120, 4)) return 12;
    }
    {
        // MangoHud's file, in pieces cut anywhere.
        std::string file = "os,cpu,gpu,ram,kernel,driver,cpuscheduler\nArch,CPU,GPU,1,6,Mesa,performance\n"
            "fps,frametime,cpu_load,elapsed\n";
        for (int i = 1; i <= 240; ++i) file += "60,16.6,20," + std::to_string(i * 16666667LL) + "\n";
        game_fps::History history;
        MangoLines lines;
        for (size_t at = 0; at < file.size(); at += 37) lines.feed(history, std::string_view(file).substr(at, 37));
        const auto reading = history.read(lines.now());
        if (reading.status != game_fps::Status::ready || !near(reading.fps, 60, 1.5)) { std::cerr << reading.fps << '\n'; return 13; }
    }
    if (dxmtLimit("", 60) != "d3d11.preferredMaxFrameRate=60" || dxmtLimit("a=1", 30) != "a=1;d3d11.preferredMaxFrameRate=30" ||
        dxmtLimit("d3d11.preferredMaxFrameRate=40", 30) != "d3d11.preferredMaxFrameRate=40" || dxmtLimit("a=1", 0) != "a=1") return 14;
    std::cout << "Metal HUD and MangoHud: launch variables, log lines and readings passed\n";
}
