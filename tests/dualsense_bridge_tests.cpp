// DualSense over Bluetooth: the pure parts shared by the launcher and the bridge (src/platform/dualsense_bridge.hpp):
// the setup's plan, installer exit codes, the pinned installers, the NDJSON line protocol and which pads are offered.
#include "../src/model/controller_models.hpp"
#include "../src/model/bridged_controllers.hpp"
#include "../src/platform/dualsense_bridge.hpp"
#include "../src/dualsense_bridge/bridge_protocol.hpp"
#include "../src/dualsense_bridge/dualsense_effects.hpp"
#include "../src/net/dsx_udp_server.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

int main() {
    using namespace dualsense_bridge;
    // Plan: Windows installs usbip-win2 then HidHide, Linux checks vhci_hcd then the helper; the bridge starts last.
    Status none;
    auto windows = plan(none, true);
    if (windows.steps.size() != 3 || windows.steps[0].kind != StepKind::usbip || windows.steps[1].kind != StepKind::hidhide ||
        windows.steps[2].kind != StepKind::start || windows.steps[0].state != StepState::waiting || windows.terminal()) return 1;
    Status driver; driver.driver = true;
    if (plan(driver, true).steps[0].state != StepState::done || plan(driver, true).steps[1].state != StepState::waiting) return 2;
    auto linux_plan = plan(driver, false);
    if (linux_plan.steps.size() != 3 || linux_plan.steps[0].kind != StepKind::system || linux_plan.steps[0].state != StepState::done ||
        linux_plan.steps[1].kind != StepKind::helper || !linux_plan.find(StepKind::start) || linux_plan.find(StepKind::usbip)) return 3;
    // Ready only with everything and no restart pending; installed without the bridge's program.
    Status full; full.driver = full.hider = full.bridge = true;
    if (!full.ready() || !full.installed()) return 4;
    full.reboot_pending = true;
    if (full.ready() || !full.installed()) return 5;
    full.reboot_pending = false; full.supported = false;
    if (full.ready() || full.installed()) return 6;
    // Windows: drivers without the bridge's service (or with an old one) are not installed: the setup repairs it.
    Status no_service; no_service.driver = no_service.hider = no_service.bridge = true; no_service.service = false;
    if (no_service.installed() || no_service.ready()) return 25;
    // Installer exit codes: 3010 and 1641 ask for a restart; anything else but 0 failed.
    if (exitKind(0) != ExitKind::done || exitKind(3010) != ExitKind::reboot || exitKind(1641) != ExitKind::reboot ||
        exitKind(1603) != ExitKind::failed || exitKind(1) != ExitKind::failed) return 7;
    // Pinned installers: an exact GitHub release file, a size and a full lower-case SHA-256.
    for (const auto* installer : {&usbip_installer, &hidhide_installer}) {
        if (!installer->url.starts_with(L"https://github.com/") || !installer->bytes || installer->sha256.size() != 64) return 8;
        for (const char c : installer->sha256) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 9;
    }
    if (usbip_installer.arguments.find(L"/RESTARTEXITCODE=3010") == std::wstring_view::npos ||
        hidhide_installer.arguments.find(L"/qn") == std::wstring_view::npos) return 10;

    // The line protocol: configure in a fixed order, values clamped.
    if (configureCommand({}) != R"({"cmd":"configure","speaker":false,"mic":false,"haptics_gain":100,"speaker_volume":180})") return 11;
    Settings loud; loud.speaker = true; loud.haptics_gain = 900; loud.speaker_volume = -4;
    if (configureCommand(loud) != R"({"cmd":"configure","speaker":true,"mic":false,"haptics_gain":300,"speaker_volume":0})") return 12;
    auto event = parseEvent(R"({"event":"ready","backend":"usbip-win2"})" "\r\n");
    if (event.kind != EventKind::ready || event.backend != "usbip-win2") return 13;
    event = parseEvent(R"({"event":"pad_attached","mac":"aa:bb:cc:dd:ee:01","model":"dualsense_edge","port":2})");
    if (event.kind != EventKind::pad_attached || event.mac != "aa:bb:cc:dd:ee:01" || event.model != Model::dualsense_edge || event.port != 2) return 14;
    event = parseEvent(R"({"event":"pad_detached","mac":"aa:bb:cc:dd:ee:01"})");
    if (event.kind != EventKind::pad_detached || event.model != Model::dualsense || event.port != -1) return 15;
    event = parseEvent(R"({"event":"error","code":"reboot_required","detail":"usbip2_ude"})");
    if (event.kind != EventKind::error || event.code != "reboot_required" || event.detail != "usbip2_ude") return 16;
    for (const auto* bad : {"", "not json", "[1,2]", R"({"event":"pad_attached"})", R"({"event":"later"})", R"({"event":5})"})
        if (parseEvent(bad).kind != EventKind::unknown) return 17;

    // Which pads are offered: a DualSense or Edge over Bluetooth (Classic HID or LE GATT paths), never over USB.
    if (!dualsense(0x054c, 0x0ce6) || !dualsense(0x054c, 0x0df2) || dualsense(0x054c, 0x05c4) || dualsense(0x045e, 0x0ce6)) return 18;
    if (!devices::bluetoothHidPath(L"\\\\?\\HID#{00001124-0000-1000-8000-00805F9B34FB}_VID&0002054c_PID&0ce6&Col01#9&1a2b#{4d1e55b2}") ||
        !devices::bluetoothHidPath(L"\\\\?\\HID#{00001812-0000-1000-8000-00805f9b34fb}&Dev&VID_054c&PID_0ce6#a&1") ||
        devices::bluetoothHidPath(L"\\\\?\\HID#VID_054C&PID_0CE6&MI_03#8&2b3c#{4d1e55b2}") || devices::bluetoothHidPath(L"")) return 19;
    devices::Controller pad{L"bt", L"DualSense", L"", devices::Picture::dualsense};
    pad.bluetooth = true;
    if (!devices::bluetoothDualSense(pad)) return 20;
    pad.picture = devices::Picture::dualsense_edge;
    if (!devices::bluetoothDualSense(pad)) return 21;
    pad.connected = false;
    if (devices::bluetoothDualSense(pad)) return 22; // A remembered pad in the panel is not connected.
    pad.connected = true; pad.picture = devices::Picture::dualshock4;
    if (devices::bluetoothDualSense(pad)) return 23;
    pad.picture = devices::Picture::dualsense; pad.bluetooth = false;
    if (devices::bluetoothDualSense(pad)) return 24;

    // The gallery keeps the USB path for input and the physical address for
    // Disconnect, even with a second remembered pad and a wired pad of the same model.
    {
        devices::Controller bt{L"physical", L"DualSense", L"Bluetooth", devices::Picture::dualsense};
        bt.bluetooth = true;
        bt.bluetooth_id = L"bluetooth:aabbccddee01";
        bt.timing = {17, 2};
        auto other = bt;
        other.id = other.bluetooth_id = L"bluetooth:aabbccddee02";
        other.connected = false;
        devices::Controller wired{L"wired", L"DualSense", L"USB", devices::Picture::dualsense};
        auto usb = wired;
        usb.id = L"virtual";
        usb.usbip = true;
        usb.battery = 65;
        std::vector list{bt, other, usb, wired};
        devices::mergeBridgedControllers(list, {});
        if (list.size() != 4) return 39;
        devices::mergeBridgedControllers(list, {"AA:BB:CC:DD:EE:01"});
        if (list.size() != 3 || list[0].connected || list[0].id != other.id || list[2].id != wired.id ||
            list[1].id != usb.id || list[1].bluetooth_id != bt.bluetooth_id || list[1].battery != 65 ||
            list[1].timing.interval_ms != 17 || devices::connectionBadge(list[1]) != L"BT+") return 40;
        other.connected = true;
        auto second = usb;
        second.id = L"virtual2";
        second.bridge_id = other.bluetooth_id;
        usb.bridge_id = bt.bluetooth_id;
        list = {second, bt, usb, other};
        devices::mergeBridgedControllers(list, {"aa:bb:cc:dd:ee:01", "aa:bb:cc:dd:ee:02"});
        if (list.size() != 2 || list[0].bluetooth_id != other.bluetooth_id || list[1].bluetooth_id != bt.bluetooth_id) return 41;
    }

    // Both ends of the line protocol agree: launchme's configure parses on the bridge, the bridge's events on launchme.
    namespace bridge = dualsense_bridge_protocol;
    auto command = bridge::parseCommand(configureCommand(loud));
    if (command.kind != bridge::CommandKind::configure || command.speaker != true || command.mic != false ||
        command.haptics_gain != 300 || command.speaker_volume != 0) return 26;
    if (bridge::parseCommand(std::string(scan_command)).kind != bridge::CommandKind::scan ||
        bridge::parseCommand(std::string(shutdown_command)).kind != bridge::CommandKind::shutdown) return 27;
    for (const auto* bad : {"", "{", R"({"cmd":"reboot"})", R"({"cmd":"configure","speaker":"yes"})", R"({"cmd":"configure","haptics_gain":1.5})",
                            R"({"cmd":"scan"} trailing)", R"(["cmd","scan"])", R"({"cmd":5})"})
        if (bridge::parseCommand(bad).kind != bridge::CommandKind::unknown) return 28;
    command = bridge::parseCommand(R"( { "speaker" : true , "cmd" : "configure", "unknown": "kept out", "haptics_gain": -9 } )");
    if (command.kind != bridge::CommandKind::configure || command.speaker != true || command.mic || command.haptics_gain != 0) return 29;
    bridge::LiveSettings live;
    bridge::apply(live, command);
    if (!live.speaker || live.mic || live.haptics_gain != 0 || live.speaker_volume != 180) return 30;
    event = parseEvent(bridge::padAttachedEvent("AA:BB:CC:DD:EE:02", false, 1));
    if (event.kind != EventKind::pad_attached || event.mac != "AA:BB:CC:DD:EE:02" || event.model != Model::dualsense || event.port != 1) return 31;
    if (parseEvent(bridge::padDetachedEvent("AA:BB:CC:DD:EE:02")).kind != EventKind::pad_detached) return 32;
    event = parseEvent(bridge::errorEvent("bt_io", "line \"one\"\nline two"));
    if (event.kind != EventKind::error || event.code != "bt_io" || event.detail != "line \"one\"\nline two") return 33;
    if (parseEvent(bridge::readyEvent("vhci_hcd")).backend != "vhci_hcd") return 34;

    // The speaker setting on the game's 4-channel stream: off silences 0-1 and keeps the haptics (2-3) bit-exact.
    std::array<uint8_t, 16> pcm{0x00, 0x40, 0x00, 0xc0, 0x34, 0x12, 0xcc, 0xed, 0xff, 0x7f, 0x01, 0x80, 0x11, 0x22, 0x33, 0x44};
    auto off = pcm;
    bridge::gateSpeaker(off.data(), off.size(), false, 255);
    for (size_t frame = 0; frame < 2; ++frame)
        for (size_t byte = 0; byte < 8; ++byte)
            if (off[frame * 8 + byte] != (byte < 4 ? 0 : pcm[frame * 8 + byte])) return 35;
    auto full_volume = pcm;
    bridge::gateSpeaker(full_volume.data(), full_volume.size(), true, 255);
    if (full_volume != pcm) return 36;
    auto half = pcm;
    bridge::gateSpeaker(half.data(), 7, true, 0); // A partial frame is left alone.
    if (half != pcm) return 37;
    bridge::gateSpeaker(half.data(), half.size(), true, 128); // 0x4000 * 128 / 255 = 0x2020; -0x4000 → -0x2020.
    if (half[0] != 0x20 || half[1] != 0x20 || half[2] != 0xe0 || half[3] != 0xdf || half[4] != 0x34 || half[5] != 0x12) return 38;

    // USB+ badge for wired DualSense / DualSense Edge, distinct player colours, and consistent MAC key across USB+/BT+.
    {
        devices::Controller usb_ds{L"hid-usb-1", L"DualSense", L"USB", devices::Picture::dualsense};
        usb_ds.bridge_id = L"bluetooth:aabbccddeeff";
        devices::Controller usb_edge{L"hid-usb-2", L"DualSense Edge", L"USB", devices::Picture::dualsense_edge};
        usb_edge.bridge_id = L"bluetooth:112233445566";
        devices::Controller usb_xbox{L"hid-usb-3", L"Xbox", L"USB", devices::Picture::xbox};
        if (devices::connectionBadge(usb_ds) != L"USB+" || devices::connectionBadge(usb_edge) != L"USB+" ||
            devices::connectionBadge(usb_xbox) != L"USB") return 42;
        if (devices::padColorKey(usb_ds) != "aabbccddeeff") return 43;
        std::vector pads{usb_ds, usb_edge, usb_xbox};
        std::map<std::string, uint32_t> colors{{"112233445566", 0x22C55Eu}};
        devices::assignDualSenseVisuals(pads, colors);
        if (pads[0].player_index != 1 || pads[0].led_color != 0x0070D1u ||
            pads[1].player_index != 2 || pads[1].led_color != 0x22C55Eu ||
            pads[2].player_index != 0 || pads[2].led_color.has_value()) return 44;
        colors["aabbccddeeff"] = dualsense_effects::color_off;
        devices::assignDualSenseVisuals(pads, colors);
        if (pads[0].led_color.has_value()) return 45;
    }

    // DSX UDP protocol parsing (ArtOfRallyDSX PascalCase & camelCase, triggers, RGB, player/mic LEDs, status, reset).
    {
        using namespace dualsense_effects;
        const auto pkt = parseDsxPacket(
            R"({"Instructions":[)"
            R"({"type":1,"parameters":[0,1,13,2,6]},)"
            R"({"Type":"TriggerUpdate","Parameters":[0,"Right","AutomaticGun",1,5,24]},)"
            R"({"type":2,"parameters":[0,255,64,0]},)"
            R"({"type":3,"parameters":[0,true,false,true,false,true]},)"
            R"({"type":5,"parameters":[0,1]},)"
            R"({"type":0,"parameters":[]}]})");
        if (!pkt.valid || !pkt.status_requested || pkt.instructions.size() != 5) return 46;
        const auto& l_res = pkt.instructions[0];
        if (l_res.kind != DsxInstructionKind::trigger_update || l_res.side != TriggerSide::left ||
            l_res.trigger_block[0] != 0x21 || l_res.trigger_block[1] != 0xfc || l_res.trigger_block[2] != 0x03) return 47;
        const auto& r_gun = pkt.instructions[1];
        if (r_gun.kind != DsxInstructionKind::trigger_update || r_gun.side != TriggerSide::right ||
            r_gun.trigger_block[0] != 0x26 || r_gun.trigger_block[9] != 24) return 48;
        if (pkt.instructions[2].kind != DsxInstructionKind::rgb_update ||
            pkt.instructions[2].r != 255 || pkt.instructions[2].g != 64 || pkt.instructions[2].b != 0) return 49;
        if (pkt.instructions[3].kind != DsxInstructionKind::player_led || pkt.instructions[3].player_leds != 0x15) return 50;
        if (pkt.instructions[4].kind != DsxInstructionKind::mic_led || pkt.instructions[4].mic_led != 2) return 51; // Pulse -> 2.

        // ArtOfRallyDSX sends both pedals, fractional machine strength and the light bar in one frame.
        const auto rally = parseDsxPacket(
            R"({"instructions":[{"type":1,"parameters":[0,2,18,1,9,0,4.7,30,1.5]},)"
            R"({"type":1,"parameters":[0,1,13,0,6]},{"type":2,"parameters":[0,55,200,0]},)"
            R"({"type":3,"parameters":[0,false,true,false,false,false]},{"type":4,"parameters":[0,2,0]}]})");
        if (!rally.valid || rally.instructions.size() < 4 || rally.instructions[0].trigger_block[0] != 0x27 ||
            rally.instructions[0].trigger_block[3] != 40 || rally.instructions[0].trigger_block[5] != 15 ||
            rally.instructions[1].trigger_block[0] != 0x21 || rally.instructions[2].g != 200 ||
            rally.instructions[3].player_leds != 2) return 101;

        // Other modes: Bow, Galloping, SemiAutomaticGun, Machine (float period), CustomTriggerValue, ResetToUserSettings.
        const auto more = parseDsxPacket(
            R"({"instructions":[)"
            R"({"type":1,"parameters":[0,1,14,1,5,4,6]},)"
            R"({"type":1,"parameters":[0,2,15,1,6,2,5,20]},)"
            R"({"type":1,"parameters":[0,1,16,2,6,7]},)"
            R"({"type":1,"parameters":[0,2,18,1,7,3,5,30,1.5]},)"
            R"({"type":1,"parameters":[0,1,12,"PulseA",4,8,12]},)"
            R"({"type":6,"parameters":[0,1]},)"
            R"({"type":7,"parameters":[0]}]})");
        if (!more.valid || more.instructions.size() != 7) return 52;
        if (more.instructions[0].trigger_block[0] != 0x22 || more.instructions[1].trigger_block[0] != 0x23 ||
            more.instructions[2].trigger_block[0] != 0x25 || more.instructions[3].trigger_block[0] != 0x27 ||
            more.instructions[3].trigger_block[5] != 15 || more.instructions[4].trigger_block[0] != 0x25 ||
            more.instructions[5].player_leds != 0x0A ||
            more.instructions[6].kind != DsxInstructionKind::reset_to_user) return 53;
        if (parseDsxPacket("{broken").valid || parseDsxPacket("[]").valid) return 54;

        // HID report builders (USB 48 B, BT 78 B + CRC) and bridge overlay priority (DSX > native game > user).
        PadOverlay ov;
        ov.has_user_led = true; ov.user_r = 0; ov.user_g = 112; ov.user_b = 209;
        ov.has_user_player_leds = true; ov.user_player_leds = 0x04;
        std::array<uint8_t, 47> ds{};
        ds[1] = 0x04; ds[44] = 10; ds[45] = 20; ds[46] = 30; // Native game LED.
        applyOverlayToDsState(ds, ov, true, false, false);
        if (ds[44] != 10 || ds[45] != 20 || ds[46] != 30 || ds[43] != 0x24) return 55; // Native game LED wins over user.
        applyOverlayToDsState(ds, ov, false, false, false);
        if (ds[44] != 0 || ds[45] != 112 || ds[46] != 209) return 56; // User LED applies when no native game owns it.
        ov.applyDsx(pkt.instructions[0]);
        ov.applyDsx(pkt.instructions[2]);
        applyOverlayToDsState(ds, ov, true, true, false);
        if (ds[44] != 255 || ds[45] != 64 || ds[46] != 0 || !(ds[0] & 0x08) || ds[21] != 0x21) return 57; // DSX wins over both.
        const auto usb_rep = buildHidOutputReport(false, ov.composeOutput(false));
        const auto bt_rep = buildHidOutputReport(true, ov.composeOutput(false), 3);
        if (usb_rep.size() != 48 || usb_rep[0] != 0x02 || usb_rep[45] != 255 || usb_rep[46] != 64 ||
            bt_rep.size() != 78 || bt_rep[0] != 0x31 || bt_rep[1] != 0x30 || bt_rep[47] != 255) return 58;
    }

    // Bridge NDJSON round-trip for led and dsx commands.
    {
        const auto led_line = ledCommand("aa:bb:cc:dd:ee:01", 34, 197, 94, 0x0A, true);
        const auto led_cmd = bridge::parseCommand(led_line);
        if (led_cmd.kind != bridge::CommandKind::led || led_cmd.mac != "aa:bb:cc:dd:ee:01" ||
            led_cmd.r != 34 || led_cmd.g != 197 || led_cmd.b != 94 || led_cmd.player_leds != 0x0A || !led_cmd.reset_game) return 59;
        DsxBridgeUpdate upd;
        upd.rgb = std::array<uint8_t, 3>{255, 0, 128};
        upd.left_trigger = dualsense_effects::encodeTriggerEffect(dualsense_effects::TriggerMode::resistance, std::array<int, 2>{2, 6});
        upd.mic_led = 2;
        const auto dsx_line = dsxCommand("aa:bb:cc:dd:ee:01", upd);
        const auto dsx_cmd = bridge::parseCommand(dsx_line);
        if (dsx_cmd.kind != bridge::CommandKind::dsx || dsx_cmd.r != 255 || dsx_cmd.b != 128 || dsx_cmd.mic_led != 2 ||
            !dsx_cmd.left_trigger || (*dsx_cmd.left_trigger)[0] != 0x21) return 60;
        DsxBridgeUpdate clr; clr.clear = true;
        const auto clr_cmd = bridge::parseCommand(dsxCommand("aa:bb:cc:dd:ee:01", clr));
        if (clr_cmd.kind != bridge::CommandKind::dsx || !clr_cmd.clear) return 61;
    }

    // Loopback DSX UDP server on ephemeral port: receives a packet and answers GetDSXStatus.
    {
        std::mutex m;
        std::condition_variable cv;
        dualsense_effects::DsxPacket got;
        bool received = false;
        dsx_udp::Server server;
        if (!server.start(0,
                [&](const dualsense_effects::DsxPacket& p) {
                    { std::lock_guard lock(m); got = p; received = true; }
                    cv.notify_one();
                },
                [] { return dsx_udp::StatusSnapshot{true, 85, 2}; })) return 62;
        const uint16_t port = server.port();
        if (port == 0) return 63;
#ifdef _WIN32
        WSADATA wsa{}; WSAStartup(MAKEWORD(2, 2), &wsa);
        SOCKET client = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        DWORD timeout_ms = 2000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
#else
        int client = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        timeval tv{2, 0};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
        sockaddr_in dest{};
        dest.sin_family = AF_INET;
        dest.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        dest.sin_port = htons(port);
        const std::string payload = R"({"instructions":[{"type":0,"parameters":[]},{"type":2,"parameters":[0,12,34,56]}]})";
        sendto(client, payload.data(), static_cast<int>(payload.size()), 0, reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
        char reply[512]{};
        const int n = recvfrom(client, reply, sizeof(reply) - 1, 0, nullptr, nullptr);
#ifdef _WIN32
        closesocket(client);
#else
        close(client);
#endif
        {
            std::unique_lock lock(m);
            cv.wait_for(lock, std::chrono::seconds(2), [&] { return received; });
        }
        server.stop();
        if (!received || got.instructions.size() != 1 || got.instructions[0].r != 12 || got.instructions[0].g != 34 || got.instructions[0].b != 56) return 64;
        const std::string status_reply(reply, n > 0 ? static_cast<size_t>(n) : 0);
        if (status_reply.find(R"("isControllerConnected":true)") == std::string::npos ||
            status_reply.find(R"("BatteryLevel":85)") == std::string::npos) return 65;
    }

    std::cout << "DualSense bridge plan, installers, line protocol, DSX UDP and colours passed\n";
    return 0;
}
