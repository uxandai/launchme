#pragma once
// Obsługa DualSense przez Bluetooth (src/app/dualsense_bt.cpp): what the system has for the bridge, the offer
// shown when a DualSense connects over Bluetooth, the setup/options dialog, per-pad LED colours, direct USB+/BT
// HID output and the optional DSX UDP (127.0.0.1:6969) mod receiver.
#include "../dualsense_bridge/dualsense_effects.hpp"
#include "../net/dsx_udp_server.hpp"
#include "../platform/dualsense_bridge.hpp"
#include "../platform/dualsense_output.hpp"
#include "../ui/dualsense_setup_view.hpp"

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

struct DualSenseBtState {
#ifdef LAUNCHME_UI_TEST
    // UI tests never read the service manager, download drivers or run installers: nothing is installed.
    dualsense_bridge::Backend backend{
        [] { return dualsense_bridge::Status{}; },
        [](const dualsense_bridge::Report&, const std::atomic_bool&) {
            dualsense_bridge::Progress progress; progress.outcome = dualsense_bridge::Outcome::failed; return progress;
        },
        [] { return std::filesystem::path{}; }};
#else
    dualsense_bridge::Backend backend = dualsense_bridge::systemBackend();
#endif
    std::optional<dualsense_bridge::Status> status; // Last read (on a worker); none until the first answer.
    bool status_reading = false;
    uint64_t status_generation = 0;
    // The offer: a DualSense came over Bluetooth while the bridge is off. Shown once a session, when nothing
    // else is in the way (a game, a dialog, the screensaver); "Nie pytaj ponownie" is kept in the settings.
    bool offer_pending = false, offer_shown = false;
    std::set<std::wstring> bluetooth_pads; // Ids of the Bluetooth DualSense pads seen connected, for "newly connected".
    // The setup's dialog and its worker.
    int test_serial = 0;
    dualsense_setup_ui::State setup;
    uint64_t setup_generation = 0;
    std::shared_ptr<std::atomic_bool> cancel;
    bool enable_after_setup = false; // Opened from the switch or the offer: a finished setup turns the bridge on.
    // The running bridge: started while the switch is on and the system is ready, closed when it goes off or
    // launchme closes (the bridge then reveals the Bluetooth pads it hid).
    std::unique_ptr<dualsense_bridge::Client> client;
    bool client_starting = false;
    uint64_t client_generation = 0;
    std::set<std::string> attached; // Bluetooth addresses of the pads the bridge shows as USB pads now.
    std::wstring bridge_error;      // The last reason it could not start or attach (Polish source text or the bridge's).
    // The Bluetooth pad hidden and its USB twin appearing (or the reverse when the bridge stops) is one pad,
    // not a disconnect and a connect: DualSense controller toasts are skipped until then (GetTickCount64).
    uint64_t quiet_until = 0;
    bool leftovers_checked = false; // The bridge off: pads a crashed run hid were looked for this session.
    int restarts = 0;            // Unexpected exits within restart_window: retried a few times, then left off.
    uint64_t restart_window = 0;
    // Direct USB+ / plain BT HID output (injectable writer in tests; lazy-started on demand).
    std::unique_ptr<DualSenseOutput> direct_output;
    DualSenseOutput::Writer direct_writer; // Optional test hook: when set, used instead of OS HID writes.
    // DSX UDP mod receiver (127.0.0.1:6969) and per-pad LED/trigger overlay state (keyed by padColorKey).
    dsx_udp::Server dsx_server;
    bool dsx_port_busy = false;
    uint64_t dsx_last_packet = 0;
    // Światło w kolorach gry: the focused game's colour as sent, and the next one while the focus still moves.
    std::optional<uint32_t> game_light, game_light_next;
    float game_light_wait = 0;
    std::atomic_int dsx_pad_count{0};
    std::atomic_int dsx_battery{100};
    std::map<std::string, dualsense_effects::PadOverlay> overlays;
    std::map<std::string, std::pair<uint32_t, int>> last_synced_led; // pad_key -> {resolved_rgb_with_flag, player_index}
};
