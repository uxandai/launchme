#pragma once
// What a game, an emulator or a launcher can be picked as on this system, for the file pickers: Windows
// programs everywhere (Wine and Proton run them), and the system's own ones, which a file name alone does
// not always tell (an application folder on macOS, an executable without an extension).
#include "../library/mac_build.hpp"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>

namespace program_files {
// Lower case, with the dot.
inline std::vector<std::wstring> extensions() {
#ifdef _WIN32
    return {L".exe", L".lnk", L".bat", L".cmd", L".url"};
#elif defined(__APPLE__)
    return {L".app", L".command", L".sh", L".exe", L".bat"};
#else
    return {L".sh", L".x86_64", L".x86", L".appimage", L".desktop", L".exe", L".bat", L".lnk"};
#endif
}
inline std::wstring extensionOf(const std::filesystem::path& file) {
    auto extension = file.extension().wstring();
    for (auto& ch : extension) ch = static_cast<wchar_t>(std::towlower(ch));
    return extension;
}
// The system's own program its name does not tell; false on Windows, where the extension says it all.
inline bool unnamed(const std::filesystem::path& file) {
#ifdef _WIN32
    (void)file;
    return false;
#else
    std::error_code ec;
    if (mac_build::application(file)) return true;
    const auto status = std::filesystem::status(file, ec);
    return !ec && std::filesystem::is_regular_file(status) && file.extension().empty() &&
        (status.permissions() & std::filesystem::perms::owner_exec) != std::filesystem::perms::none;
#endif
}
// A program, a script or a shortcut rather than a disc image or a ROM.
inline bool program(const std::filesystem::path& file) {
    const auto known = extensions();
    const auto extension = extensionOf(file);
    // A file named .app is a Nintendo title's; the application is a folder.
    return (extension != L".app" && std::find(known.begin(), known.end(), extension) != known.end()) || unnamed(file);
}
} // namespace program_files
