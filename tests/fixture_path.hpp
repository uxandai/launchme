#pragma once
#include <algorithm>
#include <string>

// A fixture's Windows path as this system writes one: K:\Emulation\roms stays on Windows and is /K/Emulation/roms
// elsewhere, where a backslash is an ordinary character of a name.
inline std::wstring fixturePath(std::wstring path) {
#ifndef _WIN32
    std::replace(path.begin(), path.end(), L'\\', L'/');
    for (size_t at = 1; (at = path.find(L":/", at)) != std::wstring::npos; ++at) { path.erase(at, 1); path.insert(at - 1, L"/"); } // Also inside quotes.
#endif
    return path;
}
// The same for paths inside a JSON fixture: "C:\\\\Games\\\\x.exe" as its escaped text.
inline std::string fixtureJson(std::string text) {
#ifndef _WIN32
    for (size_t at = 0; (at = text.find(":\\\\", at)) != std::string::npos; ++at)
        if (at) { const char drive = text[at - 1]; text.replace(at - 1, 4, {'/', drive, '/'}); }
    for (size_t at = 0; (at = text.find("\\\\", at)) != std::string::npos; ++at) text.replace(at, 2, "/");
#endif
    return text;
}
