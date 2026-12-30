// Unit tests for Linux Launch Options autocomplete (CachyOS/GE/Valve/Gamescope/DLLs),
// WINEDLLOVERRIDES toggles over Steam-style text, and OSK suggestion strip navigation.
#include "../src/model/launch_autocomplete.hpp"
#include "../src/model/launch_variables.hpp"
#include "../src/ui/onscreen_keyboard.hpp"

#include <algorithm>
#include <iostream>

using namespace launch_autocomplete;

int main() {
    // 1. CachyOS & GE-Proton variable autocomplete before %command%.
    {
        Context ctx;
        ctx.mode = Mode::wine_options;
        ctx.runner = launch_variables::cachy;
        const auto s = suggest(L"wayl", 4, ctx, 6);
        if (s.empty() || s.front().insert != L"PROTON_ENABLE_WAYLAND=1") { std::cerr << "1: wayland\n"; return 1; }
        const auto applied = apply(L"wayl", 4, s.front(), Mode::wine_options);
        if (applied.text != L"PROTON_ENABLE_WAYLAND=1 %command%") { std::cerr << "2: apply wayland\n"; return 2; }
        if (applied.caret != std::wstring(L"PROTON_ENABLE_WAYLAND=1 ").size()) { std::cerr << "3: caret\n"; return 3; }

        const auto fsr = suggest(L"fsr4", 4, ctx, 6);
        if (fsr.size() < 2) { std::cerr << "4: fsr4\n"; return 4; }
        const bool has_rdna3 = std::any_of(fsr.begin(), fsr.end(), [](const Suggestion& x) { return x.insert == L"PROTON_FSR4_RDNA3_UPGRADE=1"; });
        if (!has_rdna3) { std::cerr << "5: missing rdna3\n"; return 5; }

        const auto gp = suggest(L"game-p", 6, ctx, 6);
        if (gp.empty() || gp.front().insert != L"game-performance") { std::cerr << "6: game-performance\n"; return 6; }
        const auto gp_app = apply(L"PROTON_ENABLE_WAYLAND=1 game-p %command%", 30, gp.front(), Mode::wine_options);
        if (gp_app.text != L"PROTON_ENABLE_WAYLAND=1 game-performance %command%") { std::cerr << "7: game-performance apply\n"; return 7; }
    }

    // 2. WINEDLLOVERRIDES="" drops caret inside quotes and immediately suggests DLLs (boosting detected ones).
    {
        Context ctx;
        ctx.mode = Mode::wine_options;
        ctx.detected_dlls = {"winhttp"};
        const auto s = suggest(L"winedll", 7, ctx, 6);
        if (s.empty() || s.front().insert != L"WINEDLLOVERRIDES=\"\"" || s.front().caret_back != 1) { std::cerr << "10: winedll\n"; return 10; }
        const auto app1 = apply(L"winedll", 7, s.front(), Mode::wine_options);
        if (app1.text != L"WINEDLLOVERRIDES=\"\" %command%") { std::cerr << "11: winedll apply\n"; return 11; }
        if (app1.caret != std::wstring(L"WINEDLLOVERRIDES=\"").size()) { std::cerr << "12: caret inside quotes\n"; return 12; }

        // With caret right inside WINEDLLOVERRIDES="", winhttp (detected) should rank #1!
        const auto inside = suggest(app1.text, app1.caret, ctx, 6);
        if (inside.empty() || inside.front().label != L"winhttp=n,b" || inside.front().tag.empty()) { std::cerr << "13: detected winhttp\n"; return 13; }
        const auto app2 = apply(app1.text, app1.caret, inside.front(), Mode::wine_options);
        if (app2.text != L"WINEDLLOVERRIDES=\"winhttp=n,b\" %command%") { std::cerr << "14: winhttp inside quotes\n"; return 14; }
    }

    // 3. Value completion after '=' (DXVK_HUD=) and gamescope flags and post-%command% game args.
    {
        Context ctx;
        ctx.mode = Mode::wine_options;
        const auto hud = suggest(L"DXVK_HUD=fp", 11, ctx, 6);
        if (hud.empty() || !hud.front().insert.starts_with(L"DXVK_HUD=fps")) { std::cerr << "20: dxvk_hud\n"; return 20; }

        const auto gs = suggest(L"gamescope --hd", 14, ctx, 6);
        if (gs.empty() || gs.front().insert != L"--hdr-enabled") { std::cerr << "21: gamescope\n"; return 21; }

        const auto after = suggest(L"mangohud %command% -dx", 22, ctx, 6);
        if (after.size() < 2 || after.front().insert != L"-dx11") { std::cerr << "22: post-command args\n"; return 22; }
    }

    // 4. Dedicated dll_overrides mode: detected boost, skipping already set DLLs, and mode completion after '='.
    {
        Context ctx;
        ctx.mode = Mode::dll_overrides;
        ctx.detected_dlls = {"dxgi"};
        ctx.force_empty = true;
        const auto d1 = suggest(L"", 0, ctx, 6);
        if (d1.empty() || d1.front().insert != L"dxgi=n,b") { std::cerr << "30: detected dxgi\n"; return 30; }
        const auto d2 = suggest(L"dxgi=n,b;din", 12, ctx, 6);
        if (d2.empty() || d2.front().insert != L"dinput8=n,b") { std::cerr << "31: second dll\n"; return 31; }
        const auto app_d2 = apply(L"dxgi=n,b;din", 12, d2.front(), Mode::dll_overrides);
        if (app_d2.text != L"dxgi=n,b;dinput8=n,b") { std::cerr << "32: apply second dll\n"; return 32; }
        const auto modes = suggest(L"custom=", 7, ctx, 6);
        if (modes.size() < 4 || modes.front().insert != L"custom=n,b") { std::cerr << "33: dll modes\n"; return 33; }
    }

    // 5. Quick WINEDLLOVERRIDES toggles over Steam-style text (launch_variables::dllOn / toggleDll).
    {
        const std::string base = "PROTON_ENABLE_WAYLAND=1 %command% -dx12";
        if (launch_variables::dllOn(base, "winhttp", "n,b")) { std::cerr << "40: dllOn false\n"; return 40; }
        const auto t1 = launch_variables::toggleDll(base, "winhttp", "n,b", true);
        if (!launch_variables::dllOn(t1, "winhttp", "n,b")) { std::cerr << "41: dllOn winhttp\n"; return 41; }
        if (t1 != "PROTON_ENABLE_WAYLAND=1 WINEDLLOVERRIDES=winhttp=n,b %command% -dx12" &&
            t1 != "PROTON_ENABLE_WAYLAND=1 WINEDLLOVERRIDES=\"winhttp=n,b\" %command% -dx12") {
            std::cerr << "42: t1=" << t1 << "\n"; return 42;
        }
        const auto t2 = launch_variables::toggleDll(t1, "dxgi", "n,b", true);
        if (!launch_variables::dllOn(t2, "winhttp", "n,b") || !launch_variables::dllOn(t2, "dxgi", "n,b")) {
            std::cerr << "43: t2=" << t2 << "\n"; return 43;
        }
        const auto t3 = launch_variables::toggleDll(t2, "winhttp", "n,b", false);
        if (launch_variables::dllOn(t3, "winhttp", "n,b") || !launch_variables::dllOn(t3, "dxgi", "n,b")) {
            std::cerr << "44: t3=" << t3 << "\n"; return 44;
        }
        const auto t4 = launch_variables::toggleDll(t3, "dxgi", "n,b", false);
        if (t4 != base) { std::cerr << "45: t4=" << t4 << "\n"; return 45; }
    }

    // 6. OSK suggestion strip focus movement and hit-testing.
    {
        osk::State st;
        osk::open(st);
        osk::focus(st, 0, 2);
        if (!osk::move(st, 0, -1, 3) || st.row != -1 || st.key < 0 || st.key >= 3) { std::cerr << "50: osk up to strip\n"; return 50; }
        if (osk::focused(st).kind != osk::Kind::suggestion) { std::cerr << "51: focused suggestion\n"; return 51; }
        const int before = st.key;
        if (!osk::move(st, 1, 0, 3) || st.key != (before + 1) % 3) { std::cerr << "52: osk wrap\n"; return 52; }
        if (osk::move(st, 0, -1, 3)) { std::cerr << "53: osk top boundary\n"; return 53; }
        if (!osk::move(st, 0, 1, 3) || st.row != 0) { std::cerr << "54: osk down to row 0\n"; return 54; }
        const osk::Layout layout{1600, 900, 3};
        const auto pill = layout.suggestionRect(1);
        const auto hit = layout.hit(st, (pill.left + pill.right) * 0.5f, (pill.top + pill.bottom) * 0.5f);
        if (hit[0] != -1 || hit[1] != 1) { std::cerr << "55: osk strip hit\n"; return 55; }
    }

    std::cout << "launch autocomplete: ok\n";
    return 0;
}
