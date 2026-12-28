#pragma once
// True exclusive fullscreen: the game owns the display and no window of ours (Guide, the frame counter) can be seen over
// it. Here is how it is told from the fullscreen that works, a flip-model or "fullscreen optimized" game, and the one
// setting of Windows that forces it on a program: "Disable fullscreen optimizations" (Properties -> Compatibility), the
// token DISABLEDXMAXIMIZEDWINDOWEDMODE among others in the program's value under AppCompatFlags\Layers. Launchme takes
// that token out only when the player says so, and can put the value back as it was. Pure but for windowsLayers().
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace fullscreen_compat {

// ---- Which fullscreen it is --------------------------------------------------------------------------------
// The frame trace (PresentMon) of the game in front. absent: not to be had (Windows refuses it); waiting: it has not seen a
// frame yet; read: `legacy` and `other` say how the last frames got to the screen.
enum class Trace { absent, waiting, read };
struct Look {
    bool shell = false;        // SHQueryUserNotificationState says QUNS_RUNNING_D3D_FULL_SCREEN.
    Trace trace = Trace::absent;
    int legacy = 0, other = 0; // Frames shown through Hardware_Legacy_* (true exclusive), and any other way.
};
enum class Answer { unknown, no, yes };
// One look. Windows alone also says so of games it only treats as fullscreen, so the frames have the last word.
Answer judge(const Look& look);

// Looks four times a second: the answer that has held for a second. A change of what the shell says starts it again.
class Watch {
public:
    static constexpr uint64_t steady_ms = 1000, trace_ms = 10000;
    void look(const Look& look, uint64_t now);
    Answer answer() const { return answer_; }
    // The shell says fullscreen and nothing is settled: worth tracing the game's frames for a moment.
    bool wantsTrace(bool shell, uint64_t now) const;
    void clear() { *this = {}; }
private:
    Answer answer_ = Answer::unknown, held_ = Answer::unknown;
    uint64_t since_ = 0, edge_ = 0;
    bool seen_ = false, shell_ = false, settled_ = false;
};

// Opening Guide takes the display from an exclusive game, and Windows then changes its mode: that change, and only that
// one, is no reason to close Guide.
inline bool ownDisplayChange(uint64_t opened_at, uint64_t now, bool exclusive) {
    return now >= opened_at && now - opened_at <= (exclusive ? 6000u : 2000u);
}

// ---- Windows' compatibility setting ------------------------------------------------------------------------
inline constexpr wchar_t layers_key[] = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers";
inline constexpr std::wstring_view token = L"DISABLEDXMAXIMIZEDWINDOWEDMODE";
bool optimizationsOff(std::wstring_view value); // The value holds the token.
// The value without the token, the others as they are and in their order; empty: nothing is left to keep.
std::wstring withoutToken(std::wstring_view value);
std::wstring withToken(std::wstring_view value);

// The values under layers_key, by the program's full path. Tests put their own here.
struct Layers {
    std::function<std::optional<std::wstring>(const std::wstring& program)> read;
    std::function<bool(const std::wstring& program, const std::optional<std::wstring>& value)> write; // nullopt: deleted.
};
Layers windowsLayers(); // Empty functions on other systems.

// The program has the token: there is something to repair.
bool repairable(const Layers& layers, const std::wstring& program);
// Takes the token out. The value as it was, to be remembered; nullopt: nothing was changed.
std::optional<std::wstring> repair(const Layers& layers, const std::wstring& program);
// Puts it back as it was; a value something else has changed since keeps that and only gets the token again.
bool restore(const Layers& layers, const std::wstring& program, const std::wstring& previous);

} // namespace fullscreen_compat
