#include "lossless_host.hpp"
#include "diagnostics.hpp"
#include "hdr_display.hpp"
#include "text_encoding.hpp"
#include "../library/steam.hpp"

#ifdef _WIN32
#include <Windows.h>
#include <shellapi.h>
#pragma comment(lib, "Version.lib")
#endif

#include <atomic>
#include <charconv>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace lossless_scaling {
#ifdef _WIN32
namespace {
constexpr const wchar_t* picture_class = L"LosslessScaling";
std::filesystem::path libraryOf(const std::filesystem::path& program) { return program.parent_path() / L"Lossless.dll"; }

struct Owned {
    HANDLE h = nullptr;
    Owned() = default;
    explicit Owned(HANDLE value) : h(value) {}
    Owned(Owned&& other) noexcept : h(std::exchange(other.h, nullptr)) {}
    Owned& operator=(Owned&& other) noexcept { std::swap(h, other.h); return *this; }
    ~Owned() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    explicit operator bool() const { return h && h != INVALID_HANDLE_VALUE; }
};
bool writeLine(HANDLE to, std::string line) {
    line += '\n';
    DWORD written = 0;
    return WriteFile(to, line.data(), static_cast<DWORD>(line.size()), &written, nullptr) && written == line.size();
}
// Its lines until the other end closes.
template <class Line> void readLines(HANDLE from, Line&& line) {
    std::string pending;
    char buffer[2048];
    for (DWORD got = 0; ReadFile(from, buffer, sizeof(buffer), &got, nullptr) && got;) {
        pending.append(buffer, got);
        for (size_t end; (end = pending.find('\n')) != std::string::npos; pending.erase(0, end + 1)) line(std::string_view(pending).substr(0, end));
        if (pending.size() > 65536) return;
    }
}
std::optional<long long> takeNumber(std::string_view& line) {
    while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
    long long value = 0;
    const auto [at, error] = std::from_chars(line.data(), line.data() + line.size(), value);
    if (error != std::errc{}) return std::nullopt;
    line.remove_prefix(static_cast<size_t>(at - line.data()));
    return value;
}
}

std::string libraryVersion(const std::filesystem::path& program) {
    if (program.empty()) return {};
    const auto file = libraryOf(program);
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(file.c_str(), &ignored);
    std::vector<uint8_t> data(size);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!size || !GetFileVersionInfoW(file.c_str(), 0, size, data.data()) || !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length) || !info) return {};
    return std::to_string(HIWORD(info->dwFileVersionMS)) + '.' + std::to_string(LOWORD(info->dwFileVersionMS)) + '.' +
           std::to_string(HIWORD(info->dwFileVersionLS)) + '.' + std::to_string(LOWORD(info->dwFileVersionLS));
}

// ---- Inside the process -------------------------------------------------------------------------------------
namespace {
namespace inside {
using OnState = void(__cdecl*)(int status, intptr_t window, int width, int height, int to_width, int to_height, bool resized, float factor, int error);
using Init = bool(__cdecl*)(OnState);
using UnInit = void(__cdecl*)();
using Activate = bool(__cdecl*)(intptr_t window);
using KnowsWindows = bool(__cdecl*)(unsigned build);
using ApplySettings = void(__cdecl*)(int, int, int, int, float, bool, int, bool, int, int, int, float, float, int, bool, bool, bool, bool, int, int,
                                     bool, bool, int, int, bool, int, int, int, int, int, int, bool, int);

constexpr UINT request_message = WM_APP + 1, closed_message = WM_APP + 2;
struct Library { Activate activate = nullptr; ApplySettings apply = nullptr; } library;
std::mutex requests_mutex, output_mutex;
std::deque<std::string> requests;

void say(std::string line) {
    std::lock_guard lock(output_mutex);
    writeLine(GetStdHandle(STD_OUTPUT_HANDLE), std::move(line));
}
void __cdecl onState(int status, intptr_t, int width, int height, int to_width, int to_height, bool, float, int error) {
    std::string line = "state";
    for (const int value : {status, error, width, height, to_width, to_height}) line += ' ' + std::to_string(value);
    say(std::move(line));
}
void apply(std::string_view values, HWND window) {
    auto s = parseEngineLine(values);
    if (!s) return;
    if (const auto display = hdr_display::query(window); display && display->enabled) s->hdr = true; // Washed out otherwise.
    library.apply(s->mode, s->fit, s->type, s->subtype, s->factor, s->resize_before, s->sharpness, s->vrs, s->frames, s->size, s->frame_mode, s->multiplier,
                  s->target, s->flow, s->clip_cursor, s->cursor_speed, s->hide_cursor, s->scale_cursor, s->sync, s->latency, s->gsync, s->hdr, s->capture,
                  s->queue, s->fps, s->gpu, s->display, s->left, s->top, s->right, s->bottom, s->multi_display, s->setup);
}
LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM low) {
    static HWND game = nullptr;
    if (message == closed_message) { PostQuitMessage(0); return 0; }
    if (message != request_message) return DefWindowProcW(window, message, wide, low);
    for (;;) {
        std::string request;
        {
            std::lock_guard lock(requests_mutex);
            if (requests.empty()) return 0;
            request = std::move(requests.front());
            requests.pop_front();
        }
        std::string_view line = request;
        if (line == "stop") { PostQuitMessage(0); return 0; }
        if (line.starts_with("apply ")) apply(line.substr(6), game);
        else if (line.starts_with("scale ")) {
            line.remove_prefix(6);
            const auto target = takeNumber(line);
            if (!target || !IsWindow(reinterpret_cast<HWND>(static_cast<intptr_t>(*target)))) continue;
            game = reinterpret_cast<HWND>(static_cast<intptr_t>(*target));
            apply(line, game);
            library.activate(static_cast<intptr_t>(*target));
        }
    }
}
}
}

int runHost() {
    using namespace inside;
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (GetFileType(input) != FILE_TYPE_PIPE) return 2; // Only the launcher starts it.
    const auto failed = [](std::string why) { say("failed " + std::move(why) + " (" + std::to_string(GetLastError()) + ")"); return 1; };
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // It would see a smaller screen otherwise.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    const auto program = find(findSteamRoot());
    if (program.empty()) return failed("not installed");
    if (const auto version = libraryVersion(program); !known(version)) return failed("version " + version);
    const auto folder = program.parent_path();
    SetCurrentDirectoryW(folder.c_str());
    const HMODULE module = LoadLibraryExW(libraryOf(program).c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!module) return failed("library not loaded");
    const auto function = [&](const char* name) { return GetProcAddress(module, name); };
    const auto init = reinterpret_cast<Init>(function("Init"));
    const auto uninit = reinterpret_cast<UnInit>(function("UnInit"));
    const auto knows = reinterpret_cast<KnowsWindows>(function("IsWindowsBuildAtLeast"));
    library.activate = reinterpret_cast<Activate>(function("Activate"));
    library.apply = reinterpret_cast<ApplySettings>(function("ApplySettings"));
    if (!init || !uninit || !knows || !library.activate || !library.apply) return failed("another library");
    if (!knows(19041)) return failed("this Windows"); // It would draw black.
    WNDCLASSEXW kind{sizeof(kind)};
    kind.lpfnWndProc = onMessage;
    kind.hInstance = GetModuleHandleW(nullptr);
    kind.lpszClassName = L"LaunchmeLosslessHost";
    RegisterClassExW(&kind);
    // Through a window: a message to the thread alone is lost while the library runs a loop of its own.
    const HWND window = CreateWindowExW(0, kind.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, kind.hInstance, nullptr);
    if (!window) return failed("no window");
    if (!init(onState)) return failed("not started"); // COM is its own to start on this thread.
    say("ready");
    std::thread([input, window] {
        readLines(input, [&](std::string_view line) {
            { std::lock_guard lock(requests_mutex); requests.emplace_back(line); }
            PostMessageW(window, request_message, 0, 0);
        });
        PostMessageW(window, closed_message, 0, 0);
    }).detach();
    for (MSG message; GetMessageW(&message, nullptr, 0, 0) > 0;) { TranslateMessage(&message); DispatchMessageW(&message); }
    uninit();
    ExitProcess(0); // Without the reader, which waits for a line.
}

// ---- The launcher's side ------------------------------------------------------------------------------------
namespace {
class Host {
public:
    Host() : worker_([this] { work(); }) {}
    ~Host() {
        { std::lock_guard lock(mutex_); quit_ = true; asked_open_ = false; }
        wake_.notify_all();
        worker_.join();
    }
    void open() {
        { std::lock_guard lock(mutex_); if (asked_open_) return; asked_open_ = true; seen_ = {}; seen_.process = Seen::Process::starting; lines_.clear(); }
        wake_.notify_all();
    }
    void close() {
        { std::lock_guard lock(mutex_); if (!asked_open_) return; asked_open_ = false; lines_.clear(); if (seen_.process != Seen::Process::none) seen_.process = Seen::Process::closing; seen_.status = 0; }
        wake_.notify_all();
    }
    void send(std::string line, uintptr_t window = 0) {
        { std::lock_guard lock(mutex_); if (!asked_open_) return; lines_.push_back(std::move(line)); if (window) { seen_.window = window; seen_.error = 0; } }
        wake_.notify_all();
    }
    Seen seen() {
        DWORD pid = 0;
        Seen now;
        { std::lock_guard lock(mutex_); now = seen_; pid = pid_; }
        now.picture = now.status == 2 && picture(pid);
        now.pid = pid;
        return now;
    }
    // Under the lowest of the launcher's own windows that stay on top (the panel, notices, the meter).
    void below() {
        DWORD pid = 0;
        { std::lock_guard lock(mutex_); pid = pid_; }
        const HWND own = picture(pid);
        if (!own) return;
        struct Search { DWORD us; HWND picture, lowest = nullptr; bool passed = false; } search{GetCurrentProcessId(), own};
        EnumWindows([](HWND window, LPARAM data) -> BOOL { // From the top down.
            auto& s = *reinterpret_cast<Search*>(data);
            if (window == s.picture) { s.passed = true; return TRUE; }
            if (!(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST)) return s.passed ? FALSE : TRUE;
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (s.passed && owner == s.us && IsWindowVisible(window)) s.lowest = window;
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        if (search.lowest) SetWindowPos(own, search.lowest, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
private:
    static HWND picture(DWORD pid) {
        if (!pid) return nullptr;
        for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, picture_class, nullptr)) != nullptr;) {
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (owner == pid && IsWindowVisible(window)) return window;
        }
        return nullptr;
    }
    void work() {
        std::unique_lock lock(mutex_);
        for (;;) {
            wake_.wait(lock, [&] { return quit_ || asked_open_; });
            if (quit_) return;
            lock.unlock();
            run();
            lock.lock();
            const bool failed = asked_open_ && !was_ready_; // Ended by itself before it was ready.
            asked_open_ = false;
            pid_ = 0;
            seen_ = {};
            seen_.failed = failed;
        }
    }
    void run() {
        was_ready_ = false;
        SECURITY_ATTRIBUTES inherited{sizeof(inherited), nullptr, TRUE};
        Owned in_read, in_write, out_read, out_write;
        if (!CreatePipe(&in_read.h, &in_write.h, &inherited, 0) || !CreatePipe(&out_read.h, &out_write.h, &inherited, 0) ||
            !SetHandleInformation(in_write.h, HANDLE_FLAG_INHERIT, 0) || !SetHandleInformation(out_read.h, HANDLE_FLAG_INHERIT, 0)) return;
        wchar_t self[32768]{};
        if (const DWORD length = GetModuleFileNameW(nullptr, self, 32768); !length || length >= 32768) return;
        std::wstring command = L"\"" + std::wstring(self) + L"\" " + host_argument;
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        std::vector<uint8_t> attributes(size);
        STARTUPINFOEXW start{};
        start.StartupInfo.cb = sizeof(start);
        start.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        start.StartupInfo.hStdInput = in_read.h; start.StartupInfo.hStdOutput = out_write.h;
        start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (!InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &size)) return;
        HANDLE handles[]{in_read.h, out_write.h};
        Owned job(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        PROCESS_INFORMATION made{};
        // Its own priority: the launcher steps back while a game runs, and a child takes that over.
        const bool created = UpdateProcThreadAttribute(start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof(handles), nullptr, nullptr) &&
            job && SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) &&
            CreateProcessW(self, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT | NORMAL_PRIORITY_CLASS,
                           nullptr, nullptr, &start.StartupInfo, &made);
        DeleteProcThreadAttributeList(start.lpAttributeList);
        if (!created) return;
        const Owned process(made.hProcess), thread(made.hThread);
        if (!AssignProcessToJobObject(job.h, process.h)) { TerminateProcess(process.h, 1); return; }
        in_read = Owned{}; out_write = Owned{};
        { std::lock_guard lock(mutex_); pid_ = made.dwProcessId; }
        ResumeThread(thread.h);
        std::atomic<bool> ended = false;
        std::thread reader([&] {
            readLines(out_read.h, [&](std::string_view line) { answer(line); });
            ended = true;
            { std::lock_guard lock(mutex_); }
            wake_.notify_all();
        });
        const auto begun = GetTickCount64();
        {
            std::unique_lock lock(mutex_);
            for (;;) {
                wake_.wait_for(lock, std::chrono::milliseconds(500), [&] { return ended || quit_ || !asked_open_ || (was_ready_ && !lines_.empty()); });
                if (ended || quit_ || !asked_open_ || (!was_ready_ && GetTickCount64() - begun > 6000)) break;
                while (was_ready_ && !lines_.empty()) {
                    auto line = std::move(lines_.front());
                    lines_.pop_front();
                    lock.unlock();
                    const bool sent = writeLine(in_write.h, std::move(line));
                    lock.lock();
                    if (!sent) break;
                }
            }
        }
        // The library puts the screen back by itself when it is asked to end; it is ended only when it does not.
        writeLine(in_write.h, "stop");
        in_write = Owned{};
        if (WaitForSingleObject(process.h, 1500) != WAIT_OBJECT_0) {
            diagnostics::log("warning", L"Lossless Scaling: its library did not end by itself");
            TerminateJobObject(job.h, 1);
            WaitForSingleObject(process.h, 1000);
        }
        reader.join();
    }
    void answer(std::string_view line) {
        while (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        diagnostics::log("info", L"Lossless Scaling: " + text_encoding::wideLenient(line));
        {
            std::lock_guard lock(mutex_);
            if (line == "ready") { was_ready_ = true; if (asked_open_) seen_.process = Seen::Process::ready; }
            else if (line.starts_with("state ") && asked_open_) {
                line.remove_prefix(6);
                for (int* into : {&seen_.status, &seen_.error, &seen_.from_width, &seen_.from_height, &seen_.to_width, &seen_.to_height})
                    if (const auto value = takeNumber(line)) *into = static_cast<int>(*value);
            }
        }
        wake_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::string> lines_;
    Seen seen_;
    DWORD pid_ = 0;
    bool asked_open_ = false, quit_ = false;
    std::atomic<bool> was_ready_ = false;
    std::thread worker_;
};
}

Engine engine() {
    // Its thread is there from the first use.
    const auto lazy = std::make_shared<std::unique_ptr<Host>>();
    const auto host = [lazy]() -> Host& { if (!*lazy) *lazy = std::make_unique<Host>(); return **lazy; };
    Engine engine;
    engine.open = [host] { host().open(); };
    engine.close = [lazy] { if (*lazy) (*lazy)->close(); };
    engine.apply = [lazy](const EngineSettings& settings) { if (*lazy) (*lazy)->send("apply " + engineLine(settings)); };
    engine.scale = [lazy](uintptr_t window, const EngineSettings& settings) {
        if (*lazy) (*lazy)->send("scale " + std::to_string(static_cast<long long>(window)) + ' ' + engineLine(settings), window);
    };
    engine.seen = [lazy] { return *lazy ? (*lazy)->seen() : Seen{}; };
    engine.below = [lazy] { if (*lazy) (*lazy)->below(); };
    return engine;
}
#else
int runHost() { return 2; }
std::string libraryVersion(const std::filesystem::path&) { return {}; }
Engine engine() { return {}; }
#endif

} // namespace lossless_scaling
