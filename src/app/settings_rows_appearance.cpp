// Settings rows for the Interface / Appearance category (split from settings_rows.cpp).
#include "launcher.hpp"
#include "layout_options.hpp"
#include "../platform/text_encoding.hpp"
#include <algorithm>
#include <cmath>

using namespace settings_ui;
namespace {
std::wstring percent(float value) { return std::to_wstring(static_cast<int>(std::round(value * 100))) + L"%"; }
}

void Launcher::settingsAppearanceRows() {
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
    const auto pageRow = [&](Page target, const wchar_t* title, std::wstring description, std::wstring value) {
        Row row{Id::page, Control::page, title, std::move(description), std::move(value)};
        row.page = target;
        row.key = std::to_string(static_cast<int>(target));
        add(std::move(row));
    };
    const auto accentRow = [&](Id id, const wchar_t* title, const wchar_t* description, uint32_t current,
                               const auto& colors, const auto& names) {
        Row accent{id, Control::choice, title, description};
        accent.choice = -1;
        for (int i = 0; i < static_cast<int>(colors.size()); ++i) {
            accent.choices.push_back({tr(settings_ui::accentName(names[i], renderer_.light())), colors[i]});
            if (current == colors[i]) accent.choice = i;
        }
        if (accent.choice < 0) {
            wchar_t custom[64]{};
            swprintf_s(custom, L"%ls · #%06X", tr(L"Własny"), current);
            accent.choice = static_cast<int>(accent.choices.size());
            accent.choices.push_back({custom, current});
        }
        accent.value = accent.choices[accent.choice].label;
        // Last: any colour through the HSV editor, starting from the current one.
        accent.choices.push_back({tr(L"Inny…"), current, true});
        add(std::move(accent));
    };
    // The bar and the widgets live in the studio; here keep the settings-top layout and menu look.
    const auto panelRows = [&] {
        if (desktop_mode_) {
            Row menu{Id::menu_dialog, Control::pictures, tr(L"Menu gry"), tr(L"Gdzie pojawiają się opcje gry w trybie TV.")};
            for (size_t i = 0; i < menu_looks.size(); ++i) menu.choices.push_back({tr(menu_looks[i]), 0, false, {}, tr(menu_look_hints[i])});
            menu.choice = menuLook();
            menu.value = menu.choices[static_cast<size_t>(menu.choice)].label;
            add(std::move(menu));
        }
        add({Id::settings_icons_top, Control::toggle, tr(L"Ikony ustawień na górze"),
            tr(L"Kategorie Ustawień jako górny pasek (LB/RB lub Q/E)."), {}, settings_.settings_icons_top});
    };
    // Okno desktopowe's colours: the window's theme, the selected poster's outline and glow.
    const auto desktopRows = [&] {
        choiceRow(Id::desktop_scheme, tr(L"Kolory okna"), tr(L"Ciemne, jasne albo takie jak w systemie."),
                  schemes, static_cast<int>(settings_.desktop_scheme));
        choiceRow(Id::desktop_corners, tr(L"Rogi w oknie"), tr(L"Przyciski, okna, listy i pola. Okładki mają osobne ustawienie."),
                  corner_shapes, settings_.desktop_square ? 1 : 0);
        choiceRow(Id::desktop_theme, tr(L"Motyw okna"), tr(L"Paleta tła, paneli i menu, ciemna i jasna."),
                  desktop_themes, settings_.desktop_theme);
        accentRow(Id::desktop_accent, tr(L"Kolor akcentu"), tr(L"Przyciski, przełączniki, zaznaczenia i paski postępu."),
                  settings_.desktop_accent_rgb, desktop_accents, desktop_accent_names);
        add({Id::desktop_poster_glow, Control::toggle, tr(L"Kolorowy obrys i poświata"),
            tr(L"Obrys w kolorze akcentu i rozmyta poświata okładki."), {},
            settings_.desktop_poster_glow});
        if (settings_.desktop_poster_glow)
            accentRow(Id::accent, tr(L"Kolor akcentu okładek"), tr(L"Automatycznie z okładki albo stały kolor."),
                      settings_.cover_accent_rgb, accents, accent_names);
    };
    // The desktop window's sidebar: what it lists besides the library itself.
    const auto sidebarRows = [&] {
        section(tr(L"Panel boczny"));
        add({Id::sidebar_music, Control::toggle, tr(L"Soundtracki"), tr(L"Odtwarzacz soundtracków z gier."), {}, settings_.desktop_sidebar_music});
        add({Id::sidebar_store, Control::toggle, tr(L"Sklep"), tr(L"Wyszukiwanie gier w sklepach."), {}, settings_.desktop_sidebar_store});
        add({Id::sidebar_platforms, Control::toggle, tr(L"Platformy"), tr(L"Biblioteki sklepów i launcherów: Steam, GOG, Epic i inne."), {}, settings_.desktop_sidebar_platforms});
        if (studiosShown())
            add({Id::sidebar_studios, Control::toggle, tr(L"Wydawcy i developerzy"), tr(L"Loga wydawców i developerów gier z Twojej biblioteki."), {}, settings_.desktop_sidebar_studios});
    };
    if (settings_state_.at(Page::screensaver)) {
        add({Id::screensaver, Control::toggle, tr(L"Wygaszacz ekranu"),
            tr(L"Grafiki gier zapisane na dysku, gdy launcher jest bezczynny."), {}, settings_.screensaver});
        choiceRow(Id::screensaver_style, tr(L"Styl"),
                  tr(L"Visualizer działa tylko z pobraną muzyką z gier."),
                  screensaver_styles, static_cast<int>(settings_.screensaver_style));
        Row delay{Id::screensaver_minutes, Control::choice, tr(L"Po czasie"), tr(L"Bez klawiatury, myszy i kontrolera.")};
        for (const int minutes : screensaver::minute_choices) {
            delay.choices.push_back({std::to_wstring(minutes) + tr(L" min")});
            if (minutes == screensaver::normalizedMinutes(settings_.screensaver_minutes))
                delay.choice = static_cast<int>(delay.choices.size()) - 1;
        }
        delay.value = delay.choices[delay.choice].label;
        add(std::move(delay));
        add({Id::screensaver_start, Control::action, tr(L"Uruchom teraz"), tr(L"Podgląd, także gdy wygaszacz jest wyłączony."), tr(L"Uruchom")});
        return;
    }
    if (settings_state_.at(Page::interface_keys)) {
        panelRows();
        add({Id::qe_categories, Control::toggle, tr(L"Q / E zamiast PgUp / PgDn"),
            tr(L"Przełączanie zakładek przez Q/E (wyłącza szybkie pisanie w bibliotece)."),
            {}, settings_.qe_categories});
        return;
    }
    if (settings_state_.at(Page::interface_details)) {
        choiceRow(Id::details_mode, tr(L"Szczegóły gry"), L"", std::array{trKey(L"Cała strona"), trKey(L"W oknie")}, settings_.details_window ? 1 : 0);
        settings_rows_.back().control = Control::pictures;
        add({Id::details_media, Control::toggle, tr(L"Zrzuty ekranu i podobne gry w szczegółach"),
            L"",
            {}, settings_.details_media});
        return;
    }
    // The studio and a few switches; everything else about the look is in the studio.
    if (desktop_mode_) {
        section(tr(L"Okno desktopowe"));
        {
            Row style{Id::desktop_glass, Control::layout, tr(L"Styl okna"),
                      tr(L"Klasyczne płaskie panele albo efekt rozmytego szkła i poświat.")};
            style.choice = settings_.desktop_glass ? 0 : 1;
            style.value = tr(desktop_glass_styles[style.choice]);
            add(std::move(style));
        }
        add({Id::desktop_platform_badges, Control::toggle, tr(L"Ikona platformy na okładkach"),
            tr(L"Znak sklepu lub konsoli w rogu każdej okładki."), {}, settings_.desktop_platform_badges});
        add({Id::desktop_gray_uninstalled, Control::toggle, tr(L"Niezainstalowane w czerni i bieli"),
            tr(L"Gry spoza dysku bez kolorów — zainstalowane wyróżniają się od razu."), {}, settings_.desktop_gray_uninstalled});
        desktopRows();
        sidebarRows();
    }
    section(tr(L"Tryb TV"));
    {
        const int cur_layout = std::clamp(static_cast<int>(settings_.home_layout), 0, home_layout_count - 1);
        const std::wstring cur_name = tr(home_layouts[static_cast<size_t>(cur_layout)]);
        Row studio{Id::theme_studio, Control::action,
                   tr(L"Wygląd trybu TV"),
                   desktop_mode_ ? tr(L"Układ, tapeta, kafle, kolory i czcionki z podglądem na żywo w trybie TV.")
                                 : tr(L"Układ, tapeta, kafle, kolory i czcionki z podglądem na żywo."),
                   desktop_mode_ ? tr(L"Otwórz w trybie TV") : tr(L"Otwórz")};
        studio.choice = cur_layout;
        studio.badge = cur_name;
        studio.featured = Featured::studio;
        add(std::move(studio));
    }
    add({Id::launch_tv_mode, Control::toggle, tr(L"Uruchamiaj w trybie TV"),
        L"",
        {}, settings_.launch_tv_mode});
    add({Id::windowed, Control::toggle, tr(L"Tryb TV w oknie"), tr(L"Okno zamiast pełnego ekranu (także F11)."), {}, settings_.windowed});
    add({Id::handheld_mode, Control::toggle, tr(L"Tryb handhelda"),
        tr(L"Wszystko większe o 25%, pasek i widżety w jednym panelu, Glance tylko pod przyciskiem."),
        {}, settings_.handheld_mode});
    section(tr(L"Dostępność"));
    choiceRow(Id::tv_text, tr(L"Wielkość tekstu"), tr(L"Tryb TV"), tv_text_sizes, settings_.tv_text);
    add({Id::less_motion, Control::toggle, tr(L"Mniej ruchu"), {}, {}, settings_.less_motion != 0});
    {
        // Off, or on with the symbols of a pad family (automatically: the last used pad's).
        Row hints{Id::input_hints, Control::choice, tr(L"Podpowiedzi przycisków"),
            L""};
        hints.choices.push_back({tr(L"Wyłączone")});
        for (const auto* style : hint_glyph_styles) hints.choices.push_back({tr(style)});
        hints.choice = settings_.input_hints ? 1 + std::clamp(static_cast<int>(settings_.hint_glyphs), 0, static_cast<int>(hint_glyph_styles.size()) - 1) : 0;
        hints.value = hints.choices[hints.choice].label;
        add(std::move(hints));
    }
    section(tr(L"Ekrany i nawigacja"));
    pageRow(Page::interface_keys, tr(L"Nawigacja i skróty"), {}, {});
    pageRow(Page::interface_details, tr(L"Szczegóły gry"), {}, settings_.details_window ? tr(L"W oknie") : tr(L"Cała strona"));
    pageRow(Page::screensaver, tr(L"Wygaszacz ekranu"), tr(L"Grafiki gier podczas bezczynności: styl, czas i podgląd."),
            settings_.screensaver ? tr(L"Po ") + std::to_wstring(screensaver::normalizedMinutes(settings_.screensaver_minutes)) + tr(L" min") :
                                    std::wstring(tr(L"Wyłączony")));
}
