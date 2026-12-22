#include "system_theme.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <SDL3/SDL_video.h>
#endif

namespace system_theme {
bool light() {
#ifdef _WIN32
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
                        RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS && value != 0;
#else
    return SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT;
#endif
}
}
