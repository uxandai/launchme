#pragma once
// DualSense / DualSense Edge over Bluetooth as a virtual USB pad (Ustawienia → Kontrolery → Zaawansowane).
// Games unlock the pad's VCM haptics, speaker and native trigger effects only over USB, so a small helper
// process (launchme_dualsense_bridge) shows the Bluetooth pad to the system as a USB DualSense: USB/IP into
// usbip-win2 on Windows, into the kernel's vhci_hcd on Linux, while the physical pad is hidden from games
// (HidHide on Windows, HIDIOCREVOKE through a small privileged helper on Linux).
//
// This header is what the launcher needs: whether the system has the parts (status), the one-time setup of
// the missing ones (install, on a worker, step by step) and the pure helpers both share. The parts are
// pinned here (version, size, SHA-256); tests inject a Backend and never touch drivers or the network.
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dualsense_bridge {

// Sony's USB IDs; the same IDs come over Bluetooth.
inline constexpr uint16_t sony_vendor = 0x054c, dualsense_product = 0x0ce6, dualsense_edge_product = 0x0df2;
inline bool dualsense(uint16_t vendor, uint16_t product) {
    return vendor == sony_vendor && (product == dualsense_product || product == dualsense_edge_product);
}

// What this system has for the bridge.
struct Status {
    bool supported = true;      // False: no way on this system (Linux without vhci_hcd on an immutable OS…).
    bool driver = false;        // Windows: usbip-win2's virtual host controller. Linux: vhci_hcd and usbip.
    bool hider = false;         // Windows: HidHide. Linux: the privileged helper (attach, HIDIOCREVOKE, udev).
    bool bridge = false;        // launchme_dualsense_bridge(.exe) next to the launcher.
    // Windows: the bridge's service (LaunchmeDualSense) is registered and runs this build's bridge. HidHide and
    // usbip-win2 need an administrator, launchme does not run as one: the setup registers an on-demand service
    // once and launchme starts it. Linux: no such part (always true).
    bool service = true;
    bool reboot_pending = false; // A driver was installed and Windows has not restarted since.
    std::wstring detail;        // Why it is not supported, or what the system lacks, for the row and the dialog.
    bool installed() const { return supported && driver && hider && service; }
    bool ready() const { return installed() && bridge && !reboot_pending; }
};

// The setup's steps, in order. Windows: usbip, hidhide, start (registers the bridge's service). Linux: system,
// helper, start.
enum class StepKind { usbip, hidhide, system, helper, start };
enum class StepState { waiting, running, done, failed, skipped };
struct Step {
    StepKind kind = StepKind::start;
    StepState state = StepState::waiting;
    std::wstring detail; // A line under the step: the version, the download's progress, the error.
    uint64_t done = 0, total = 0; // Bytes of a download (0/0: none).
};
enum class Outcome { running, finished, reboot, failed, cancelled };
struct Progress {
    std::vector<Step> steps;
    Outcome outcome = Outcome::running;
    std::wstring error; // Outcome::failed: the reason in a sentence (Polish source text, tr() at drawing).
    bool terminal() const { return outcome != Outcome::running; }
    Step* find(StepKind kind) {
        for (auto& step : steps) if (step.kind == kind) return &step;
        return nullptr;
    }
};
// The steps a setup takes from `status` on this platform: the parts present are listed as done.
Progress plan(const Status& status, bool windows);

using Report = std::function<void(const Progress&)>;

// A running bridge (Windows: a session with its service over a named pipe; Linux: a child process on its
// stdin/stdout). Lines arrive on the client's own thread; closing the client (or launchme going away) ends the
// session and the bridge reveals the pads it hid.
class Client {
public:
    virtual ~Client() = default;
    virtual bool send(std::string_view line) = 0; // One line, without its newline.
};
using LineHandler = std::function<void(std::string line)>; // A line from the bridge (its thread).
using ExitHandler = std::function<void()>;                  // The bridge went away (its thread, once).
// Starts the bridge, blocking (call on a worker): null with `error` filled (Polish source text) on failure.
using Starter = std::function<std::unique_ptr<Client>(LineHandler, ExitHandler, std::wstring& error)>;

struct Backend {
    std::function<Status()> status;
    // Runs on a worker: installs what is missing, reporting every change; `cancel` stops before the next step.
    std::function<Progress(const Report&, const std::atomic_bool& cancel)> install;
    // The bridge's program: launchme_dualsense_bridge(.exe) next to the launcher (empty: missing).
    std::function<std::filesystem::path()> program;
    Starter start;
    // Fail-open after a crash: when a past run left pads hidden and the bridge is off, the bridge is started just to
    // reveal them (Windows: the service starts, reveals, waits for nobody and stops). Blocking; on a worker.
    std::function<void()> reveal_leftovers;
};
Backend systemBackend();

// A pinned third-party installer (Windows): the exact file, its size and digest, and how to run it silently.
struct Installer {
    std::wstring_view name, version, url;
    uint64_t bytes = 0;
    std::string_view sha256; // Lower-case hex.
    std::wstring_view arguments;
};
// usbip-win2 (BSD-2-Clause, attestation-signed: no test signing). Inno Setup with AlwaysRestart=yes: it always
// asks for a restart, reported as 3010 through /RESTARTEXITCODE.
inline constexpr Installer usbip_installer{
    L"usbip-win2", L"0.9.8.1", L"https://github.com/vadimgrn/usbip-win2/releases/download/v.0.9.8.1/USBip-0.9.8.1-x64.exe",
    26083632, "38cad6d4432b52d5bb9409d9ad03b72fdffc4ada4cd3a48fbeca1a2752a8518a",
    L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /RESTARTEXITCODE=3010 /COMPONENTS=main,client"};
// HidHide (MIT): an Advanced Installer bootstrapper around an MSI; /qn silent, 3010 when Windows must restart.
inline constexpr Installer hidhide_installer{
    L"HidHide", L"1.5.230", L"https://github.com/nefarius/HidHide/releases/download/v1.5.230.0/HidHide_1.5.230_x64.exe",
    8078016, "f4bbbcb82e6258641b887c74bc81c4c5f66e4aa811808dfc304347687b7605f6",
    L"/exenoui /qn /norestart"};
// An installer's exit code: 0 done, 3010 / 1641 done but Windows must restart, anything else failed.
enum class ExitKind { done, reboot, failed };
inline ExitKind exitKind(unsigned long code) {
    return code == 0 ? ExitKind::done : code == 3010 || code == 1641 ? ExitKind::reboot : ExitKind::failed;
}

// The bridge's line protocol (NDJSON over the pipe or its stdin/stdout).
struct Settings { bool speaker = false, mic = false; int haptics_gain = 100, speaker_volume = 180; };
std::string configureCommand(const Settings& settings);
std::string ledCommand(std::string_view mac, uint8_t r, uint8_t g, uint8_t b, int player_leds, bool reset_game = false);
struct DsxBridgeUpdate {
    bool clear = false;
    std::optional<std::array<uint8_t, 3>> rgb;
    std::optional<uint8_t> player_leds;
    std::optional<uint8_t> mic_led;
    std::optional<std::array<uint8_t, 11>> left_trigger;
    std::optional<std::array<uint8_t, 11>> right_trigger;
};
std::string dsxCommand(std::string_view mac, const DsxBridgeUpdate& update);
inline constexpr std::string_view scan_command = "{\"cmd\":\"scan\"}";
inline constexpr std::string_view shutdown_command = "{\"cmd\":\"shutdown\"}";
enum class EventKind { unknown, ready, pad_attached, pad_detached, test_status, error };
enum class Model { dualsense, dualsense_edge };
struct Event {
    EventKind kind = EventKind::unknown;
    std::string backend, mac, code, detail;
    Model model = Model::dualsense;
    int port = -1;
    int serial = 0, effect = 0, level = 0, remaining = 0, left = 0, right = 0;
};
// One line from the bridge; unknown or malformed lines come back as EventKind::unknown.
Event parseEvent(std::string_view line);
}
