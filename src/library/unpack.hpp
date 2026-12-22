#pragma once
// Unpacks what a game is delivered in: archives, macOS disk images and installer packages, and GOG's Linux
// installers. Everything lands in a folder the caller made; nothing is ever written outside it. Worker
// threads only; nothing here runs a program that came with the download.
#include <filesystem>
#include <functional>
#include <string_view>

namespace unpack {
using Cancel = std::function<bool()>;

// Any archive this system can read (.zip, .tar.*, .7z, .rar where a tool for it is there, .dmg on macOS).
bool archive(const std::filesystem::path& file, const std::filesystem::path& folder, const Cancel& cancel);
// The entries of a ZIP file below `prefix` ("data/noarch/"; empty: all), without it. The archive may follow
// a program. Programs stay executable and links stay links, but none may lead out of the folder.
bool zip(const std::filesystem::path& file, std::string_view prefix, const std::filesystem::path& folder, const Cancel& cancel);
// macOS: the applications inside an installer package, each as <Name>.app in `folder`, without running the
// installer (no administrator password, nothing in /Applications).
bool package(const std::filesystem::path& file, const std::filesystem::path& folder, const Cancel& cancel);
// The same on an already expanded package: `name` names an application packed without its .app folder.
bool applications(const std::filesystem::path& expanded, const std::filesystem::path& folder, const std::filesystem::path& name);
#ifndef _WIN32
// Archives made on Windows carry no permissions: a program or script becomes executable. The first looks at
// one file, the second at everything below a folder.
void markProgram(const std::filesystem::path& file);
void markPrograms(const std::filesystem::path& folder);
#endif
// Moves everything in `from` into `into` (same disk): files with the same name are replaced, others stay.
bool merge(const std::filesystem::path& from, const std::filesystem::path& into);
}
