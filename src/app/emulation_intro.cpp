// Interfejs / Emulacja → Intro startowe emulacji: full-screen HWND_TOPMOST console boot video with
// audio when launching an emulated game (src/library/emulation_intros.hpp). Covers the emulator's
// startup and shader compilation until the intro finishes and the emulator opens, or until the
// player skips it with Esc, Enter, Space, or gamepad A/B/X/Y.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/emulation_intros.hpp"
#include "../platform/diagnostics.hpp"

#include <algorithm>
#include <utility>

#ifdef _WIN32
#include <dwmapi.h>
#else
#include <unistd.h>
#endif

namespace {
constexpr uint32_t emulation_intro_max_width = 1920;
constexpr float emulation_intro_lead_in_seconds = 2.0f;
constexpr float emulation_intro_fade_seconds = 0.22f;
constexpr auto emulation_intro_dismiss_after = std::chrono::milliseconds(300);
constexpr auto emulation_intro_post_video_wait = std::chrono::seconds(15);
constexpr auto emulation_intro_running_fallback_wait = std::chrono::milliseconds(1500);
constexpr auto emulation_intro_max_total = std::chrono::seconds(48);

std::filesystem::path executableFolder() {
#ifdef _WIN32
    wchar_t program[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, program, MAX_PATH);
    return len > 0 && len < MAX_PATH ? std::filesystem::path(program).parent_path() : std::filesystem::path{};
#else
    char program[4096]{};
    const ssize_t len = ::readlink("/proc/self/exe", program, sizeof(program) - 1);
    return len > 0 ? std::filesystem::path(std::string(program, static_cast<size_t>(len))).parent_path() : std::filesystem::path{};
#endif
}
} // namespace

std::vector<std::filesystem::path> Launcher::emulationIntroRoots() const {
    if (emulation_intro_roots_) return emulation_intro_roots_();
    std::vector<std::filesystem::path> roots;
    roots.push_back(emulation_intros::userDirectory(userConfigDirectory()));
    if (const auto exe = executableFolder(); !exe.empty()) {
        roots.push_back(exe / L"assets" / L"intros");
#ifndef _WIN32
        roots.push_back(exe / L".." / L"share" / L"launchme" / L"assets" / L"intros");
#endif
    }
    return roots;
}

std::filesystem::path Launcher::findEmulationIntro(const Game& game) const {
    if (!settings_.emulation_launch_intro) return {};
    return emulation_intros::find(game, emulationIntroRoots());
}

void Launcher::enterEmulationIntroTopmost() {
    if (emulation_intro_topmost_) return;
    if (emulation_intro_topmost_hook_) {
        emulation_intro_topmost_ = true;
        emulation_intro_topmost_hook_(true);
        return;
    }
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
    if (!hwnd_) return;
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    emulation_intro_topmost_ = true;
#endif
}

void Launcher::expandEmulationIntroFullscreen() {
    if (emulation_intro_expanded_) return;
    if (emulation_intro_topmost_hook_) {
        emulation_intro_expanded_ = desktop_mode_ || !fullscreen_;
        return;
    }
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
    if (!hwnd_ || (!desktop_mode_ && fullscreen_)) return;
    if (desktop_mode_) rememberDesktopWindow();
    if (IsZoomed(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
    const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    SetWindowLongPtrW(hwnd_, GWL_STYLE, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT& r = monitor.rcMonitor;
    SetWindowPos(hwnd_, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    emulation_intro_expanded_ = true;
    emulation_intro_topmost_ = true;
    renderer_.resize();
#endif
}

void Launcher::leaveEmulationIntroTopmost(bool yield_to_game) {
    if (!emulation_intro_topmost_) return;
    emulation_intro_topmost_ = false;
    const bool was_expanded = std::exchange(emulation_intro_expanded_, false);
    if (emulation_intro_topmost_hook_) {
        emulation_intro_topmost_hook_(false);
        return;
    }
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
    if (!hwnd_) return;
    if (was_expanded) {
        applyWindowMode();
    } else {
        SetWindowPos(hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    // HWND_NOTOPMOST leaves hwnd_ at the very top of non-topmost windows (still covering an emulator
    // that already took foreground behind us). Drop hwnd_ to the bottom so the emulator is revealed.
    if (yield_to_game) {
        SetWindowPos(hwnd_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
#else
    (void)was_expanded;
    (void)yield_to_game;
#endif
}

bool Launcher::startEmulationIntro(const Game& game, const std::filesystem::path& file) {
    if (file.empty()) return false;
    cancelBootVideo();
    stopVideo();
    video_key_.clear();
    stopGameMusic(false);
    audio_.stopMusic();
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu();
    cancelEnterHold(); cancelTabHold();

    if (emulation_intro_player_.active()) emulation_intro_player_.stop();
    renderer_.clearBootVideo();

    const auto lead = emulation_intros::leadInColor(emulation_intros::slugForGame(game));
    emulation_intro_color_ = {lead.r, lead.g, lead.b};
    emulation_intro_active_ = true;
    emulation_intro_lead_in_ = true;
    emulation_intro_video_ended_ = false;
    emulation_intro_emulator_ready_ = false;
    emulation_intro_key_ = gameKey(game);
    emulation_intro_file_ = file;
    emulation_intro_focus_processes_.clear();
    emulation_intro_target_hwnd_ = nullptr;
    emulation_intro_alpha_ = 0.0f;
    emulation_intro_started_ = std::chrono::steady_clock::now();
    emulation_intro_video_ended_at_ = emulation_intro_started_;
    last_input_ = emulation_intro_started_;
    emulation_intro_prev_keys_ = {};
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
    emulation_intro_prev_keys_[0] = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    emulation_intro_prev_keys_[1] = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
    emulation_intro_prev_keys_[2] = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
#endif
    enterEmulationIntroTopmost();
    POINT cursor{};
    if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::onEmulationIntroFocusProcesses(const std::vector<GameProcess>& processes) {
    if (!emulation_intro_active_ || processes.empty()) return;
    emulation_intro_focus_processes_ = processes;
    emulation_intro_emulator_ready_ = true;
}

void Launcher::stopEmulationIntro() {
    const bool was_visible = emulationIntroVisible();
    if (emulation_intro_player_.active()) emulation_intro_player_.stop();
    emulation_intro_active_ = false;
    emulation_intro_lead_in_ = false;
    emulation_intro_video_ended_ = false;
    emulation_intro_emulator_ready_ = false;
    emulation_intro_alpha_ = 0.0f;
    emulation_intro_color_ = {0.0f, 0.0f, 0.0f};
    emulation_intro_key_.clear();
    emulation_intro_file_.clear();
    emulation_intro_focus_processes_.clear();
    emulation_intro_target_hwnd_ = nullptr;
    launch_played_key_.clear();
    leaveEmulationIntroTopmost(false);
    if (!bootVideoVisible()) renderer_.clearBootVideo();
    if (was_visible) {
        POINT cursor{};
        if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::endEmulationIntro(bool focus_game) {
    if (!emulation_intro_active_) return;
    const auto played = std::move(launch_played_key_);
    const auto processes = std::move(emulation_intro_focus_processes_);
    const HWND target_hwnd = std::exchange(emulation_intro_target_hwnd_, nullptr);
    if (emulation_intro_player_.active()) emulation_intro_player_.stop();
    emulation_intro_active_ = false;
    emulation_intro_lead_in_ = false;
    emulation_intro_video_ended_ = false;
    emulation_intro_emulator_ready_ = false;
    emulation_intro_key_.clear();
    emulation_intro_file_.clear();
    emulation_intro_focus_processes_.clear();
    if (!focus_game || emulation_intro_expanded_) {
        emulation_intro_alpha_ = 0.0f;
        if (!bootVideoVisible()) renderer_.clearBootVideo();
    }
    leaveEmulationIntroTopmost(focus_game);
    POINT cursor{};
    if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(LoadCursorW(nullptr, IDC_ARROW));

    if (screen_ == ScreenMode::details) {
        store_jobs_->generation.fetch_add(1);
        details_loading_ = false;
    }
    if (!played.empty()) {
        if (screen_ != ScreenMode::shelves) showCategory(category_);
        focusPlayedGame(played);
    }
    if (focus_game) {
        bool focused = false;
        if (!processes.empty() && quick_resume_.focus(processes)) {
            focused = true;
            cancelGameFocus();
        }
        if (target_hwnd) {
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
            if (IsWindow(target_hwnd) && IsWindowVisible(target_hwnd)) {
                if (IsIconic(target_hwnd)) ShowWindowAsync(target_hwnd, SW_RESTORE);
                SetWindowPos(target_hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                BringWindowToTop(target_hwnd);
                if (!focused && overlay_backend_.focus) {
                    overlay_backend_.focus(target_hwnd);
                    focused = true;
                    cancelGameFocus();
                }
            }
#else
            if (!focused && overlay_backend_.focus) {
                overlay_backend_.focus(target_hwnd);
                focused = true;
                cancelGameFocus();
            }
#endif
        }
    }
    last_input_ = std::chrono::steady_clock::now();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::dismissEmulationIntro(std::chrono::steady_clock::time_point now) {
    if (!emulation_intro_active_) return false;
    if (now - emulation_intro_started_ < emulation_intro_dismiss_after) return false;
    endEmulationIntro(true);
    return true;
}

void Launcher::tickEmulationIntro(std::chrono::steady_clock::time_point now, float dt, bool& needs_paint) {
    if (emulation_intro_active_) {
        if (closing_ || IsIconic(hwnd_)) {
            stopEmulationIntro();
            needs_paint = true;
            return;
        }
        last_input_ = now;
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
        // Skip keys work even when the emulator grabbed Windows keyboard focus underneath our topmost cover.
        constexpr std::array<int, 3> skip_vks{VK_ESCAPE, VK_RETURN, VK_SPACE};
        for (size_t i = 0; i < skip_vks.size(); ++i) {
            const bool down = (GetAsyncKeyState(skip_vks[i]) & 0x8000) != 0;
            const bool pressed = down && !emulation_intro_prev_keys_[i];
            emulation_intro_prev_keys_[i] = down;
            if (pressed && dismissEmulationIntro(now)) {
                needs_paint = true;
                return;
            }
        }
#endif
        if (!pending_launch_) {
            const HWND foreground = overlay_backend_.foreground();
            if (foreground && foreground != hwnd_ && !leftByGame(foreground)) {
                emulation_intro_target_hwnd_ = foreground;
                emulation_intro_emulator_ready_ = true;
            }
        }

        // Phase 1: 3-second smooth fade over the launcher UI to black (dark intros) or light/white
        // (Wii / Wii U) before the console intro video and sound begin.
        if (emulation_intro_lead_in_) {
            const float elapsed = std::chrono::duration<float>(now - emulation_intro_started_).count();
            const float t = std::clamp(elapsed / emulation_intro_lead_in_seconds, 0.0f, 1.0f);
            emulation_intro_alpha_ = t * t * (3.0f - 2.0f * t);
            if (elapsed >= emulation_intro_lead_in_seconds) {
                emulation_intro_lead_in_ = false;
                emulation_intro_alpha_ = 1.0f;
                expandEmulationIntroFullscreen();
                const bool opened = emulation_intro_open_
                    ? emulation_intro_open_(emulation_intro_file_)
                    : emulation_intro_player_.open(emulation_intro_file_, bootVideoVolume(), nullptr, false);
                if (!opened) {
                    endEmulationIntro(true);
                    needs_paint = true;
                    return;
                }
            }
            needs_paint = true;
            return;
        }

        if (!emulation_intro_video_ended_ && emulation_intro_player_.active()) {
            if (emulation_intro_player_.failed() || emulation_intro_player_.ended()) {
                emulation_intro_player_.stop();
                emulation_intro_video_ended_ = true;
                emulation_intro_video_ended_at_ = now;
                emulation_intro_color_ = {0.0f, 0.0f, 0.0f}; // Videos fade out to black; hold black if still waiting.
                renderer_.clearBootVideo();
            } else {
                uint32_t width = 0, height = 0;
                if (emulation_intro_player_.frame(emulation_intro_frame_, width, height, emulation_intro_max_width))
                    renderer_.setBootVideoFrame(emulation_intro_frame_.data(), width, height);
            }
        }

        const auto session = game_sessions_.find(emulation_intro_key_);
        const bool running = session != game_sessions_.end() && session->second.running();
        if (now - emulation_intro_started_ >= emulation_intro_max_total) {
            endEmulationIntro(true);
            needs_paint = true;
            return;
        }
        if (emulation_intro_video_ended_) {
            const bool done_waiting =
                emulation_intro_emulator_ready_ ||
                (running && now - emulation_intro_video_ended_at_ >= emulation_intro_running_fallback_wait) ||
                now - emulation_intro_video_ended_at_ >= emulation_intro_post_video_wait ||
                (!pending_launch_ && session == game_sessions_.end());
            if (done_waiting) {
                endEmulationIntro(true);
                needs_paint = true;
                return;
            }
        }
        needs_paint = true;
        return;
    }

    if (emulation_intro_alpha_ > 0.0f) {
        emulation_intro_alpha_ = std::max(0.0f, emulation_intro_alpha_ - dt / emulation_intro_fade_seconds);
        if (emulation_intro_alpha_ <= 0.001f) {
            emulation_intro_alpha_ = 0.0f;
            if (!bootVideoVisible()) renderer_.clearBootVideo();
        }
        needs_paint = true;
    }
}
