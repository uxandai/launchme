#include <algorithm>
#include "../src/model/game_fps.hpp"
#include "../src/ui/quick_menu.hpp"
#include "../src/ui/guide_motion.hpp"
#include "../src/platform/display_mode.hpp"
#include <iostream>
#include <limits>

int main() {
    using namespace game_fps;
    const auto near = [](double a, double b) { return std::abs(a - b) < 0.01; };
    History history;
    if (history.read(1).status != Status::collecting) return 1;
    for (int i = 0; i <= 600; ++i) history.present(1, 10 + i / 60.0);
    auto result = history.read(20);
    if (result.status != Status::ready || !near(result.fps, 60) || !near(result.low, 60)) return 2;
    // A second swapchain must not double the application's FPS.
    for (int i = 0; i <= 150; ++i) history.present(2, 10 + i / 15.0);
    result = history.read(20);
    if (!near(result.fps, 60)) return 3;
    if (history.read(24).status != Status::collecting) return 4;
    history.clear();
    // 199 x 10 ms plus a 100 ms hitch: 1% low averages the TWO slowest
    // intervals (100 and 10 ms), so 18.18 FPS, not 10 FPS or a percentile.
    double time = 1;
    history.present(7, time);
    for (int i = 0; i < 200; ++i) { time += i == 50 ? 0.1 : 0.01; history.present(7, time); }
    result = history.read(time);
    if (!near(result.fps, 100) || !near(result.low, 2.0 / 0.11)) return 5;
    // The curve: 96 slices over six seconds; the hitch lifts its slice (a mean of 62 ms of frames) and the steady parts read 10 ms.
    if (result.graph.size() != 96) return 20;
    const auto peak = *std::max_element(result.graph.begin(), result.graph.end());
    if (peak < 20 || peak > 101 || result.graph.back() < 9.9f || result.graph.back() > 10.1f) return 21;
    history.present(7, time); history.present(7, time - 1);
    history.present(7, std::numeric_limits<double>::quiet_NaN());
    if (history.read(time) != result) return 6;
    // The hitch ages out; the history and 1% low are bounded to 60 seconds.
    for (int i = 0; i < 6500; ++i) { time += 0.01; history.present(7, time); }
    result = history.read(time);
    if (!near(result.fps, 100) || !near(result.low, 100)) return 7;
    history.clear();
    if (history.read(time).fps || history.read(time).low) return 8;
    for (int i = 0; i < 10; ++i) history.present(7, time + i / 60.0);
    if (history.read(time + 0.15).low) return 9;
    // Over a game the bar is Start, Przełącz grę and Close (a group of their own), then Kontrolery, Dźwięk, Widgety,
    // Ustawienia and Zasilanie: no search, library, store or downloads. The launcher's own bar keeps its order.
    for (int plugins = 0; plugins < 5; ++plugins) {
        using A = quick_menu::Action;
        const A expected[] = {A::game, A::switch_game, A::close_game, A::dashboard, A::controllers, A::audio, A::widgets, A::settings, A::power};
        if (quick_menu::count(plugins, true) != quick_menu::guide_count) return 10;
        {   // Więcej: six items at most beside it, and every item in one of the two halves exactly once.
            using namespace quick_menu;
            const uint32_t fold = bar_item::all | bar_item::fold, rest = fold | bar_item::rest;
            const auto first = items(1, true, fold), second = items(1, true, rest), whole = items(1, true, bar_item::all);
            if (first.count != folded_items + 1 || first.list[4] != Action::more || first.list[5] != Action::settings || first.list[6] != Action::power ||
                second.list[0] != Action::less || first.count - 1 + second.count - 1 != whole.count) return 27;
            for (int i = 0; i < whole.count; ++i) {
                int seen = 0;
                for (int k = 0; k < first.count; ++k) seen += first.list[static_cast<size_t>(k)] == whole.list[static_cast<size_t>(i)];
                for (int k = 0; k < second.count; ++k) seen += second.list[static_cast<size_t>(k)] == whole.list[static_cast<size_t>(i)];
                if (seen != 1) return 28;
            }
            if (items(1, true, bar_item::fold | bar_item::store | bar_item::downloads).count != 6) return 29; // Six fit: nothing folds.
        }
        for (int i = 0; i < quick_menu::guide_count; ++i)
            if (quick_menu::action(i, plugins, true) != expected[i]) return 11;
        const auto home = quick_menu::center(1600, 0, plugins, true), close = quick_menu::center(1600, 2, plugins, true), next = quick_menu::center(1600, 3, plugins, true);
        if (!near(close - home, 232) || !near(next - close, 148) ||
            quick_menu::hit(1600, 900, (close + next) * 0.5f, 835, plugins, true) != -1 ||
            quick_menu::hit(1600, 900, close, 835, plugins, true) != 2) return 12;
    }
    // The glass game bar: readouts at the left, then the same icons a step apart, the first three a group of their
    // own; all inside the screen; a narrow screen drops the readouts; the icons are hit where they are drawn.
    {
        namespace gb = quick_menu::glass;
        for (const float width : {1920.0f, 1440.0f, 3440.0f}) {
            if (gb::readoutWidth(width) != gb::readouts || gb::left(width) < 0 || gb::left(width) + gb::panelWidth(width) > width) return 18;
            if (gb::center(width, 0) - gb::box * 0.5f < gb::left(width) + gb::pad + gb::readouts) return 19;
            for (int i = 1; i < quick_menu::guide_count; ++i)
                if (!near(gb::center(width, i) - gb::center(width, i - 1), i == quick_menu::prefix(true) ? gb::step + gb::group_gap : gb::step)) return 20;
            const float y = quick_menu::guideCenterY(900, 1, true);
            if (!near(y, 900 - gb::margin - gb::bar_h * 0.5f) || quick_menu::guideCenterY(900, 0, true) < 900 + gb::bar_h * 0.5f) return 21;
            for (int i = 0; i < quick_menu::guide_count; ++i)
                if (quick_menu::guideHit(width, 900, quick_menu::guideCenter(width, i, true), y, 1, true) != i) return 22;
            if (quick_menu::guideHit(width, 900, (gb::center(width, 2) + gb::center(width, 3)) * 0.5f, y, 1, true) != -1 ||
                quick_menu::guideHit(width, 900, gb::center(width, 4), y - gb::bar_h, 1, true) != -1) return 23;
            // Przełącz grę's list stands above the panel.
            if (!(quick_menu::switcher::bottom(900, 1, true) < y - gb::bar_h * 0.5f)) return 24;
        }
        // The readout cards fill their part exactly; the icon cells never touch.
        if (!near(gb::fps_w + gb::mode_w + gb::hdr_w + gb::vrr_w + 3 * gb::card_gap, gb::readouts) || gb::box >= gb::step ||
            gb::box + 2 * gb::pad > gb::bar_h + 0.5f) return 32;
        if (gb::readoutWidth(1000) != 0 || gb::left(1000) < 0 || gb::center(1000, 0) - gb::box * 0.5f < gb::left(1000)) return 25;
        // The circles keep their own geometry.
        if (!near(quick_menu::guideCenter(1600, 2, false), quick_menu::center(1600, 2, quick_menu::store_slots, true))) return 26;
    }
    // VRR from the EDID: AMD's FreeSync block, the HDMI Forum's VRR range (10-bit maximum), nothing without either.
    {
        const auto edid = [](std::vector<uint8_t> block) {
            std::vector<uint8_t> data(256, 0);
            const uint8_t header[8]{0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
            std::copy(header, header + 8, data.begin());
            data[126] = 1;
            data[128] = 0x02; data[129] = 0x03; data[130] = static_cast<uint8_t>(4 + block.size());
            std::copy(block.begin(), block.end(), data.begin() + 132);
            return data;
        };
        const std::vector<uint8_t> freesync{(3 << 5) | 8, 0x1A, 0x00, 0x00, 0x01, 0x01, 48, 144, 0x00};
        if (display_mode::edidVrr(edid(freesync)) != display_mode::Range{48, 144}) return 27;
        const std::vector<uint8_t> hdmi{(3 << 5) | 11, 0xD8, 0x5D, 0xC4, 0x01, 0x78, 0x00, 0x00, 0x00, 0x00, 40, 120};
        if (display_mode::edidVrr(edid(hdmi)) != display_mode::Range{40, 120}) return 28;
        const std::vector<uint8_t> hdmi_high{(3 << 5) | 11, 0xD8, 0x5D, 0xC4, 0x01, 0x78, 0x00, 0x00, 0x00, 0x00, 40 | 0x40, 300 & 0xFF};
        if (display_mode::edidVrr(edid(hdmi_high)) != display_mode::Range{40, 300}) return 29;
        const std::vector<uint8_t> scdb{(7 << 5) | 11, 0x79, 0x00, 0x00, 0x01, 0x78, 0x00, 0x00, 0x00, 0x00, 48, 120};
        if (display_mode::edidVrr(edid(scdb)) != display_mode::Range{48, 120}) return 30;
        const std::vector<uint8_t> other{(3 << 5) | 5, 0x03, 0x0C, 0x00, 0x10, 0x00}; // HDMI 1.4's block: no VRR.
        if (display_mode::edidVrr(edid(other)) || display_mode::edidVrr(std::vector<uint8_t>(256, 0)) || display_mode::edidVrr({})) return 31;
    }
    GuideMotion motion;
    motion.open(400);
    if (!motion.hidden()) return 13;
    motion.step(0.016f, false, false, 400);
    if (motion.bar <= 0 || motion.bar >= 1 || motion.drawer != 0) return 14;
    for (int i = 0; i < 30; ++i) motion.step(0.016f, false, false, 400);
    if (motion.bar != 1 || motion.opacity != 1) return 15;
    for (int i = 0; i < 30; ++i) motion.step(0.016f, false, true, 516);
    if (motion.drawer != 1 || motion.bar != 0 || !motion.circle.settled(516)) return 16;
    for (int i = 0; i < 20; ++i) motion.step(0.016f, true, false, 516);
    if (!motion.hidden()) return 17;
    std::cout << "Game FPS cadence, swapchain isolation, 1% low, stale samples, overlay bar, glass bar and EDID VRR passed\n";
}
