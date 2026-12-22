#pragma once
// Whether the system's programs are light (Windows: "Domyślny tryb aplikacji"; macOS and Linux: SDL's answer).
// A change arrives as WM_SETTINGCHANGE (main.cpp).
namespace system_theme {
bool light();
}
