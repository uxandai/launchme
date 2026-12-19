// Windows side of the DualSense Bluetooth bridge: usbip-win2 and HidHide found in the service manager,
// downloaded from their pinned releases (size and SHA-256 checked) and installed silently through one UAC
// prompt each; a restart they ask for is remembered by this boot's start time. Then the bridge's own service
// (LaunchmeDualSense) is registered through one more prompt, and launchme starts it and talks to it over
// \\.\pipe\launchme-dualsense-bridge (src/dualsense_bridge/bridge_windows_main.inc is the other end).
#include "dualsense_bridge.hpp"
#include "bridge_audio_windows.hpp"
#include "../i18n/i18n.hpp"
#include "../net/http_download.hpp"
#include "atomic_file.hpp"
#include "file_io.hpp"
#include "updater.hpp"
#include "user_config.hpp"

#include <windows.h>
#include <shellapi.h>

#include <shlobj.h>

#include <chrono>
#include <mutex>
#include <string>
#include <thread>

namespace dualsense_bridge {
namespace {
constexpr wchar_t bridge_name[] = L"launchme_dualsense_bridge.exe";
constexpr wchar_t bridge_service[] = L"LaunchmeDualSense";
constexpr wchar_t bridge_pipe[] = LR"(\\.\pipe\launchme-dualsense-bridge)";

bool serviceExists(const wchar_t* name) {
    const auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return false;
    const auto service = OpenServiceW(manager, name, SERVICE_QUERY_STATUS);
    const bool found = service != nullptr;
    if (service) CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return found;
}

// Seconds since the epoch when Windows last started (a minute's jitter between two reads).
int64_t bootTime() {
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    return now - static_cast<int64_t>(GetTickCount64() / 1000);
}
std::filesystem::path rebootStamp() { return userConfigDirectory() / L"dualsense_bridge_reboot.txt"; }
// The stamp holds the boot time of the session that installed a driver asking for a restart.
bool rebootPending() {
    const auto text = file_io::readText(rebootStamp(), 64);
    if (text.empty()) return false;
    int64_t stamp = 0;
    try { stamp = std::stoll(text); } catch (...) { return false; }
    if (std::llabs(bootTime() - stamp) <= 120) return true;
    std::error_code error;
    std::filesystem::remove(rebootStamp(), error); // Restarted since: the drivers are loaded.
    return false;
}
void rememberReboot() {
    std::error_code error;
    std::filesystem::create_directories(rebootStamp().parent_path(), error);
    atomic_file::write(rebootStamp(), std::to_string(bootTime()));
}

std::filesystem::path bridgeProgram() {
    wchar_t path[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (!length || length >= std::size(path)) return {};
    auto program = std::filesystem::path(path).parent_path() / bridge_name;
    std::error_code error;
    return std::filesystem::is_regular_file(program, error) ? program : std::filesystem::path{};
}

// The copy the service runs, in a folder only administrators can write (launchme may be installed per user).
std::filesystem::path serviceProgram() {
    PWSTR folder = nullptr;
    std::filesystem::path program;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &folder)))
        program = std::filesystem::path(folder) / L"Launchme DualSense Bridge" / bridge_name;
    CoTaskMemFree(folder);
    return program;
}

// Registered, and running the same program as this build's bridge (an update brings a new one: repair).
bool serviceCurrent(const std::filesystem::path& bridge) {
    if (bridge.empty() || !serviceExists(bridge_service)) return false;
    const auto installed = serviceProgram();
    std::error_code error;
    if (installed.empty() || !std::filesystem::is_regular_file(installed, error)) return false;
    if (std::filesystem::file_size(installed, error) != std::filesystem::file_size(bridge, error) || error) return false;
    const auto digest = updater::sha256File(bridge);
    return !digest.empty() && digest == updater::sha256File(installed);
}

Status systemStatus() {
    Status status;
    status.driver = serviceExists(L"usbip2_ude");
    status.hider = serviceExists(L"HidHide");
    const auto bridge = bridgeProgram();
    status.bridge = !bridge.empty();
    status.service = serviceCurrent(bridge);
    status.reboot_pending = rebootPending();
    if (!status.driver) status.detail = trKey(L"Brak sterownika usbip-win2.");
    else if (!status.hider) status.detail = trKey(L"Brak sterownika HidHide.");
    else if (!status.bridge) status.detail = trKey(L"Brak programu launchme_dualsense_bridge.exe.");
    else if (!status.service) status.detail = serviceExists(bridge_service) ? trKey(L"Usługa mostka DualSense wymaga aktualizacji.")
                                                                             : trKey(L"Brak usługi mostka DualSense.");
    else if (status.reboot_pending) status.detail = trKey(L"Wymaga restartu komputera.");
    return status;
}

// Downloads a pinned installer into the launcher's tools folder; empty on failure (the step says why).
std::filesystem::path download(const Installer& installer, Step& step, const Report& report, Progress& progress,
                               const std::atomic_bool& cancel) {
    const auto folder = userConfigDirectory() / L"tools" / L"dualsense";
    const auto file = folder / std::filesystem::path(std::wstring(installer.url)).filename();
    std::error_code error;
    if (std::filesystem::is_regular_file(file, error) && std::filesystem::file_size(file, error) == installer.bytes &&
        updater::sha256File(file) == installer.sha256) return file;
    std::filesystem::create_directories(folder, error);
    if (error) { step.detail = trKey(L"Nie można zapisać w folderze narzędzi."); return {}; }
    const std::filesystem::path part = file.native() + L".part";
    step.total = installer.bytes;
    const std::wstring url(installer.url);
    const auto result = httpDownload(url, part, installer.bytes, [&] { return cancel.load(); },
        [&](uint64_t done) { step.done = done; report(progress); },
        [&](std::wstring_view to) {
            return to == url || to.starts_with(L"https://release-assets.githubusercontent.com/") ||
                   to.starts_with(L"https://objects.githubusercontent.com/");
        });
    if (cancel) return {};
    if (result != DownloadError::none) { step.detail = trKey(L"Nie udało się pobrać instalatora."); return {}; }
    if (updater::sha256File(part) != installer.sha256) {
        std::filesystem::remove(part, error);
        step.detail = trKey(L"Suma kontrolna instalatora się nie zgadza.");
        return {};
    }
    if (!MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        step.detail = trKey(L"Nie można zapisać w folderze narzędzi.");
        return {};
    }
    return file;
}

// Runs an installer through UAC and waits for it (they take a minute; never longer than ten).
std::optional<DWORD> runElevated(const std::filesystem::path& file, std::wstring_view arguments, bool& declined) {
    const std::wstring parameters(arguments);
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = file.c_str();
    info.lpParameters = parameters.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) { declined = GetLastError() == ERROR_CANCELLED; return std::nullopt; }
    DWORD code = 1;
    const bool finished = WaitForSingleObject(info.hProcess, 10 * 60 * 1000) == WAIT_OBJECT_0 && GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    if (!finished) return std::nullopt;
    return code;
}

Progress systemInstall(const Report& report, const std::atomic_bool& cancel) {
    auto progress = plan(systemStatus(), true);
    bool reboot = false;
    const auto fail = [&](Step& step, const wchar_t* error) {
        step.state = StepState::failed;
        progress.outcome = Outcome::failed;
        progress.error = error;
        report(progress);
        return progress;
    };
    // Without the bridge the drivers would do nothing: none is installed for it.
    if (bridgeProgram().empty()) return fail(*progress.find(StepKind::start), trKey(L"Brak programu launchme_dualsense_bridge.exe."));
    for (const auto& [kind, installer] : {std::pair{StepKind::usbip, &usbip_installer}, std::pair{StepKind::hidhide, &hidhide_installer}}) {
        auto& step = *progress.find(kind);
        if (step.state == StepState::done) continue;
        if (cancel) { progress.outcome = Outcome::cancelled; report(progress); return progress; }
        step.state = StepState::running;
        step.detail = std::wstring(installer->name) + L" " + std::wstring(installer->version);
        report(progress);
        const auto file = download(*installer, step, report, progress, cancel);
        if (cancel) { progress.outcome = Outcome::cancelled; report(progress); return progress; }
        if (file.empty()) return fail(step, trKey(L"Nie udało się pobrać sterownika."));
        step.done = step.total = 0;
        step.detail = trKey(L"Instalowanie… (potwierdź w oknie Windows)");
        report(progress);
        bool declined = false;
        const auto code = runElevated(file, installer->arguments, declined);
        if (!code) return fail(step, declined ? trKey(L"Nie przyznano uprawnień administratora.") : trKey(L"Instalator nie zakończył pracy."));
        const auto kind_of_exit = exitKind(*code);
        if (kind_of_exit == ExitKind::failed) {
            step.detail = std::wstring(installer->name) + L" · " + std::to_wstring(*code); // The installer's exit code.
            return fail(step, trKey(L"Instalacja sterownika się nie powiodła."));
        }
        if (kind_of_exit == ExitKind::reboot) {
            reboot = true;
            rememberReboot(); // A later step can fail or be cancelled.
        }
        step.state = StepState::done;
        step.detail = std::wstring(installer->name) + L" " + std::wstring(installer->version);
        report(progress);
    }
    // The bridge's service: registered (or brought up to this build) by the bridge itself, as administrator.
    // It needs no loaded driver, so it is done before a restart too: after it the switch just works.
    auto& start = *progress.find(StepKind::start);
    const auto bridge = bridgeProgram();
    if (bridge.empty()) return fail(start, trKey(L"Brak programu launchme_dualsense_bridge.exe."));
    if (cancel) { progress.outcome = Outcome::cancelled; report(progress); return progress; }
    if (!serviceCurrent(bridge)) {
        start.state = StepState::running;
        start.detail = trKey(L"Rejestrowanie usługi… (potwierdź w oknie Windows)");
        report(progress);
        bool declined = false;
        const auto code = runElevated(bridge, L"--install-service", declined);
        if (!code) return fail(start, declined ? trKey(L"Nie przyznano uprawnień administratora.") : trKey(L"Instalator nie zakończył pracy."));
        if (*code != 0 || !serviceCurrent(bridge)) {
            start.detail = std::wstring(L"launchme_dualsense_bridge · ") + std::to_wstring(*code);
            return fail(start, trKey(L"Nie udało się zarejestrować usługi mostka."));
        }
    }
    start.state = StepState::done;
    start.detail.clear();
    if (reboot || rebootPending()) {
        start.detail = trKey(L"Po restarcie komputera Launchme sam włączy obsługę.");
        progress.outcome = Outcome::reboot;
        report(progress);
        return progress;
    }
    progress.outcome = Outcome::finished;
    report(progress);
    return progress;
}
}

namespace {
// One session with the bridge's service: the pipe, a reader thread, and the service's stop when it closes.
class PipeClient final : public Client {
public:
    PipeClient(HANDLE pipe, LineHandler on_line, ExitHandler on_exit)
        : pipe_(pipe), stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr)), on_line_(std::move(on_line)), on_exit_(std::move(on_exit)) {
        reader_ = std::thread([this] { read(); });
    }
    ~PipeClient() override {
        send(shutdown_command);
        SetEvent(stop_);
        if (reader_.joinable()) reader_.join();
        CloseHandle(pipe_); // The service sees the pipe close, reveals the pads and stops.
        CloseHandle(stop_);
    }
    bool send(std::string_view line) override {
        std::lock_guard lock(write_mutex_);
        std::string data(line);
        data.push_back('\n');
        OVERLAPPED overlapped{};
        overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD written = 0;
        bool ok = WriteFile(pipe_, data.data(), static_cast<DWORD>(data.size()), &written, &overlapped) != FALSE;
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(overlapped.hEvent, 3000) == WAIT_OBJECT_0) ok = GetOverlappedResult(pipe_, &overlapped, &written, FALSE) != FALSE;
            else { CancelIoEx(pipe_, &overlapped); GetOverlappedResult(pipe_, &overlapped, &written, TRUE); ok = false; }
        }
        CloseHandle(overlapped.hEvent);
        return ok && written == data.size();
    }

private:
    void read() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        PlaybackDefaults playback;
        if (SUCCEEDED(com)) playback.observe();
        std::string pending;
        char buffer[4096];
        HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        bool stopped = false;
        for (;;) {
            OVERLAPPED overlapped{};
            overlapped.hEvent = event;
            ResetEvent(event);
            DWORD read = 0;
            if (!ReadFile(pipe_, buffer, sizeof(buffer), &read, &overlapped)) {
                if (GetLastError() != ERROR_IO_PENDING) break;
                HANDLE handles[] = {event, stop_};
                DWORD result;
                while ((result = WaitForMultipleObjects(2, handles, FALSE, SUCCEEDED(com) ? playback.interval() : INFINITE)) == WAIT_TIMEOUT)
                    playback.observe();
                if (result != WAIT_OBJECT_0) {
                    CancelIoEx(pipe_, &overlapped);
                    GetOverlappedResult(pipe_, &overlapped, &read, TRUE);
                    stopped = true;
                    break;
                }
                if (!GetOverlappedResult(pipe_, &overlapped, &read, FALSE)) break;
            }
            pending.append(buffer, read);
            for (size_t end; (end = pending.find('\n')) != std::string::npos;) {
                std::string line = pending.substr(0, end);
                pending.erase(0, end + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (SUCCEEDED(com) && parseEvent(line).kind == EventKind::pad_attached) playback.observe(true);
                if (!line.empty() && on_line_) on_line_(std::move(line));
            }
            if (pending.size() > 64 * 1024) break;
        }
        CloseHandle(event);
        if (SUCCEEDED(com)) CoUninitialize();
        if (!stopped && on_exit_) on_exit_(); // The service went away by itself.
    }

    HANDLE pipe_;
    HANDLE stop_;
    LineHandler on_line_;
    ExitHandler on_exit_;
    std::mutex write_mutex_;
    std::thread reader_;
};

std::unique_ptr<Client> startService(LineHandler on_line, ExitHandler on_exit, std::wstring& error) {
    const auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) { error = trKey(L"Nie można uruchomić usługi mostka."); return nullptr; }
    const auto service = OpenServiceW(manager, bridge_service, SERVICE_START | SERVICE_QUERY_STATUS);
    CloseServiceHandle(manager);
    if (!service) { error = trKey(L"Brak usługi mostka DualSense."); return nullptr; }
    // A session that just ended stops its service: wait for that before starting the next one.
    SERVICE_STATUS_PROCESS state{};
    DWORD size = 0;
    const auto query = [&] { return QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE*>(&state), sizeof(state), &size) != FALSE; };
    const auto deadline = GetTickCount64() + 15000;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    // On a quick off/on the old session may still be RUNNING but no longer accept connections.
    // Keep checking the SCM so we start its replacement once the previous process has stopped.
    while (GetTickCount64() < deadline && query()) {
        if (state.dwCurrentState == SERVICE_STOPPED) {
            if (!StartServiceW(service, 0, nullptr) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING) break;
        } else if (state.dwCurrentState == SERVICE_RUNNING) {
            pipe = CreateFileW(bridge_pipe, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (pipe != INVALID_HANDLE_VALUE) break;
        }
        Sleep(100);
    }
    CloseServiceHandle(service);
    if (pipe == INVALID_HANDLE_VALUE) {
        error = state.dwCurrentState == SERVICE_RUNNING ? trKey(L"Usługa mostka nie odpowiada.") :
                                                         trKey(L"Nie można uruchomić usługi mostka.");
        return nullptr;
    }
    // The pipe must belong to the service just started, never to a process that took the name first.
    ULONG server = 0;
    if (!GetNamedPipeServerProcessId(pipe, &server) || server != state.dwProcessId) {
        CloseHandle(pipe);
        error = trKey(L"Usługa mostka nie odpowiada.");
        return nullptr;
    }
    return std::make_unique<PipeClient>(pipe, std::move(on_line), std::move(on_exit));
}
}

namespace {
// The service's list of pads it hid (readable by users); present only while some may still be hidden.
bool leftoversHidden() {
    PWSTR folder = nullptr;
    std::filesystem::path list;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &folder)))
        list = std::filesystem::path(folder) / L"Launchme DualSense Bridge" / L"hidden.txt";
    CoTaskMemFree(folder);
    std::error_code error;
    return !list.empty() && std::filesystem::is_regular_file(list, error) && std::filesystem::file_size(list, error) > 0;
}

void revealLeftovers() {
    if (!leftoversHidden()) return;
    const auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return;
    if (const auto service = OpenServiceW(manager, bridge_service, SERVICE_START)) {
        StartServiceW(service, 0, nullptr); // It reveals them first, then stops when launchme does not connect.
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
}
}

Backend systemBackend() { return {systemStatus, systemInstall, bridgeProgram, startService, revealLeftovers}; }
}
