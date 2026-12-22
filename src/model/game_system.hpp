#pragma once
// The system a game's build is for. A store's own macOS or Linux build comes before its Windows one, which
// needs Wine or Proton here.
enum class GameSystem { windows, gnu_linux, mac };

constexpr GameSystem hostGameSystem() {
#ifdef _WIN32
    return GameSystem::windows;
#elif defined(__APPLE__)
    return GameSystem::mac;
#else
    return GameSystem::gnu_linux;
#endif
}
constexpr const wchar_t* gameSystemName(GameSystem system) {
    return system == GameSystem::mac ? L"macOS" : system == GameSystem::gnu_linux ? L"Linux" : L"Windows";
}
