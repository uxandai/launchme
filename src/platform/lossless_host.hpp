#pragma once
// The process Lossless Scaling's library runs in: launchme.exe --lossless-host, started and ended by the launcher. It
// finds the player's own copy by itself and takes no path; one line per request on its input ("apply …", "scale <window>
// …", "stop"), one per answer on its output ("ready", "failed <why>", "state …"). It ends with its input, and with the
// launcher in any case (a kill-on-close job). Windows only: elsewhere it never starts.
#include "lossless_engine.hpp"

namespace lossless_scaling {
inline constexpr const wchar_t* host_argument = L"--lossless-host";
int runHost();   // Inside that process, before anything of the launcher is there.
Engine engine(); // The launcher's side of it.
std::string libraryVersion(const std::filesystem::path& program); // Lossless.dll's beside the program: "3.3.0.0".
}
