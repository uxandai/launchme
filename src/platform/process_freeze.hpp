#pragma once
#include "../model/frozen_games.hpp"

#include <filesystem>
#include <optional>
#include <vector>

// Experimental quick resume. A game is suspended in RAM (every thread of its
// processes via NtSuspendProcess, as in Resource Monitor) and resumed later.
// Nothing is dumped: Windows may page an idle game out under memory pressure.
// Linux: SIGSTOP/SIGCONT/SIGKILL on the processes and, when suspending, every process
// below them; identity is the PID with its start time (/proc/<pid>/stat). macOS: the same, by sysctl.
namespace process_freeze {
enum class Result { ok, denied, gone };
// All or nothing. On success `processes` keeps only the ones actually suspended;
// a denied process (elevated, protected, anti-cheat) rolls the others back.
Result suspend(std::vector<GameProcess>& processes);
// Best effort: exited or reused PIDs are skipped. `gone` = nothing left to resume.
// Resuming a thread that is not suspended is a no-op, so a retry is safe.
Result resume(const std::vector<GameProcess>& processes);
// Ends the exact processes, suspended or not (like quitting on a console).
// `denied` if any of them refused; `gone` if all had already exited.
Result terminate(const std::vector<GameProcess>& processes);
// RAM now (Windows working set, Linux PSS or RSS), and asking Windows to move it to the page file.
// For suspended ones: a running game would only read it all back.
uint64_t memory(const std::vector<GameProcess>& processes);
bool trim(const std::vector<GameProcess>& processes);
// Windows calls a window that is still for five seconds "not responding" and puts a pale stand-in in its place, which
// also takes the foreground. While a game is held on purpose that time is made long, for this session of Windows only;
// false gives back the player's own, also when a launcher that did not end well left it long.
void expectStill(bool still);
// Conservative: a process that cannot be inspected counts as alive.
bool alive(const std::vector<GameProcess>& processes);
// Restores and activates the largest visible top-level window of the processes. Linux: X11 and XWayland windows only.
bool focus(const std::vector<GameProcess>& processes);
// Brings a window to the foreground even when this process is not in front (Windows; false elsewhere).
bool bringForward(void* window); // An HWND.
// Tells a freshly resumed game's visible top-level windows that devices changed (Windows; no-op elsewhere).
void notifyDevicesChanged(const std::vector<GameProcess>& processes);

// Missing file = empty list; unreadable/invalid file = nullopt, never an empty journal.
std::optional<std::vector<FrozenGame>> load(const std::filesystem::path& file);
// An empty list removes the file.
bool save(const std::filesystem::path& file, const std::vector<FrozenGame>& games);
}
