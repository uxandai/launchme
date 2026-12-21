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
            accent.choices.push_back({tr(names[i]), colors[i]});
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
    // Okno desktopowe's colours: the window's theme, the selected poster's outline and glow.
    const auto desktopRows = [&] {
        choiceRow(Id::desktop_theme, tr(L"Motyw okna"), tr(L"Ciemna paleta tła, paneli i menu."),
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
        add({Id::sidebar_music, Control::toggle, tr(L"Soundtracki"), tr(L"Pozycja nad Znajomymi: wbudowany odtwarzacz soundtracków z gier (YouTube i Steam OST)."), {}, settings_.desktop_sidebar_music});
        add({Id::sidebar_store, Control::toggle, tr(L"Sklep"), tr(L"Pozycja pod Ustawieniami: wyszukiwanie gier w sklepach."), {}, settings_.desktop_sidebar_store});
        add({Id::sidebar_platforms, Control::toggle, tr(L"Platformy"), tr(L"Biblioteki sklepów i launcherów: Steam, GOG, Epic i inne."), {}, settings_.desktop_sidebar_platforms});
        if (studiosShown())
            add({Id::sidebar_studios, Control::toggle, tr(L"Wydawcy i developerzy"), tr(L"Loga wydawców i developerów gier z Twojej biblioteki."), {}, settings_.desktop_sidebar_studios});
    };
    using HomeLayout = AppSettings::HomeLayout;
    if (settings_state_.at(Page::layout_options)) {
        // The chosen Tryb TV layout's own options.
        if (settings_.home_layout == HomeLayout::shelves) {
            if (!settings_.mist_top) {
                add({Id::show_categories, Control::toggle, tr(L"Kategorie zawsze widoczne"),
                    tr(L"Stała lista po lewej stronie zamiast wysuwanej szuflady."), {}, settings_.show_categories});
                add({Id::shelves_posters, Control::toggle, tr(L"Pionowe plakaty"),
                    tr(L"Plakaty gier zamiast kwadratowych okładek na półkach. Sklepy i konsole zostają kwadratowe."), {}, settings_.shelves_posters});
                add({Id::shelves_steam, Control::toggle, tr(L"Wygląd Steam"),
                    tr(L"Plakaty; w „Ostatnio grane” pierwszy kafel jest szeroki, wszystkie tej samej wysokości, a zaznaczony nie rośnie."), {}, settings_.shelves_steam});
            }
            add({Id::shelves_category_all, Control::toggle, tr(L"Kafelek „Wszystkie” w rzędach"),
                tr(L"Pierwszy na każdej półce z grami; otwiera bibliotekę jej kategorii."), {}, settings_.shelves_category_all});
            add({Id::shelves_hero_facts, Control::toggle, tr(L"Informacje pod logo"),
                tr(L"Czas gry, ostatnie uruchomienie, data wydania i platforma wyśrodkowane pod logo zaznaczonej gry."), {}, settings_.shelves_hero_facts});
        }
        if (settings_.home_layout == HomeLayout::xmb) {
            add({Id::xmb_posters, Control::toggle, tr(L"Pionowe plakaty"),
                tr(L"Plakaty gier zamiast kwadratowych okładek w układzie XMB."), {}, settings_.xmb_posters});
            add({Id::xmb_landscape, Control::toggle, tr(L"Poziome kafle"),
                tr(L"Poziome kafle gier zamiast kwadratowych okładek lub plakatów w układzie XMB."), {}, settings_.xmb_landscape});
            add({Id::xmb_recent_icon, Control::toggle, tr(L"„Ostatnio grane” jako ikona"),
                tr(L"Jeden kafel z ikoną zegara i grami w kolumnie pod nim zamiast osobnych gier w górnym rzędzie."), {}, settings_.xmb_recent_icon});
            add({Id::xmb_favorites_icon, Control::toggle, tr(L"„Ulubione” jako ikona gwiazdki"),
                tr(L"Ikona gwiazdki na kafelku kolekcji Ulubione zamiast podglądu czterech okładek."), {}, settings_.xmb_favorites_icon});
            add({Id::xmb_title_glow, Control::toggle, tr(L"Pulsująca poświata tytułu"),
                tr(L"Delikatny, pulsujący blask na tytule zaznaczonej gry, jak w menu PS3."), {}, settings_.xmb_title_glow});
            add({Id::xmb_icons_only, Control::toggle, tr(L"Przygaszone ikony"),
                tr(L"Kafle górnego rzędu poza zaznaczonym są półprzezroczyste, więc wybrany wyraźnie się wyróżnia."), {}, settings_.xmb_icons_only});
            add({Id::xmb_platform_badge, Control::toggle, tr(L"Platforma jako logo"),
                tr(L"Logo platformy na białej plakietce pod nazwą gry, jak w PSFive, zamiast jej nazwy."), {}, settings_.xmb_platform_badge});
            const int size = std::clamp(static_cast<int>(settings_.xmb_size), 0, 2);
            add({Id::xmb_size, Control::slider, tr(L"Rozmiar kafelków XMB"),
                tr(L"Mały, domyślny lub duży - dla okładek, plakatów i poziomych kafli."), tr(xmb_sizes[size]), false, size / 2.0f});
        }
        if (settings_.home_layout == HomeLayout::flix) {
            const int size = std::clamp(static_cast<int>(settings_.flix_size), 0, 1);
            add({Id::flix_size, Control::slider, tr(L"Rozmiar kafelków Flix"),
                tr(L"Domyślny lub duży - dla plakatów i kafelków ostatnio granych."), tr(flix_sizes[size]), false, static_cast<float>(size)});
            add({Id::flix_category_all, Control::toggle, tr(L"Kafelek „Wszystkie” w rzędach"),
                tr(L"Pierwszy w każdym rzędzie gier, z losowym tłem kategorii; otwiera jej bibliotekę."), {}, settings_.flix_category_all});
            add({Id::flix_category_tabs, Control::toggle, tr(L"Pasek kategorii"),
                tr(L"Kategorie jak w bibliotece, na środku u góry; zmieniają je LB/RB albo Page Up/Down."), {}, settings_.flix_category_tabs});
            add({Id::flix_rail, Control::toggle, tr(L"Pasek boczny"),
                tr(L"Ikony po lewej, jak w serwisach z filmami: start, kategorie (przewijają do swojego rzędu), szukaj i wszystkie gry; na dole profil, menu i widżety."),
                {}, settings_.flix_rail});
        }
        if (settings_.home_layout == HomeLayout::metro) {
            add({Id::metro_category_tabs, Control::toggle, tr(L"Pasek kategorii"),
                tr(L"Kategorie jak w bibliotece, na środku u góry, zamiast zakładek; zmieniają je LB/RB albo Page Up/Down."), {}, settings_.metro_category_tabs});
            if (!settings_.metro_category_tabs)
                add({Id::home_tab_icons, Control::toggle, tr(L"Ikony zamiast nazw"),
                    tr(L"Zakładki Platformy PC, Emulacja, Wydawcy, Developerzy i Ulubione jako ikony; inne kolekcje zostają z nazwą."), {}, settings_.home_tab_icons});
            add({Id::metro_3d, Control::toggle, tr(L"Efekt 3D"),
                tr(L"Strony obok bieżącej są mniejsze (80%) i powiększają się po przejściu na nie."), {}, settings_.metro_3d});
            add({Id::metro_light, Control::toggle, tr(L"Jasny motyw"),
                tr(L"Białe tło i ciemne napisy, jak jasny motyw Windows Phone. Kafle zostają kolorowe."), {}, settings_.metro_light});
            add({Id::metro_title_corner, Control::toggle, tr(L"Tytuł w lewym dolnym rogu"),
                tr(L"Nazwa zaznaczonej gry i logo jej platformy na dole po lewej zamiast na kaflu."), {}, settings_.metro_title_corner});
        }
        if (settings_.home_layout == HomeLayout::snitch)
            add({Id::snitch_colour_icons, Control::toggle, tr(L"Kolorowe ikony"),
                tr(L"Kilka ikon dolnego paska w kolorach, jak w prawdziwym Switchu: szukaj, biblioteka, sklep i kontrolery."), {}, settings_.snitch_colour_icons});
        if (settings_.home_layout == HomeLayout::glassy) {
            add({Id::glassy_dim, Control::slider, tr(L"Przyciemnienie tła"),
                tr(L"Ciemniejszy obraz tła zaznaczonej gry. 0%: tak jak dotąd."), percent(settings_.glassy_dim), false,
                std::clamp(settings_.glassy_dim, 0.0f, 1.0f)});
            choiceRow(Id::glassy_tint, tr(L"Odcień paneli"),
                      tr(L"Ciemne przydymione szkło, neutralne szkło albo delikatny odcień dominującego koloru okładki."),
                      glassy_tints, static_cast<int>(settings_.glassy_tint));
            add({Id::glassy_large_tiles, Control::toggle, tr(L"Duże kafle"),
                tr(L"Dwukrotnie większe okładki na lewej liście gier i tytuły zawijane do dwóch linii."),
                {}, settings_.glassy_large_tiles});
            add({Id::glassy_title, Control::toggle, tr(L"Tytuł pod okładką"),
                tr(L"Wyświetla nazwę gry pod okładką w środkowej karcie."),
                {}, settings_.glassy_title});
            add({Id::glassy_list_meta, Control::toggle, tr(L"Platforma i rok na liście"),
                tr(L"Pokazuje platformę i rok wydania pod tytułem każdej gry na lewej liście."),
                {}, settings_.glassy_list_meta});
            add({Id::glassy_visualizer, Control::toggle, tr(L"Visualizer muzyki"),
                tr(L"Subtelne słupki widma u dołu górnej prawej karty, reagujące na muzykę w tle zaznaczonej gry."),
                {}, settings_.glassy_visualizer});
            add({Id::glassy_video, Control::toggle, tr(L"Zwiastuny w karcie logo"),
                tr(L"Odtwarza zwiastun lub wideo gry wewnątrz górnej prawej karty zamiast w tle ekranu, gdy filmy z gier są włączone."),
                {}, settings_.glassy_video});
            add({Id::glassy_clock, Control::toggle, tr(L"Zegar"), L"", {}, settings_.glassy_clock});
        }
        if (settings_.home_layout == HomeLayout::retro) {
            choiceRow(Id::retro_theme, tr(L"Motyw"),
                      tr(L"Kolory starego ekranu: zielony fosfor, bursztyn, kieszonkowa konsola, niebieski BASIC, 8-bit albo tęcza na czerni."),
                      retro_themes, std::clamp(settings_.retro_theme, 0, static_cast<int>(retro_themes.size()) - 1));
            add({Id::retro_pixel_art, Control::toggle, tr(L"Pikselowe okładki"),
                tr(L"Plakat zaznaczonej gry w dużych pikselach, na ekranach jednokolorowych w odcieniach motywu."), {}, settings_.retro_pixel_art});
        }
        if (settings_.home_layout == HomeLayout::psfive) {
            const int size = std::clamp(static_cast<int>(settings_.psfive_size), 0, 2);
            add({Id::psfive_size, Control::slider, tr(L"Rozmiar kafelków PSFive"),
                tr(L"Mały, domyślny lub duży - dla kafelków w rzędzie."), tr(xmb_sizes[size]), false, size / 2.0f});
            add({Id::psfive_clock, Control::toggle, tr(L"Zegar"), L"", {}, settings_.psfive_clock});
            add({Id::psfive_dim, Control::slider, tr(L"Przyciemnienie tła"),
                tr(L"Ciemniejszy obraz tła zaznaczonej gry. 0%: tak jak dotąd."), percent(settings_.psfive_dim), false,
                std::clamp(settings_.psfive_dim, 0.0f, 1.0f)});
            add({Id::psfive_details, Control::toggle, tr(L"Szczegóły pod rzędem"),
                tr(L"W dół z przycisków Graj / …: opis, informacje, zrzuty ekranu i podobne gry. Menu otwiera się wtedy ruchem w górę nad zakładkami."),
                {}, settings_.psfive_details});
            add({Id::psfive_summary, Control::toggle, tr(L"Krótki opis"),
                tr(L"Zdanie lub dwa o grze między jej logo a przyciskami Graj / …, jak na PS5."), {}, settings_.psfive_summary});
            add({Id::psfive_category_tabs, Control::toggle, tr(L"Pasek kategorii"),
                tr(L"Kategorie jak w bibliotece, na środku u góry, zamiast zakładek; zmieniają je LB/RB albo Page Up/Down."), {}, settings_.psfive_category_tabs});
            if (!settings_.psfive_category_tabs)
                add({Id::home_tab_icons, Control::toggle, tr(L"Ikony zamiast nazw"),
                    tr(L"Zakładki Platformy PC, Emulacja, Wydawcy, Developerzy i Ulubione jako ikony; inne kolekcje zostają z nazwą."), {}, settings_.home_tab_icons});
        }
        for (const auto& opt : layout_options::switches)
            if (layout_options::visible(opt, settings_))
                add({opt.id, Control::toggle, tr(opt.label), tr(opt.help), {}, settings_.*opt.field});
        return;
    }
    if (settings_state_.at(Page::cover_focus)) {
        // The focused cover: its accent, the glow around it and how the focus moves.
        accentRow(Id::accent, tr(L"Kolor akcentu okładek"), tr(L"Poświata i obramowanie zaznaczonej okładki."),
                  settings_.cover_accent_rgb, accents, accent_names);
        add({Id::glow_level, Control::slider, tr(L"Poświata"),
            tr(L"Blask wokół obrysu zaznaczonej okładki. 0%: sam obrys."), percent(settings_.glow_level), false,
            std::clamp(settings_.glow_level, 0.0f, 2.0f) / 2.0f});
        static constexpr std::array<const wchar_t*, 3> motions{trKey(L"Bez animacji"), trKey(L"Pulsowanie"), trKey(L"Wędrujący obrys")};
        choiceRow(Id::glow_motion, tr(L"Animacja poświaty"),
                  tr(L"Pulsowanie: blask rozjaśnia się i przygasa. Wędrujący obrys: jaśniejszy, grubszy fragment obiega ramkę."),
                  motions, settings_.glow_pulse ? 1 : settings_.glow_trace ? 2 : 0);
        add({Id::cover_art_glow, Control::toggle, tr(L"Poświata z okładki"),
            tr(L"Miękki kolorowy blask samej grafiki okładki rozlany za zaznaczonym kafelkiem."), {}, settings_.cover_art_glow});
        add({Id::focus_spring, Control::toggle, tr(L"Sprężysty obrys fokusu"),
            tr(L"Obrys przeskakuje osobno od okładki i świeci od strony krawędzi listy, jak w PS5."), {}, settings_.focus_spring});
        choiceRow(Id::focus_gap, tr(L"Odstęp obrysu od grafiki"),
                  tr(L"Przerwa między ramką fokusu a krawędzią okładki."),
                  focus_gaps, static_cast<int>(settings_.focus_gap));
        return;
    }
    if (settings_state_.at(Page::screensaver)) {
        add({Id::screensaver, Control::toggle, tr(L"Wygaszacz ekranu"),
            tr(L"Grafiki gier zapisane na dysku, gdy launcher jest bezczynny."), {}, settings_.screensaver});
        choiceRow(Id::screensaver_style, tr(L"Styl"),
                  tr(L"Tła gier wymagają grafik tła. Visualizer muzyki odtwarza wyłącznie zapisaną w pamięci podręcznej muzykę z gier (wymaga włączenia pobierania muzyki z gier w ustawieniach dźwięku)."),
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
    if (settings_state_.at(Page::backdrop)) {
        // The wallpaper (src/app/wallpaper.cpp): which one, and where it shows.
        if (!desktop_mode_) section(tr(L"Tapeta"));
        if (!desktop_mode_) add({Id::wallpaper_pick, Control::action, tr(L"Tapeta"), wallpaperDescription(), wallpaperLabel()});
        if (!desktop_mode_ && settings_.wallpaper != AppSettings::WallpaperKind::none) {
            add({Id::wallpaper_clear, Control::action, tr(L"Bez tapety"),
                tr(L"Wraca animowane tło launchera z kropkami krążącymi po liniach."), tr(L"Usuń")});
            add({Id::wallpaper_tiles, Control::toggle, tr(L"Pod kategoriami i kaflami bez grafiki"),
                tr(L"Ekran główny: kategorie XMB, Wszystkie, Glance, Towarzyszka i gry bez tła."), {}, settings_.wallpaper_tiles});
            add({Id::wallpaper_snitch, Control::toggle, tr(L"Na ekranie Snitch"),
                tr(L"Zamiast jednolitego szarego tła, lekko przyciemniona."), {}, settings_.wallpaper_snitch});
            add({Id::wallpaper_menus, Control::toggle, tr(L"W Ustawieniach i menu"),
                tr(L"Pod rozmytym szkłem Ustawień, Pobierania, Urządzeń, Glance i czatu."), {}, settings_.wallpaper_menus});
            add({Id::wallpaper_artwork, Control::toggle, tr(L"W „Zmień grafikę”"),
                tr(L"Przyciemniona za galerią zamiast czarnego tła."), {}, settings_.wallpaper_artwork});
        }
        if (!desktop_mode_) {
            section(tr(L"Tła gier"));
            add({Id::hide_home_game_background, Control::toggle, tr(L"Ukrywaj tło gry na ekranie głównym i w bibliotece"),
                tr(L"Przy wyborze gry pozostaw tapetę lub domyślne tło zamiast grafiki i zwiastuna w tle."), {}, settings_.hide_home_game_background});
            add({Id::hide_details_game_background, Control::toggle, tr(L"Ukrywaj tło gry w szczegółach gry"),
                tr(L"Po otwarciu szczegółów pozostaw tapetę lub domyślne tło zamiast grafiki i zwiastuna w tle."), {}, settings_.hide_details_game_background});
        }
        section(tr(L"Szkło i siatka"));
        if (!desktop_mode_)
            add({Id::wallpaper_upscale, Control::toggle, tr(L"Wyostrzanie teł poniżej 4K"),
                 tr(L"Skaluje tła i tapety niższej rozdzielczości (FSR 1 / CAS)."),
                 {}, settings_.wallpaper_upscale});
        // Glass under panels, the grid over background videos and the darkening under drawers.
        add({Id::glass, Control::slider, tr(L"Efekt szkła"),
            tr(L"Rozmycie pod oknami, menu, szufladami i Ustawieniami. 0%: pełne panele."), percent(settings_.glass), false,
            std::clamp(settings_.glass, 0.0f, 1.0f)});
        add({Id::background_grid, Control::slider, tr(L"Siatka na tle"),
            tr(L"Drobne czarne kropki na wideo w tle: ukrywają niską rozdzielczość zwiastunów. 0%: wyłączona."),
            percent(settings_.background_grid), false, std::clamp(settings_.background_grid, 0.0f, 1.0f)});
        choiceRow(Id::background_grid_style, tr(L"Wzór siatki"),
                  tr(L"Kropki jak ekran LED, linie poziome jak kineskop albo kratka wokół każdego punktu."),
                  grid_styles, static_cast<int>(settings_.background_grid_style));
        add({Id::opacity, Control::slider, tr(L"Krycie tła"),
            tr(L"Czarne tło pod listą znajomych i kolekcjami."), percent(settings_.drawer.opacity), false,
            settings_.drawer.opacity / 0.98f});
        add({Id::fade, Control::slider, tr(L"Szerokość zanikania"),
            tr(L"Jak daleko przyciemnienie sięga od krawędzi panelu."), percent(settings_.drawer.fade_fraction), false,
            (settings_.drawer.fade_fraction - 0.06f) / 0.69f});
        return;
    }
    if (!settings_state_.at(Page::appearance_all)) {
        // The short list: the live layout preview, the studio, a few switches; the rest is in Dostosuj wygląd.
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
        if (desktop_mode_) {
            // Dostosuj wygląd (live preview, wallpaper, tiles, colours, fonts) works on Tryb TV's screens only.
            add({Id::theme_studio, Control::action, tr(L"Wygląd trybu TV"),
                tr(L"Otwiera „Dostosuj wygląd” z podglądem na żywo w trybie TV."),
                tr(L"Otwórz w trybie TV")});
        } else {
            add(readyLookRow()); // Steam-ish, Xbox-ish… or a saved look first: it sets the layout below and more at once.
            Row layout{Id::home_layout, Control::layout, tr(L"Układ trybu TV"), tr(L"Mist (domyślny), XMB, Flix, Metro, PSFive, Snitch lub Glassy.")};
            layout.choice = std::clamp(static_cast<int>(settings_.home_layout), 0, home_layout_count - 1);
            layout.value = tr(home_layouts[std::min(static_cast<size_t>(settings_.home_layout), home_layouts.size() - 1)]);
            add(std::move(layout));
            // The rest of Tryb TV's look (tiles, colours, fonts, wallpaper) is in Dostosuj wygląd with a live preview, not in this list.
            add({Id::theme_studio, Control::action, tr(L"Dostosuj wygląd"),
                tr(L"Układ, tapeta, kafelki, kolory i czcionki z podglądem na żywo."), tr(L"Otwórz")});
        }
        add({Id::launch_tv_mode, Control::toggle, tr(L"Uruchamiaj w trybie TV"),
            tr(L"Start od razu w pełnym ekranie trybu TV zamiast okna desktopowego."),
            {}, settings_.launch_tv_mode});
        pageRow(Page::library_views, tr(L"Widoki bibliotek"),
                tr(L"Domyślny widok platform PC, emulatorów, kolekcji i wydawców."),
                library_view::label(library_view::viewFromPersisted(std::clamp(settings_.default_view_collection, 0, library_view::persisted_view_count - 1))));
        add({Id::windowed, Control::toggle, tr(L"Tryb TV w oknie"), tr(L"Okno zamiast pełnego ekranu (także F11)."), {}, settings_.windowed});
        add({Id::handheld_mode, Control::toggle, tr(L"Tryb handhelda"),
            tr(L"Powiększa okładki i przyciski o 25% na małych ekranach bez powiększania tekstu."),
            {}, settings_.handheld_mode});
        add({Id::qe_categories, Control::toggle, tr(L"Q / E zamiast PgUp / PgDn"),
            tr(L"Przełączanie kategorii i zakładek klawiszami Q i E zamiast PgUp/PgDn. Wyłącza szybkie wyszukiwanie z klawiatury w bibliotece."),
            {}, settings_.qe_categories});
        {
            // Off, or on with the symbols of a pad family (automatically: the last used pad's).
            Row hints{Id::input_hints, Control::choice, tr(L"Podpowiedzi przycisków"),
                tr(L"Symbole pada lub klawiatury w prawym dolnym rogu trybu TV.")};
            hints.choices.push_back({tr(L"Wyłączone")});
            for (const auto* style : hint_glyph_styles) hints.choices.push_back({tr(style)});
            hints.choice = settings_.input_hints ? 1 + std::clamp(static_cast<int>(settings_.hint_glyphs), 0, static_cast<int>(hint_glyph_styles.size()) - 1) : 0;
            hints.value = hints.choices[hints.choice].label;
            add(std::move(hints));
        }
        add({Id::details_media, Control::toggle, tr(L"Zrzuty ekranu i podobne gry w szczegółach"),
            tr(L"Sekcja ze zrzutami i podobnymi grami pod szczegółami gry."),
            {}, settings_.details_media});
        add({Id::emulation_launch_intro, Control::toggle, tr(L"Intro startowe emulacji"),
            tr(L"Przy uruchomieniu gry z emulatora odtwarza wideo startowe konsoli z dźwiękiem na wierzchu, zamiast animacji Launchme. Pominięcie: Esc, Enter, Spacja lub A/B/X/Y."),
            {}, settings_.emulation_launch_intro});
        if (settings_.emulation_launch_intro)
            add({Id::emulation_intros_folder, Control::action, tr(L"Folder intr startowych emulacji"),
                tr(L"Wrzuć własne pliki .mp4 nazwane według konsoli (np. switch.mp4, ps2.mp4, wiiu.mp4). W folderze znajdziesz instrukcję HOW_TO_ADD_INTROS.txt."),
                tr(L"Otwórz folder")});
        section(tr(L"Wygaszacz"));
        pageRow(Page::screensaver, tr(L"Wygaszacz ekranu"), tr(L"Grafiki gier podczas bezczynności: styl, czas i podgląd."),
                settings_.screensaver ? tr(L"Po ") + std::to_wstring(screensaver::normalizedMinutes(settings_.screensaver_minutes)) + tr(L" min") :
                                        std::wstring(tr(L"Wyłączony")));
        return;
    }
    // In the desktop window its own options come first; the console layouts (Tryb TV) follow.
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
    // The console layouts are Tryb TV; the desktop window is the other mode (src/app/desktop*.cpp).
    section(tr(L"Tryb TV"));
    Row layout{Id::home_layout, Control::layout, tr(L"Układ trybu TV"), tr(L"Mist (domyślny), XMB, Flix, Metro, PSFive, Snitch lub Glassy.")};
    layout.choice = std::clamp(static_cast<int>(settings_.home_layout), 0, home_layout_count - 1);
    layout.value = tr(home_layouts[std::min(static_cast<size_t>(settings_.home_layout), home_layouts.size() - 1)]);
    const auto layout_name = layout.value;
    add(std::move(layout));
    {
        // The chosen layout's own options on their page.
        const wchar_t* options = settings_.home_layout == HomeLayout::shelves ? trKey(L"Stała lista kategorii, pionowe plakaty, kafelek „Wszystkie” i informacje pod logo.") :
                                 settings_.home_layout == HomeLayout::xmb ? trKey(L"Kształt i rozmiar kafelków, ikony kategorii oraz poświata tytułu.") :
                                 settings_.home_layout == HomeLayout::flix ? trKey(L"Rozmiar kafelków, kafelek „Wszystkie”, pasek kategorii i boczny.") :
                                 settings_.home_layout == HomeLayout::metro ? trKey(L"Efekt 3D stron obok bieżącej.") :
                                 settings_.home_layout == HomeLayout::psfive ? trKey(L"Rozmiar kafelków i zegar.") :
                                 settings_.home_layout == HomeLayout::snitch ? trKey(L"Kolorowe ikony dolnego paska.") :
                                 settings_.home_layout == HomeLayout::glassy ? trKey(L"Przyciemnienie tła, odcień szkła, duże kafle i visualizer.") :
                                 settings_.home_layout == HomeLayout::retro ? trKey(L"Motyw kolorów starego ekranu i pikselowe okładki.") : nullptr;
        if (options) pageRow(Page::layout_options, tr(L"Opcje układu"), tr(options), layout_name);
    }
    add({Id::launch_tv_mode, Control::toggle, tr(L"Uruchamiaj w trybie TV"),
        tr(L"Start od razu w pełnym ekranie trybu TV zamiast okna desktopowego."),
        {}, settings_.launch_tv_mode});
    add({Id::handheld_mode, Control::toggle, tr(L"Tryb handhelda"),
        tr(L"Powiększa okładki i przyciski o 25% na małych ekranach bez powiększania tekstu."),
        {}, settings_.handheld_mode});
    add({Id::qe_categories, Control::toggle, tr(L"Q / E zamiast PgUp / PgDn"),
        tr(L"Przełączanie kategorii i zakładek klawiszami Q i E zamiast PgUp/PgDn. Wyłącza szybkie wyszukiwanie z klawiatury w bibliotece."),
        {}, settings_.qe_categories});
    add({Id::details_media, Control::toggle, tr(L"Zrzuty ekranu i podobne gry w szczegółach"),
            tr(L"Sekcja ze zrzutami i podobnymi grami pod szczegółami gry."),
            {}, settings_.details_media});
    choiceRow(Id::search_art, tr(L"Grafiki w wyszukiwarce"),
              tr(L"Wyniki wyszukiwania jako kwadratowe okładki, pionowe plakaty albo poziome kafle."),
              search_arts, static_cast<int>(settings_.search_art));
    choiceRow(Id::home_tiles, tr(L"Kafle Wszystkie, Glance, Tarot i Towarzyszka"),
              tr(L"W każdym układzie jako kafle pierwszego rzędu: na jego początku albo końcu. Jak w układzie: pływające skróty jak dotąd."),
              home_tile_places, static_cast<int>(settings_.home_tiles));
    add({Id::add_game_tile, Control::toggle, tr(L"Kafel „Dodaj grę”"),
        tr(L"Kafel z plusem w pierwszym rzędzie: dodasz grę spoza sklepów prosto z trybu TV."), {}, settings_.add_game_tile});
    add({Id::screenshots_tile, Control::toggle, tr(L"Kafel „Zrzuty ekranu”"),
        tr(L"Kafel galerii zrzutów ekranu w pierwszym rzędzie trybu TV."), {}, settings_.screenshots_tile});
    add({Id::screenshots_bar, Control::toggle, tr(L"Zrzuty ekranu na dolnym pasku"),
        tr(L"Ikona galerii zrzutów na dolnym pasku trybu TV (obok kontrolerów i dźwięku)."), {}, settings_.screenshots_bar});
    add({Id::music_tile, Control::toggle, tr(L"Kafel „Muzyka”"),
        tr(L"Kafel odtwarzacza soundtracków w pierwszym rzędzie trybu TV (niezależny od muzyki z gier w tle)."), {}, settings_.music_tile});
    add({Id::music_bar, Control::toggle, tr(L"Muzyka na dolnym pasku"),
        tr(L"Mini odtwarzacz soundtracków na dolnym pasku trybu TV (obok dźwięku i kontrolerów)."), {}, settings_.music_bar});
    section(tr(L"Wygląd"));
    if (!desktop_mode_) add({Id::wallpaper_pick, Control::action, tr(L"Tapeta"), wallpaperDescription(), wallpaperLabel()});
    accentRow(Id::ui_accent, tr(L"Kolor akcentu interfejsu"), tr(L"Przełączniki, suwaki, zaznaczenia i powiadomienia."),
              settings_.ui_accent_rgb, ui_accents, ui_accent_names);
    accentRow(Id::button_color, tr(L"Kolor przycisków"),
              tr(L"Wypełnienie zaznaczonego przycisku. Kolor napisów dobiera się sam, żeby zachować kontrast."),
              settings_.button_rgb, button_colors, button_color_names);
    choiceRow(Id::button_idle, tr(L"Pozostałe przyciski"), tr(L"Tło przycisków bez zaznaczenia: szare szkło, odcień koloru przycisku albo ciemne."),
              button_idles, static_cast<int>(settings_.button_idle));
    {
        Row font{Id::font, Control::choice, tr(L"Czcionka"), tr(L"Krój pisma w całym interfejsie."), settings_.font_family};
        for (int i = 0; i < static_cast<int>(fonts.size()); ++i) {
            font.choices.push_back({fonts[i]});
            if (settings_.font_family == fonts[i]) font.choice = i;
        }
        add(std::move(font));
    }
    choiceRow(Id::tile_shape, tr(L"Kształt kafelków"), tr(L"Okładki i kafelki w bibliotece, na ekranie głównym i w szufladzie."),
              tile_shapes, static_cast<int>(settings_.tile_shape));
    {
        const auto found = std::find(accents.begin(), accents.end(), settings_.cover_accent_rgb);
        wchar_t custom[16]{};
        swprintf_s(custom, L"#%06X", settings_.cover_accent_rgb);
        pageRow(Page::cover_focus, tr(L"Zaznaczona okładka"), tr(L"Kolor akcentu, poświata i jej animacja, sprężysty obrys fokusu."),
                found != accents.end() ? std::wstring(tr(accent_names[found - accents.begin()])) : std::wstring(custom));
    }
    pageRow(Page::backdrop, tr(L"Tło i szkło"), tr(L"Gdzie widać tapetę, efekt szkła, siatka na wideo w tle i przyciemnienie pod panelami."),
            tr(L"Szkło ") + percent(settings_.glass));
    add({Id::console_colors, Control::toggle, tr(L"Kolorowe kafelki konsol"),
        tr(L"Kolor platformy pod logo w rzędzie Emulacja. Wyłączone: ciemne tło."), {}, settings_.console_colors});
    section(tr(L"Okna i podpowiedzi"));
    add({Id::panel_borders, Control::toggle, tr(L"Ramki okien"),
        tr(L"Cienka ramka wokół okien dialogowych, menu kontekstowych i przewodnika."), {}, settings_.panel_borders});
    add({Id::menu_dialog, Control::toggle, tr(L"Duże menu gry"),
        tr(L"Menu gry (ekran główny, Szczegóły, biblioteki) jako duże przewijane okno z ikoną przy każdej opcji."), {}, settings_.menu_dialog});
    add({Id::screen_transitions, Control::toggle, tr(L"Animacje przejść ekranów"),
        tr(L"Płynne pojawianie się z powiększeniem i lekkim odgięciem brzegów."), {}, settings_.screen_transitions});
    choiceRow(Id::tile_entrance, tr(L"Pojawianie się kafli"),
              tr(L"Na nowym ekranie trybu TV kafle powiększają się po kolei jak w PS5, wysuwają się z dołu albo są od razu."),
              tile_entrances, static_cast<int>(settings_.tile_entrance));
    {
        // Off, or on with the symbols of a pad family (automatically: the last used pad's).
        Row hints{Id::input_hints, Control::choice, tr(L"Podpowiedzi przycisków"),
            tr(L"W prawym dolnym rogu: przyciski pada po jego użyciu, klawisze po klawiaturze. Automatycznie: symbole aktywnego pada.")};
        hints.choices.push_back({tr(L"Wyłączone")});
        for (const auto* style : hint_glyph_styles) hints.choices.push_back({tr(style)});
        hints.choice = settings_.input_hints ? 1 + std::clamp(static_cast<int>(settings_.hint_glyphs), 0, static_cast<int>(hint_glyph_styles.size()) - 1) : 0;
        hints.value = hints.choices[hints.choice].label;
        add(std::move(hints));
    }
    choiceRow(Id::hint_style, tr(L"Wygląd podpowiedzi"),
              tr(L"Klawisze i przyciski pada w podpowiedziach, także przy paskach kategorii: szklane albo białe z ciemnym napisem."),
              hint_styles, static_cast<int>(settings_.hint_style));
    section(tr(L"Start i wyjście"));
    if (!desktop_mode_) {
        const bool any_stored = hasStoredBootVideos();
        const bool active_video = (!settings_.boot_video_file.empty() && any_stored) || (settings_.boot_video_random && any_stored);
        add({Id::boot_video_pick, Control::action, tr(L"Wideo startowe"), bootVideoDescription(), bootVideoLabel(false)});
        if (!settings_.boot_video_file.empty() || settings_.boot_video_random)
            add({Id::boot_video_clear, Control::action, tr(L"Bez wideo startowego"),
                 tr(L"Wyłącza animację uruchamiania; pobrane pliki zostają na dysku."), tr(L"Usuń")});
        if (any_stored)
            add({Id::boot_video_random, Control::toggle, tr(L"Losuj przy uruchomieniu"),
                 tr(L"Każdy start trybu TV wybiera losową animację spośród pobranych lub dodanych z dysku."), {}, settings_.boot_video_random});
        if (active_video) {
            choiceRow(Id::boot_video_fill, tr(L"Kadr wideo startowego"),
                      tr(L"Dopasuj zachowuje pełny kadr 16:10 ze Steam Decka; Wypełnij rozciąga na cały ekran 16:9."),
                      boot_video_fits, settings_.boot_video_fill ? 1 : 0);
            add({Id::boot_video_preview, Control::action, tr(L"Podgląd wideo"),
                 tr(L"Odtwarza wybraną animację startową na pełnym ekranie."), tr(L"Odtwórz")});
        }
    }
    add({Id::emulation_launch_intro, Control::toggle, tr(L"Intro startowe emulacji"),
         tr(L"Przy uruchomieniu gry z emulatora odtwarza wideo startowe konsoli z dźwiękiem na wierzchu, zamiast animacji Launchme. Pominięcie: Esc, Enter, Spacja lub A/B/X/Y."),
         {}, settings_.emulation_launch_intro});
    if (settings_.emulation_launch_intro)
        add({Id::emulation_intros_folder, Control::action, tr(L"Folder intr startowych emulacji"),
             tr(L"Wrzuć własne pliki .mp4 nazwane według konsoli (np. switch.mp4, ps2.mp4, wiiu.mp4). W folderze znajdziesz instrukcję HOW_TO_ADD_INTROS.txt."),
             tr(L"Otwórz folder")});
    add({Id::exit_animation, Control::toggle, tr(L"Animacja wyłączenia"),
         tr(L"Wygaszanie ekranu ze smugą światła przy zamykaniu programu. Wyłączona: natychmiastowe zamknięcie."), {}, settings_.exit_animation});
    if (settings_.exit_animation)
        accentRow(Id::exit_color, tr(L"Kolor animacji wyłączenia"),
                  tr(L"Kolor pionowej smugi światła przy zamykaniu programu."),
                  settings_.exit_color_rgb, exit_colors, exit_color_names);
    section(tr(L"Wygaszacz"));
    pageRow(Page::screensaver, tr(L"Wygaszacz ekranu"), tr(L"Grafiki gier podczas bezczynności: styl, czas i podgląd."),
            settings_.screensaver ? tr(L"Po ") + std::to_wstring(screensaver::normalizedMinutes(settings_.screensaver_minutes)) + tr(L" min") :
                                    std::wstring(tr(L"Wyłączony")));
}
