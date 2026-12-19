// Linux side of the DualSense Bluetooth bridge's setup: the kernel's own vhci_hcd (mainline, no DKMS) takes
// the virtual USB pad; a small privileged helper attaches it and hides the physical pad (HIDIOCREVOKE).
// The helper and its udev/WirePlumber rules are installed once through pkexec.
#include "dualsense_bridge.hpp"
#include "../i18n/i18n.hpp"
#include "file_io.hpp"

#include "process_spawn.hpp"
#include "../dualsense_bridge/linux_helper/helper_protocol.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <sys/utsname.h>
#include <unistd.h>

#include <climits>
#include <string>

namespace dualsense_bridge {
namespace {
constexpr char helper_path[] = "/usr/local/libexec/launchme/launchme-dualsense-helper";

bool pathExists(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::exists(path, error);
}
// vhci_hcd loaded, or its module present for this kernel (built in also shows under /sys/module).
bool vhciAvailable() {
    if (pathExists("/sys/module/vhci_hcd") || pathExists("/sys/devices/platform/vhci_hcd.0")) return true;
    utsname name{};
    if (uname(&name) != 0) return false;
    const auto folder = std::filesystem::path("/lib/modules") / name.release / "kernel/drivers/usb/usbip";
    for (const auto* file : {"vhci-hcd.ko", "vhci-hcd.ko.xz", "vhci-hcd.ko.zst", "vhci-hcd.ko.gz"})
        if (pathExists(folder / file)) return true;
    return false;
}
// SteamOS and other image-based systems: /usr is read-only, nothing can be added to the kernel.
bool immutableSystem() {
    const auto release = file_io::readText("/etc/os-release", 64 * 1024);
    return release.find("ID=steamos") != std::string::npos || release.find("VARIANT_ID=silverblue") != std::string::npos ||
           release.find("VARIANT_ID=kinoite") != std::string::npos || (access("/usr", W_OK) != 0 && pathExists("/run/ostree-booted"));
}

std::filesystem::path bridgeProgram() {
    char path[PATH_MAX]{};
    const auto length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length <= 0) return {};
    auto program = std::filesystem::path(std::string(path, static_cast<size_t>(length))).parent_path() / "launchme_dualsense_bridge";
    return access(program.c_str(), X_OK) == 0 ? program : std::filesystem::path{};
}

bool helperReady() {
    struct stat socket_info{}, helper_info{};
    if (stat(helper_path, &helper_info) || !S_ISREG(helper_info.st_mode) || helper_info.st_uid != 0 ||
        (helper_info.st_mode & 022) || access(helper_path, X_OK)) return false;
    if (stat(LAUNCHME_HELPER_SOCKET, &socket_info) || !S_ISSOCK(socket_info.st_mode) ||
        socket_info.st_uid != getuid() || access(LAUNCHME_HELPER_SOCKET, W_OK)) return false;
    const auto config = file_io::readText(LAUNCHME_HELPER_CONFIG, 256);
    return config == "uid=" + std::to_string(getuid()) + "\nversion=" +
                     std::to_string(LAUNCHME_HELPER_PROTOCOL_VERSION) + "\n";
}

Status systemStatus() {
    Status status;
    status.driver = vhciAvailable();
    status.hider = helperReady();
    status.bridge = !bridgeProgram().empty();
    status.supported = status.bridge && (status.hider || (!immutableSystem() && pathExists("/run/systemd/system")));
    if (!status.bridge) status.detail = trKey(L"Brak programu launchme_dualsense_bridge.");
    else if (!status.supported) status.detail = trKey(L"Instalacja wymaga systemd i zapisywalnego systemu.");
    else if (!status.driver) status.detail = trKey(L"Brak modułu jądra vhci_hcd (pakiet usbip lub linux-tools).");
    else if (!status.hider) status.detail = trKey(L"Brak pomocnika systemowego DualSense.");
    return status;
}

// An AppImage mount may be readable only by the desktop user. Pass the binary on stdin and the setup
// script as one argument. The installer takes its account from pkexec and uses only fixed system paths.
int installHelper(const std::filesystem::path& directory) {
    const auto script = file_io::readText(directory / "dualsense-setup.sh", 32768);
    if (script.empty()) return -1;
    const int input = open((directory / "launchme-dualsense-helper").c_str(), O_RDONLY | O_CLOEXEC);
    if (input < 0) return -1;
    process_spawn::Options options;
    options.input = input;
    pid_t pid{};
    const int error = process_spawn::spawn({"/usr/bin/pkexec", "/bin/sh", "-c", script, "launchme-dualsense",
                                             "install", std::to_string(LAUNCHME_HELPER_PROTOCOL_VERSION)}, options, pid);
    close(input);
    if (error) return -1;
    const auto code = process_spawn::waitExit(pid, std::chrono::minutes(10));
    if (!code) process_spawn::reapLater(pid);
    return code.value_or(-1);
}

Progress systemInstall(const Report& report, const std::atomic_bool& cancel) {
    const auto status = systemStatus();
    auto progress = plan(status, false);
    const auto fail = [&](StepKind kind, const wchar_t* reason) {
        progress.find(kind)->state = StepState::failed;
        progress.outcome = Outcome::failed;
        progress.error = reason;
        return progress;
    };
    if (!status.supported) return fail(StepKind::start, status.detail.c_str());
    if (!status.driver) return fail(StepKind::system, trKey(L"Zainstaluj moduł vhci_hcd (pakiet usbip lub linux-tools) i spróbuj ponownie."));
    if (!status.hider && !cancel) {
        auto& helper = *progress.find(StepKind::helper);
        helper.state = StepState::running;
        report(progress);
        const auto code = installHelper(bridgeProgram().parent_path());
        if (code == 126 || code == 127) return fail(StepKind::helper, trKey(L"Nie przyznano uprawnień administratora."));
        if (code || !helperReady()) return fail(StepKind::helper, trKey(L"Nie udało się zainstalować pomocnika DualSense. Sprawdź pkexec i systemd."));
        helper.state = StepState::done;
    }
    if (cancel) { progress.outcome = Outcome::cancelled; return progress; }
    progress.find(StepKind::start)->state = StepState::done;
    progress.outcome = Outcome::finished;
    return progress;
}

class ChildClient final : public Client {
public:
    ChildClient(int fd, LineHandler line, ExitHandler ended)
        : socket_(fd), reader_([fd, line = std::move(line), ended = std::move(ended)] {
            std::string pending;
            char bytes[4096];
            for (;;) {
                const auto n = recv(fd, bytes, sizeof(bytes), 0);
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) break;
                pending.append(bytes, static_cast<size_t>(n));
                for (size_t end; (end = pending.find('\n')) != std::string::npos;) {
                    if (line && end) line(pending.substr(0, end));
                    pending.erase(0, end + 1);
                }
                if (pending.size() > 65536) break;
            }
            if (ended) ended();
        }) {}
    ~ChildClient() override {
        send(shutdown_command);
        shutdown(socket_, SHUT_RDWR);
        reader_.join();
        close(socket_);
    }
    bool send(std::string_view command) override {
        const auto bytes = std::string(command) + '\n';
        ssize_t sent;
        do { sent = ::send(socket_, bytes.data(), bytes.size(), MSG_NOSIGNAL | MSG_DONTWAIT); }
        while (sent < 0 && errno == EINTR);
        if (sent == static_cast<ssize_t>(bytes.size())) return true;
        shutdown(socket_, SHUT_RDWR); // Never append to an incomplete command.
        return false;
    }
private:
    int socket_;
    std::thread reader_;
};

std::unique_ptr<Client> startChild(LineHandler line, ExitHandler ended, std::wstring& error) {
    const auto program = bridgeProgram();
    if (program.empty()) { error = trKey(L"Brak programu launchme_dualsense_bridge."); return {}; }
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) == 0) {
        process_spawn::Options options;
        options.input = options.output = pair[1];
        pid_t pid{};
        const int result = process_spawn::spawn({program.string(), "--stdio"}, options, pid);
        close(pair[1]);
        if (!result) {
            process_spawn::reapLater(pid);
            try { return std::make_unique<ChildClient>(pair[0], std::move(line), std::move(ended)); }
            catch (...) { close(pair[0]); throw; }
        }
        close(pair[0]);
    }
    error = trKey(L"Nie można uruchomić usługi mostka.");
    return {};
}
}

Backend systemBackend() { return {systemStatus, systemInstall, bridgeProgram, startChild, {}}; }
}
