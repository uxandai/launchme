#pragma once
// A launcher that stands still leaves no crash report. This one asks its window for an answer every few seconds from a
// thread of its own; without one it writes crashes/hang-<time>.dmp (what every thread is doing) and a line in the log,
// once for each such stop. Dialogs and menus of the system answer too, so waiting for the player is no hang.
#ifdef _WIN32
#include "diagnostics.hpp"

#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

namespace hang_watch {
inline constexpr UINT patience_ms = 6000;
inline constexpr DWORD pause_ms = 2000;
inline constexpr size_t kept = 3; // Dumps of this kind; older ones go.

inline void report() {
    const auto& base = diagnostics::detail::folder();
    if (base.empty()) return;
    const auto crashes = base / L"crashes";
    std::error_code error;
    std::filesystem::create_directories(crashes, error);
    std::vector<std::filesystem::path> old;
    for (std::filesystem::directory_iterator it(crashes, error), end; !error && it != end; it.increment(error))
        if (it->path().filename().wstring().starts_with(L"hang-")) old.push_back(it->path());
    std::sort(old.begin(), old.end()); // The time is in the name.
    for (size_t i = 0; i + kept <= old.size(); ++i) { std::error_code own; std::filesystem::remove(old[i], own); }
    const auto name = L"hang-" + diagnostics::detail::stamp(true) + L".dmp";
    const HANDLE file = CreateFileW((crashes / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    const bool written = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
        static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules), nullptr, nullptr, nullptr);
    CloseHandle(file);
    diagnostics::log("warning", written ? L"Not responding -> crashes\\" + name : std::wstring(L"Not responding; no dump could be written"));
}

class Watch {
public:
    explicit Watch(HWND window) {
        // Never waited for: it may be asking the very window that is closing.
        std::thread([window, over = over_] {
            ULONGLONG since = 0;
            while (!over->load() && IsWindow(window)) {
                const auto asked = GetTickCount64();
                DWORD_PTR ignored = 0;
                SetLastError(0);
                const bool answered = SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_NORMAL, patience_ms, &ignored) != 0;
                if (over->load()) return;
                if (!answered && GetLastError() == ERROR_TIMEOUT) {
                    // The computer slept meanwhile: the clock went on, the window had no time to answer.
                    if (!since && GetTickCount64() - asked < 2 * patience_ms) { since = asked; report(); }
                } else if (answered && since) {
                    diagnostics::log("info", L"Responding again after " + std::to_wstring((GetTickCount64() - since) / 1000) + L" s");
                    since = 0;
                }
                Sleep(pause_ms);
            }
        }).detach();
    }
    ~Watch() { over_->store(true); }
    Watch(const Watch&) = delete;
    Watch& operator=(const Watch&) = delete;
private:
    std::shared_ptr<std::atomic<bool>> over_ = std::make_shared<std::atomic<bool>>(false);
};
}
#endif
