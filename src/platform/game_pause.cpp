#include "game_pause.hpp"
#include "process_freeze.hpp"

#ifdef _WIN32
#include "frame_limiter.hpp"
#include <Windows.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#endif

namespace game_pause {
void recover(const std::filesystem::path& journal) {
    std::error_code error;
    if (!std::filesystem::exists(journal, error)) return;
    if (const auto games = process_freeze::load(journal))
        for (const auto& game : *games) process_freeze::resume(game.processes); // Of a game already running: nothing.
    std::filesystem::remove(journal, error);
}

#ifndef _WIN32
std::unique_ptr<Pause> begin(Request) { return {}; }
#else
namespace {
using Microsoft::WRL::ComPtr;

// Windows 11 ties the suspension to a handle: closed, also by the launcher's own end, it lets the game go on. Undocumented,
// as NtSuspendProcess is; Windows 10 has only that one, and the journal.
using CreateChange = LONG(NTAPI*)(HANDLE*, ACCESS_MASK, void*, HANDLE, ULONG64);
using Change = LONG(NTAPI*)(HANDLE, HANDLE, int, void*, SIZE_T, ULONG64);
using ProcessCall = LONG(NTAPI*)(HANDLE);
template <class T> T ntdll(const char* name) {
    const HMODULE module = GetModuleHandleW(L"ntdll.dll");
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}

class Hold {
public:
    ~Hold() { release(); }
    bool held() const { return held_; }
    bool take(const GameProcess& wanted) {
        if (held_) return true;
        process_ = OpenProcess(PROCESS_SUSPEND_RESUME | PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, wanted.pid);
        if (!process_) return false;
        FILETIME created{}, exited{}, kernel{}, user{};
        if (!GetProcessTimes(process_, &created, &exited, &kernel, &user) ||
            ((static_cast<uint64_t>(created.dwHighDateTime) << 32) | created.dwLowDateTime) != wanted.created ||
            WaitForSingleObject(process_, 0) != WAIT_TIMEOUT) { release(); return false; }
        const auto create = ntdll<CreateChange>("NtCreateProcessStateChange");
        const auto change = ntdll<Change>("NtChangeProcessState");
        if (create && change && create(&state_, 1, nullptr, process_, 0) >= 0) {
            if (change(state_, process_, 0, nullptr, 0, 0) >= 0) return held_ = true;
            CloseHandle(state_); state_ = nullptr;
        }
        const auto suspend = ntdll<ProcessCall>("NtSuspendProcess");
        if (!suspend || !ntdll<ProcessCall>("NtResumeProcess") || suspend(process_) < 0) { release(); return false; }
        return held_ = true;
    }
    void release() {
        if (held_ && state_) {
            if (const auto change = ntdll<Change>("NtChangeProcessState")) change(state_, process_, 1, nullptr, 0, 0);
        } else if (held_) {
            if (const auto resume = ntdll<ProcessCall>("NtResumeProcess")) resume(process_);
        }
        if (state_) CloseHandle(state_);
        if (process_) CloseHandle(process_);
        state_ = process_ = nullptr; held_ = false;
    }
private:
    HANDLE process_ = nullptr, state_ = nullptr;
    bool held_ = false;
};

// The game's sound off for its short run; what the player muted stays muted.
class Hush {
public:
    explicit Hush(DWORD pid) {
        ComPtr<IMMDeviceEnumerator> devices;
        ComPtr<IMMDeviceCollection> list;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(devices.GetAddressOf()))) ||
            FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, list.GetAddressOf()))) return;
        UINT count = 0;
        list->GetCount(&count);
        for (UINT i = 0; i < count; ++i) {
            ComPtr<IMMDevice> device;
            ComPtr<IAudioSessionManager2> manager;
            ComPtr<IAudioSessionEnumerator> sessions;
            int found = 0;
            if (FAILED(list->Item(i, device.GetAddressOf())) ||
                FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(manager.GetAddressOf()))) ||
                FAILED(manager->GetSessionEnumerator(sessions.GetAddressOf())) || FAILED(sessions->GetCount(&found))) continue;
            for (int k = 0; k < found; ++k) {
                ComPtr<IAudioSessionControl> control;
                ComPtr<IAudioSessionControl2> owner;
                ComPtr<ISimpleAudioVolume> volume;
                DWORD process = 0;
                BOOL muted = TRUE;
                if (FAILED(sessions->GetSession(k, control.GetAddressOf())) || FAILED(control.As(&owner)) || FAILED(owner->GetProcessId(&process)) ||
                    process != pid || FAILED(control.As(&volume)) || FAILED(volume->GetMute(&muted)) || muted) continue;
                if (SUCCEEDED(volume->SetMute(TRUE, nullptr))) volumes_.push_back(std::move(volume));
            }
        }
    }
    ~Hush() { for (const auto& volume : volumes_) volume->SetMute(FALSE, nullptr); }
    Hush(const Hush&) = delete;
    Hush& operator=(const Hush&) = delete;
private:
    std::vector<ComPtr<ISimpleAudioVolume>> volumes_;
};

std::filesystem::path gameFolder(DWORD pid) {
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    std::wstring image(32768, L'\0');
    DWORD length = static_cast<DWORD>(image.size());
    const bool read = QueryFullProcessImageNameW(process, 0, image.data(), &length);
    CloseHandle(process);
    image.resize(read ? length : 0);
    return std::filesystem::path(image).parent_path();
}

// Shared with the thread, which may still wait for a window when the pause is over: whoever ends it lets the game go
// itself, and never waits for that thread.
struct State {
    Request request;
    std::mutex mutex;
    std::condition_variable wake;
    bool over = false;
    Hold hold;
    std::atomic<bool> pad{true}, holding{false};

    bool rest() { // Under the mutex.
        if (!request.journal.empty()) process_freeze::save(request.journal, {{"overlay", {request.process}}});
        const bool held = hold.take(request.process);
        holding = held;
        if (!held) forget();
        return held;
    }
    void go() { hold.release(); holding = false; }
    void forget() const { std::error_code error; if (!request.journal.empty()) std::filesystem::remove(request.journal, error); }
    void finish() {
        std::lock_guard lock(mutex);
        if (over) return;
        over = true;
        go(); forget();
        wake.notify_all();
    }
    // False once the pause is over.
    bool wait(unsigned ms) {
        std::unique_lock lock(mutex);
        return !wake.wait_for(lock, std::chrono::milliseconds(ms), [&] { return over; });
    }
};

void run(const std::shared_ptr<State>& state) {
    const auto& request = state->request;
    const auto window = static_cast<HWND>(request.window), owner = static_cast<HWND>(request.owner);
    const auto folder = gameFolder(request.process.pid);
    if (folder.empty() || frame_limiter::antiCheatIn(folder)) { state->finish(); return; }
    // The game first learns that it is behind: it pauses itself, stops its rumble and gives the screen back.
    if (window) SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 250, nullptr);
    if (!state->wait(60)) return;
    // Stopped while it still owns the screen it would keep it, and the overlay would never be seen.
    for (QUERY_USER_NOTIFICATION_STATE screen{}; SUCCEEDED(SHQueryUserNotificationState(&screen)) && screen == QUNS_RUNNING_D3D_FULL_SCREEN;)
        if (!state->wait(100)) return;
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    const auto stand = [&] {
        std::lock_guard lock(state->mutex);
        return !state->over && state->rest();
    };
    if (stand()) {
        ULONGLONG since = GetTickCount64(), asked = since;
        while (state->wait(100)) {
            const auto now = GetTickCount64();
            if (!request.in_front && window && GetForegroundWindow() == window) break; // The player went back to it another way.
            if (owner && now - asked >= 500) {
                asked = now;
                if (!SendMessageTimeoutW(owner, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 1500, nullptr)) break; // Something waits for the game.
            }
            if (now - since < request.rest || state->pad) continue;
            Hush hush(request.process.pid);
            { std::lock_guard lock(state->mutex); if (state->over) break; state->go(); }
            if (!state->wait(breath_ms) || !stand()) break;
            since = GetTickCount64();
        }
    }
    state->finish();
    if (com) CoUninitialize();
}

class Held final : public Pause {
public:
    explicit Held(Request request) : state_(std::make_shared<State>()) {
        state_->request = std::move(request);
        std::thread([state = state_] { run(state); }).detach();
    }
    ~Held() override { state_->finish(); }
    void padHeld(bool held) override { state_->pad = held; }
    bool holding() const override { return state_->holding; }
private:
    std::shared_ptr<State> state_;
};
}

std::unique_ptr<Pause> begin(Request request) {
    if (!request.process.pid || request.process.pid == GetCurrentProcessId()) return {};
    return std::make_unique<Held>(std::move(request));
}
#endif
}
