// Runs the interface tests (tests/launcher_ui_tests.cpp and tests/*_ui_cases.hpp) on Linux and macOS, by hand in a
// session with a screen:
//
//   LAUNCHME_UI_CAPTURE_DIR=<folder> launcher_screens [case...]
//
// Without a name every case runs. With LAUNCHME_UI_CAPTURE_DIR each writes what its screens look like as PNGs.
// The settings are a temporary folder's; Steam's own folder is never read.
#include "launcher_ui_test.hpp"
#include "ui_case_table.hpp"
#include <cstdio>
#include "../src/platform/unicode_text.hpp"

int main(int argc, char** argv) {
    unicode_text::useUnicodeCase();
    // The checks compare Polish labels. LAUNCHME_UI_ENGLISH=1 and LAUNCHME_UI_LANGUAGE=en|pt|es|de|fr are for
    // pictures only: many checks then fail.
    const char* const pictures = std::getenv("LAUNCHME_UI_ENGLISH");
    i18n::setLanguage(pictures && *pictures == '1' ? i18n::Language::en : i18n::Language::pl);
    if (const char* const named = std::getenv("LAUNCHME_UI_LANGUAGE"))
        for (const auto& [code, language] : {std::pair{"en", i18n::Language::en}, {"pt", i18n::Language::pt_br}, {"es", i18n::Language::es},
                                             {"de", i18n::Language::de}, {"fr", i18n::Language::fr}})
            if (std::string_view(named) == code) i18n::setLanguage(language);
    const auto root = std::filesystem::temp_directory_path() / ("launchme-screens-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(root / "steam");
    SetEnvironmentVariableW(L"LAUNCHME_CONFIG_DIR", root.wstring().c_str());
    SetEnvironmentVariableW(L"STEAM_DIR", (root / "steam").wstring().c_str());
    WNDCLASSW type{};
    type.lpfnWndProc = DefWindowProcW;
    type.lpszClassName = L"LaunchmeUiRegression";
    RegisterClassW(&type);
    // LAUNCHME_UI_SIZE=2100x900: another screen, for pictures only (the checks expect 1600 × 900).
    int width = 1600, height = 900;
    if (const char* const size = std::getenv("LAUNCHME_UI_SIZE"); size && std::sscanf(size, "%dx%d", &width, &height) != 2) { width = 1600; height = 900; }
    const auto window = CreateWindowW(type.lpszClassName, L"Test", WS_POPUP, 0, 0, width, height, nullptr, nullptr, type.hInstance, nullptr);
    if (!window) { std::cerr << "No window: launcher_screens needs a session with a screen\n"; return 99; }
    int failures = 0;
    for (const auto& item : cases) {
        if (argc > 1 && std::none_of(argv + 1, argv + argc, [&](const char* name) { return item.name == name; })) continue;
        if (argc == 1 && item.name == live_stores) continue; // Uses the network.
        const int code = item.run(window);
        std::cout << item.name << ": " << (code ? "failed at checkpoint " + std::to_string(code) : std::string("passed")) << std::endl;
        failures += code != 0;
    }
    DestroyWindow(window);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    return failures;
}
