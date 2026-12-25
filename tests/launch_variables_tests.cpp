// "Proton i zmienne": a card's switch writes its word into Steam-style launch options and leaves the rest.
#include "../src/model/launch_variables.hpp"

#include <cstdlib>
#include <iostream>
#include <set>

using namespace launch_variables;

namespace {
const Card& card(std::span<const Card> list, std::string_view id) {
    for (const auto& item : list) if (item.id == id) return item;
    std::cerr << "no card " << id << '\n';
    std::exit(1);
}
int check(const std::string& got, const std::string& want, int code) {
    if (got == want) return 0;
    std::cerr << code << ": got  " << got << "\n     want " << want << '\n';
    return code;
}
} // namespace

int main() {
    for (const auto list : {protonCards(), macCards()}) {
        std::set<std::string> ids;
        for (const auto& item : list) {
            if (!ids.insert(item.id).second || !item.icon || !item.title || !item.detail) return 1;
            if (!item.picks.empty() && item.picks.front().variable) return 2; // The first leaves it to the runner.
            // On, off and the text is what it was; with other words around too.
            for (const std::string text : {"", "-dx11 -novid", "FOO='a b' gamescope -f -- %command% -dx11"}) {
                const auto on = item.picks.empty() ? toggled(item, text, true) : picked(item, text, 1);
                if (!shown(item, on).on || on.find("%command%") == std::string::npos) { std::cerr << item.id << ": " << on << '\n'; return 3; }
                const auto off = item.picks.empty() ? toggled(item, on, false) : picked(item, on, 0);
                if (off != text || shown(item, off).on) { std::cerr << item.id << ": " << off << '\n'; return 4; }
            }
        }
    }
    const auto proton = protonCards();
    const std::string text = "PROTON_DLSS_UPGRADE=310.2 WINEDLLOVERRIDES=\"dinput8=n,b;version=n,b\" mangohud %command% -windowed +name \"a b\"";
    const auto dlss = shown(card(proton, "dlss"), text);
    if (!dlss.on || dlss.custom != "310.2") return 10;
    const auto without = toggled(card(proton, "dlss"), text, false);
    if (int code = check(without, "WINEDLLOVERRIDES=\"dinput8=n,b;version=n,b\" mangohud %command% -windowed +name \"a b\"", 11)) return code;
    if (int code = check(toggled(card(proton, "wined3d"), without, true),
                         "WINEDLLOVERRIDES=\"dinput8=n,b;version=n,b\" PROTON_USE_WINED3D=1 mangohud %command% -windowed +name \"a b\"", 12)) return code;
    if (int code = check(toggled(card(proton, "gamemode"), text, true),
                         "PROTON_DLSS_UPGRADE=310.2 WINEDLLOVERRIDES=\"dinput8=n,b;version=n,b\" gamemoderun mangohud %command% -windowed +name \"a b\"", 13)) return code;
    if (value(text, "WINEDLLOVERRIDES") != "dinput8=n,b;version=n,b" || value(text, "name")) return 14;
    // Switched off by its value, and switched on again in its place.
    if (shown(card(proton, "wayland"), "PROTON_ENABLE_WAYLAND=0 A=1 %command%").on) return 15;
    if (int code = check(toggled(card(proton, "wayland"), "PROTON_ENABLE_WAYLAND=0 A=1 %command%", true), "PROTON_ENABLE_WAYLAND=1 A=1 %command%", 16)) return code;
    // An empty value is a value.
    if (int code = check(toggled(card(proton, "preload"), "", true), "LD_PRELOAD=\"\" %command%", 17)) return code;
    if (!shown(card(proton, "preload"), "LD_PRELOAD= %command%").on || shown(card(proton, "preload"), "LD_PRELOAD=/usr/lib/a.so %command%").on) return 18;
    // HDR: one variable takes the other's place.
    const auto& hdr = card(proton, "hdr");
    if (int code = check(picked(hdr, "DXVK_HDR=1 %command%", 2), "DXVK_NO_HDR=1 %command%", 19)) return code;
    if (shown(hdr, "DXVK_NO_HDR=1 %command%").pick != 2 || shown(hdr, "").pick != 0) return 20;
    if (shown(card(macCards(), "upscale"), "DXMT_CONFIG=d3d11.preferredMaxFrameRate=60 %command%").pick != -1) return 21;
    if (shown(card(macCards(), "no_msync"), "WINEMSYNC=1 %command%").on) return 22;

    if (runner("launchme:GE-Proton11-11") != ge || runner("Proton-CachyOS 11.0") != cachy || runner("proton-cachyos-slr") != cachy || runner("proton_9") != valve ||
        runner("steam-common:Proton 10.0") != valve || runner("Proton - Experimental") != valve || runner("UMU-Proton") != every || runner("system:wine") != every || runner("") != every) return 30;

    // The fields of the full settings, and back.
    LaunchOptions options;
    options.wayland = options.dlss_upgrade = options.pulse_latency = true;
    options.hdr = LaunchOptions::Hdr::off;
    options.sync = LaunchOptions::Sync::esync;
    options.dxvk_hud = "fps";
    options.fsr_strength = 4;
    options.environment = {{"FOO", "1"}, {"PROTON_DLSS_UPGRADE", "310.2"}};
    auto next = options;
    const auto list = fieldVariables(options);
    next.environment = options.environment;
    next.environment.insert(next.environment.end(), list.begin(), list.end());
    if (list.size() != 6) return 40; // Not DLSS: the variable typed by hand wins.
    clearFields(next);
    if (next.wayland || next.sync != LaunchOptions::Sync::automatic) return 41;
    foldFields(next);
    auto want = options;
    want.dlss_upgrade = false;
    if (!(next == want)) return 42;
    LaunchOptions mixed;
    mixed.environment = {{"PROTON_NO_FSYNC", "1"}, {"PROTON_ENABLE_WAYLAND", "0"}};
    const auto as_typed = mixed;
    foldFields(mixed);
    if (!(mixed == as_typed)) return 43;
    std::cout << "launch variables: ok\n";
    return 0;
}
