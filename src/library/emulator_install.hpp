#pragma once
// Emulators downloaded from their own projects (Emulacja → Konfiguracja): which file of a project's newest
// release this computer needs, and its installation into <folder>/<id> with the recomps' installer
// (checksum, unpacking, an update that puts the old files back when it fails). Worker threads only.
#include "emulators.hpp"
#include "recomp_install.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace emulator_install {
using System = recomp::System;
struct Source {
    std::wstring_view id;     // emulators::Info::id.
    std::string_view repo;    // GitHub "owner/name"; empty: `resolve` knows the project's own address.
    std::string_view windows, gnu, mac; // The release file's pattern; empty: none for that system.
    std::string_view repo_gnu = {}, repo_mac = {}; // Releases kept in repositories of their own.
    std::wstring_view page = {}; // The project's page.
};
std::span<const Source> sources();
const Source* find(std::wstring_view id);
bool available(std::wstring_view id, System system);

// The newest release's file for `system`; nullopt: no answer, or it has none.
std::optional<recomp::App> resolve(std::wstring_view id, System system, const std::function<HttpResponse(const std::wstring&)>& fetch);
// Tests: the release's file a pattern means: the shortest matching name ("xemu-*-windows-x86_64.zip", not its -dbg- one).
std::string pick(std::string_view pattern, const std::vector<std::string>& names);

// The emulator inside a folder it was installed into; empty: none.
std::filesystem::path programIn(const std::filesystem::path& folder, const emulators::Info& info, System system);

// RetroArch's cores, each a small archive of its own from RetroArch's own server, into `cores`.
std::wstring coreUrl(std::wstring_view core, System system, bool arm);
bool installCore(std::wstring_view core, const std::filesystem::path& cores, System system, bool arm, const std::filesystem::path& temporary, const recomp::Services& services);
std::filesystem::path retroArchCores(const std::filesystem::path& program, const std::filesystem::path& home, System system);
std::filesystem::path retroArchSystem(const std::filesystem::path& program, const std::filesystem::path& home, System system);

struct Request {
    std::wstring id;
    System system = System::windows;
    std::filesystem::path root, config; // <base>/emulators; <config>/emulators (downloads).
    std::optional<recomp::Installed> previous;
};
recomp::Outcome install(const Request& request, const recomp::Services& services);
}
