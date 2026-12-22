#include "gpu_profiles.hpp"

#include "text_encoding.hpp"

#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#elif !defined(__APPLE__)
#include "../library/xdg_paths.hpp"
#endif

namespace gpu_profiles {
namespace {
std::wstring quoted(std::wstring_view text, std::wstring_view apostrophe) { // In single quotes, for either shell.
    std::wstring out = L"'";
    for (const wchar_t c : text) if (c == L'\'') out += apostrophe; else out += c;
    return out + L"'";
}
std::wstring shell(const std::filesystem::path& program) { return quoted(program.wstring(), L"'\\''"); }
}

Tool find() {
#ifdef _WIN32
    wchar_t path[MAX_PATH]{};
    DWORD size = sizeof(path);
    std::error_code ec;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\MSI\\Afterburner", L"InstallPath", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, path, &size) == ERROR_SUCCESS &&
        std::filesystem::is_regular_file(path, ec)) return {Kind::afterburner, path};
    if (const DWORD length = GetEnvironmentVariableW(L"ProgramFiles(x86)", path, MAX_PATH); length && length < MAX_PATH) {
        const auto usual = std::filesystem::path(path) / L"MSI Afterburner" / L"MSIAfterburner.exe";
        if (std::filesystem::is_regular_file(usual, ec)) return {Kind::afterburner, usual};
    }
#elif !defined(__APPLE__)
    if (auto lact = xdg_paths::findProgram({L"lact"}); !lact.empty()) return {Kind::lact, std::move(lact)};
#endif
    return {};
}

const wchar_t* toolName(Kind kind) { return kind == Kind::afterburner ? L"MSI Afterburner" : kind == Kind::lact ? L"LACT" : L""; }

std::wstring listCommand(const Tool& tool) { return tool.kind == Kind::lact ? shell(tool.program) + L" cli profile list" : std::wstring{}; }
std::wstring currentCommand(const Tool& tool) { return tool.kind == Kind::lact ? shell(tool.program) + L" cli profile get" : std::wstring{}; }

std::wstring applyCommand(const Tool& tool, std::string_view profile) {
    if (tool.kind == Kind::afterburner) {
        const auto known = fixedList(tool.kind);
        if (std::find(known.begin(), known.end(), profile) == known.end()) return {};
        return L"Start-Process -FilePath " + quoted(tool.program.wstring(), L"''") + L" -ArgumentList '-Profile" + text_encoding::wide(profile) + L"'";
    }
    // A name that would be read as an option is not passed on.
    if (tool.kind != Kind::lact || profile.empty() || profile.front() == '-' || profile.find_first_of("\r\n") != std::string_view::npos) return {};
    return shell(tool.program) + L" cli profile set " + quoted(text_encoding::wide(profile), L"'\\''");
}

std::vector<std::string> parseList(std::string_view output) {
    std::vector<std::string> names;
    while (!output.empty()) {
        const auto end = output.find('\n');
        auto line = output.substr(0, end);
        output = end == std::string_view::npos ? std::string_view{} : output.substr(end + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
        if (!line.empty() && std::find(names.begin(), names.end(), line) == names.end()) names.emplace_back(line);
    }
    return names;
}

std::vector<std::string> fixedList(Kind kind) {
    return kind == Kind::afterburner ? std::vector<std::string>{"1", "2", "3", "4", "5"} : std::vector<std::string>{};
}
} // namespace gpu_profiles
