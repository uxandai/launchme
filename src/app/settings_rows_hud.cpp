// Settings → Tryb gry → Licznik wydajności: how much of it stands over a game and how it looks, under a
// preview of it (settings_hero.cpp). The detailed rows are the custom level's alone (platform/hud_look.hpp).
#include "launcher.hpp"
#include "../platform/etw_access.hpp"
#include "../platform/hud_look.hpp"

#include <algorithm>

using namespace settings_ui;
static_assert(hud_text_colors.front() == AppSettings::hud_white && hud_levels.size() == hud_level_names.size() && hud_corners.size() == hud_corner_names.size() &&
              hud_fonts.size() == hud_font_names.size());

void Launcher::hudSettingsRows() {
    std::wstring next_section;
    const auto section = [&](const wchar_t* title) { next_section = title; };
    const auto add = [&](Row row) {
        if (!next_section.empty()) { row.section = std::move(next_section); next_section.clear(); }
        settings_rows_.push_back(std::move(row));
    };
    const auto choiceRow = [&](Id id, const wchar_t* title, const wchar_t* description, const auto& names, int current) {
        Row row{id, Control::choice, title, description};
        for (const auto* name : names) row.choices.push_back({tr(name)});
        row.choice = std::clamp(current, 0, static_cast<int>(row.choices.size()) - 1);
        row.value = row.choices[row.choice].label;
        add(std::move(row));
    };
    choiceRow(Id::hud_level, tr(L"Co pokazuje"),
#ifdef _WIN32
              settings_.guide_overlay ? tr(L"Od samych FPS po pełny zestaw z wykresem, pamięcią i obciążeniem.") : tr(L"Pokaże się, gdy włączysz też „Nakładka w grze”."),
#else
              tr(L"Od samych FPS po pełny zestaw. Działa od następnego uruchomienia gry."),
#endif
              hud_levels, static_cast<int>(settings_.hud_level));
    {
        Row colour{Id::hud_text_color, Control::choice, tr(L"Kolor tekstu"), tr(L"Kolor liczb i etykiet licznika.")};
        colour.choice = -1;
        for (size_t i = 0; i < hud_text_colors.size(); ++i) {
            colour.choices.push_back({tr(hud_text_color_names[i]), hud_text_colors[i]});
            if (settings_.hud_text_rgb == hud_text_colors[i]) colour.choice = static_cast<int>(i);
        }
        if (colour.choice < 0) { // Written into the file by hand.
            colour.choice = static_cast<int>(colour.choices.size());
            colour.choices.push_back({tr(L"Własny"), settings_.hud_text_rgb});
        }
        colour.value = colour.choices[static_cast<size_t>(colour.choice)].label;
        add(std::move(colour));
    }
#ifdef _WIN32 // Elsewhere the counter is another program's, with a font of its own.
    choiceRow(Id::hud_font, tr(L"Czcionka licznika"), tr(L"Consolas i Bahnschrift mają cyfry równej szerokości."), hud_fonts, settings_.hud_font);
#endif
    add({Id::hud_background, Control::slider, tr(L"Tło licznika"), tr(L"Przy 0% zostają same liczby."),
         std::to_wstring(settings_.hud_background) + L"%", false, settings_.hud_background / 100.0f});
    choiceRow(Id::hud_corner, tr(L"Miejsce na ekranie"), tr(L"Róg ekranu gry, w którym stoi licznik."), hud_corners, static_cast<int>(settings_.hud_corner));
    const int percent = std::clamp(settings_.hud_size, 50, 150);
    add({Id::hud_size, Control::slider, tr(L"Rozmiar wskaźników"), tr(L"Skala wskaźników na ekranie gry (50–150%)."),
         std::to_wstring(percent) + L"%", false, hudSizeLevel(percent)});
    if (hud::measured(settings_)) {
        // The trace needs the user in "Performance Log Users" once; the launcher itself stays unelevated.
        switch (etw_access::state()) {
        case etw_access::State::missing:
            add({Id::fps_access, Control::action, tr(L"Uprawnienia pomiaru FPS"),
                tr(L"Dodaje konto do grupy dzienników wydajności (jednorazowo, UAC)."),
                tr(L"Nadaj")});
            break;
        case etw_access::State::pending_sign_in:
            add({Id::fps_access, Control::action, tr(L"Uprawnienia pomiaru FPS"),
                tr(L"Nadane. Wyloguj się z Windows i zaloguj ponownie, aby pomiar zadziałał."), L""});
            break;
        default: break;
        }
    }
#ifdef _WIN32
    static constexpr std::array<const wchar_t*, 2> sources{trKey(L"Automatycznie (Afterburner, gdy działa)"), trKey(L"Tylko czujniki Windows")};
    choiceRow(Id::cpu_temp_source, tr(L"Źródło temperatury CPU"),
              tr(L"Czujniki Windows lub odczyt z MSI Afterburner (bez wstrzykiwania)."),
              sources, settings_.cpu_temp_source);
#endif
    if (settings_.hud_level != AppSettings::HudLevel::custom) return;

    static constexpr std::array<const wchar_t*, 3> fps{trKey(L"Wyłączony"), trKey(L"Średnie FPS"), trKey(L"FPS i 1% low")};
    section(tr(L"Licznik FPS"));
    choiceRow(Id::game_fps, tr(L"Licznik FPS gry"),
#if defined(_WIN32)
              tr(L"Pomiar PresentMon / ETW (wymaga uprawnień wydajności)."),
#elif defined(__APPLE__)
              tr(L"Od następnego uruchomienia gry z Launchme."),
#else
              tr(L"Mierzy MangoHud, od następnego uruchomienia gry z Launchme. Gier włączanych przez klienta sklepu nie widzi."),
#endif
              fps, !settings_.game_fps ? 0 : settings_.game_fps_low ? 2 : 1);
    if (settings_.game_fps) {
        add({Id::fps_frametime, Control::toggle, tr(L"Czas klatki (ms)"),
            tr(L"Średni czas klatki w ms w kaflu FPS i na ekranie gry."),
            {}, settings_.fps_frametime});
        if (settings_.fps_frametime)
            add({Id::fps_frametime_spike, Control::toggle, tr(L"Skoki czasu klatki (max ms)"),
                tr(L"Najwolniejsza klatka z ostatniej sekundy (wykrywa mikroprzycięcia)."),
                {}, settings_.fps_frametime_spike});
        add({Id::fps_graph, Control::toggle, tr(L"Wykres czasu klatek"),
            tr(L"Wykres ostatnich 6 sekund w kaflu FPS i nakładce."), {}, settings_.fps_graph});
    }
    // What the widget over the game shows. Each switch only shows or hides a line: measuring starts when a line needs it.
    section(tr(L"Wskaźniki na ekranie gry"));
    add({Id::hud_enabled, Control::toggle, tr(L"Wskaźniki w grze"),
#ifdef _WIN32
        tr(L"Wyświetla wybrane parametry na ekranie gry."), {}, settings_.hud_enabled});
#else
        tr(L"Wyświetla wybrane parametry na ekranie gry, od jej następnego uruchomienia."), {}, settings_.hud_enabled});
#endif
#if defined(_WIN32)
    constexpr auto cpu_title = trKey(L"Temperatura CPU"), cpu_text = trKey(L"Z czujników Windows lub MSI Afterburner.");
    constexpr auto gpu_title = trKey(L"Temperatura GPU"), gpu_text = trKey(L"Odczyt ze sterownika karty graficznej (WDDM).");
#elif defined(__APPLE__) // Metal's HUD has no thermometer.
    constexpr auto cpu_title = trKey(L"Obciążenie cieplne"), cpu_text = trKey(L"Czy Mac zwalnia z powodu temperatury.");
    constexpr auto gpu_title = trKey(L"Czas GPU"), gpu_text = trKey(L"Ile karta graficzna liczy jedną klatkę.");
#else
    constexpr auto cpu_title = trKey(L"Temperatura CPU"), cpu_text = trKey(L"Temperatura i obciążenie procesora.");
    constexpr auto gpu_title = trKey(L"Temperatura GPU"), gpu_text = trKey(L"Temperatura i obciążenie karty graficznej.");
#endif
    struct Pin { const char* id; const wchar_t* title; const wchar_t* description; };
    const Pin pins[] = {
        {"fps", trKey(L"FPS"), trKey(L"Klatki na sekundę (wymaga włączonego pomiaru powyżej).")},
        {"cpu", cpu_title, cpu_text},
        {"gpu", gpu_title, gpu_text},
        {"ram", trKey(L"Pamięć RAM"), trKey(L"Zajęta i całkowita pamięć RAM.")},
        {"vram", trKey(L"Pamięć karty (VRAM)"), trKey(L"Zajęta i całkowita pamięć karty graficznej.")},
    };
    for (const auto& pin : pins) {
        if (std::string_view(pin.id) == "fps" && !settings_.game_fps) continue;
        Row row{Id::hud_pin, Control::toggle, tr(pin.title), tr(pin.description)};
        row.key = pin.id;
        row.checked = std::find(settings_.hud_pins.begin(), settings_.hud_pins.end(), pin.id) != settings_.hud_pins.end();
        add(std::move(row));
#ifndef __APPLE__
        if (const std::string_view id = pin.id; id == "cpu" || id == "gpu") {
            const bool cpu = id == "cpu";
            Row load{Id::hud_load, Control::toggle, cpu ? tr(L"Użycie CPU (%)") : tr(L"Użycie GPU (%)"),
#ifdef __linux__
                     tr(L"MangoHud pokazuje temperaturę tylko z obciążeniem. Wyłączenie ukrywa oba odczyty."), {},
#else
                     cpu ? tr(L"Obciążenie całego procesora, obok temperatury albo samo.") : tr(L"Obciążenie karty graficznej, obok temperatury albo samo."), {},
#endif
                     cpu ? settings_.hud_cpu_load : settings_.hud_gpu_load};
            load.key = pin.id;
            add(std::move(load));
        }
#endif
    }
    choiceRow(Id::hud_layout, tr(L"Układ wskaźników"),
              tr(L"Lista albo pasek w rogu, albo pasek na całą szerokość ekranu."),
              hud_layouts, settings_.hud_layout);
    add({Id::hud_label_colors, Control::toggle, tr(L"Kolorowe etykiety"),
        tr(L"Osobne kolory etykiet FPS, CPU, GPU, RAM i VRAM."), {}, settings_.hud_label_colors});
}
