// The theme studio's options, tab by tab, with what each one does, and a tab put back to its defaults.
// Its keys, pointer and preview are theme_studio.cpp.
#include "launcher.hpp"
#include "layout_options.hpp"
#include "../platform/sound_cues.hpp"
#include "../platform/music_themes.hpp"
#include "../ui/quick_menu.hpp"

using namespace settings_ui;

namespace {
std::wstring percent(float value) { return std::to_wstring(static_cast<int>(std::round(value * 100))) + L"%"; }

// Short names of the cards that have no short name in the settings lists.
const wchar_t* gapName(int index) {
    static constexpr std::array<const wchar_t*, 3> names{trKey(L"Brak"), trKey(L"Na zewnątrz"), trKey(L"Do środka")};
    return names[static_cast<size_t>(std::clamp(index, 0, 2))];
}
const wchar_t* entranceName(int index) {
    static constexpr std::array<const wchar_t*, 3> names{trKey(L"Rosną"), trKey(L"Wysuwają się"), trKey(L"Od razu")};
    return names[static_cast<size_t>(std::clamp(index, 0, 2))];
}
const wchar_t* placeName(int index) {
    static constexpr std::array<const wchar_t*, 3> names{trKey(L"W układzie"), trKey(L"Na początku"), trKey(L"Na końcu")};
    return names[static_cast<size_t>(std::clamp(index, 0, 2))];
}
const wchar_t* artName(int index) {
    static constexpr std::array<const wchar_t*, 3> names{trKey(L"Plakaty"), trKey(L"Okładki"), trKey(L"Kafle")}; // As AppSettings::SearchArt.
    return names[static_cast<size_t>(std::clamp(index, 0, 2))];
}
const wchar_t* idleName(int index) {
    static constexpr std::array<const wchar_t*, 3> names{trKey(L"Szkło"), trKey(L"Barwione"), trKey(L"Ciemne")};
    return names[static_cast<size_t>(std::clamp(index, 0, 2))];
}
const wchar_t* motionName(int index) {
    static constexpr std::array<const wchar_t*, 3> names{trKey(L"Bez animacji"), trKey(L"Pulsowanie"), trKey(L"Wędrujący obrys")};
    return names[static_cast<size_t>(std::clamp(index, 0, 2))];
}

// What an option does, under the preview while it is focused; null: its name says it.
const wchar_t* themeHelp(Id id, int current) {
    for (const auto& item : layout_options::switches) if (item.id == id) return item.help;
    switch (id) {
    case Id::home_layout: return trKey(L"Rozmieszczenie gier i kategorii na ekranie głównym. Każdy układ ma własne opcje poniżej.");
    case Id::home_top: return trKey(L"Zakładki launchera, same kategorie gier albo nic nad rzędem gier.");
    case Id::home_tab_icons: return trKey(L"Własne kolekcje zostają z nazwą.");
    case Id::psfive_category_tabs: case Id::metro_category_tabs: return trKey(L"Kategorie na środku u góry zamiast zakładek (LB/RB).");
    case Id::flix_category_tabs: return trKey(L"Kategorie na środku u góry (LB/RB).");
    case Id::shelves_posters: return trKey(L"Plakaty zamiast kwadratowych okładek. Sklepy i konsole zostają kwadratowe.");
    case Id::shelves_steam: return trKey(L"Plakaty tej samej wysokości; pierwszy w „Ostatnio grane” jest szeroki.");
    case Id::shelves_lift: return trKey(L"O ile wyżej na ekranie stoi rząd kafli.");
    case Id::show_categories: return trKey(L"Stała lista po lewej stronie zamiast wysuwanej szuflady.");
    case Id::shelves_category_all: case Id::flix_category_all: return trKey(L"Pierwszy w rzędzie; otwiera bibliotekę kategorii.");
    case Id::flix_summary: return trKey(L"Gdy brakuje danych zapisu, pokaż opis gry.");
    case Id::xmb_achievements: return trKey(L"Gdy nie znamy postępu osiągnięć, pozostaje platforma.");
    case Id::shelves_hero_facts: return trKey(L"Czas gry, data wydania i platforma pod logo zaznaczonej gry.");
    case Id::xmb_posters: return trKey(L"Zamiast kwadratowych okładek.");
    case Id::xmb_landscape: return trKey(L"Zamiast kwadratowych okładek lub plakatów.");
    case Id::xmb_recent_icon: return trKey(L"Ostatnie gry w jednym kaflu z zegarem zamiast w górnym rzędzie.");
    case Id::xmb_favorites_icon: return trKey(L"Zamiast podglądu czterech okładek.");
    case Id::xmb_title_glow: return trKey(L"Na tytule zaznaczonej gry, jak na PS3.");
    case Id::xmb_icons_only: return trKey(L"Niezaznaczone kafle górnego rzędu są półprzezroczyste.");
    case Id::xmb_platform_badge: return trKey(L"Logo zamiast nazwy platformy pod tytułem gry.");
    case Id::flix_rail: return trKey(L"Ikony po lewej, jak w serwisach z filmami: kategorie, szukaj, wszystkie gry i menu.");
    case Id::metro_3d: return trKey(L"Sąsiednie strony są mniejsze i rosną po przejściu na nie.");
    case Id::metro_light: return trKey(L"Białe tło i ciemne napisy. Kafle zostają kolorowe.");
    case Id::metro_title_corner: return trKey(L"Nazwa gry i logo platformy zamiast na kaflu.");
    case Id::snitch_colour_icons: return trKey(L"Na dolnym pasku, jak w Switchu.");
    case Id::blades_shape: return trKey(L"Klasyczne z łukiem w środku, gładki łuk albo proste.");
    case Id::blades_art: return trKey(L"Plakaty, kwadraty albo poziome kafle na stronach gier.");
    case Id::showcase_ground: return trKey(L"Za pudełkiem i tytułem. Tło gry pokazuje też jej wideo.");
    case Id::box_scans: return trKey(L"Prawdziwy przód, tył i grzbiet gier w Gablocie i w widokach z pudełkiem 3D. Pobiera listę (3 MB), a potem skany oglądanych gier.");
    case Id::showcase_colour: return trKey(L"Jeden kolor bez cieni i ziarna. „Z pudełka” zmienia się z każdą grą.");
    case Id::showcase_order: return trKey(L"Po dacie premiery gier i konsol, w każdym rzędzie, także w „Ostatnio grane”.");
    case Id::showcase_across: return trKey(L"Poziomo: gry i daty na osi u dołu, zmieniasz je w lewo i w prawo.");
    case Id::showcase_timeline: return trKey(L"Cienka linia przy nazwach z rokiem każdej premiery. Gry jednej konsoli zaczynają się od jej własnej.");
    case Id::showcase_consoles: return trKey(L"Zamiast logo tam, gdzie jest model. Obracasz je prawą gałką albo myszą. Autorzy modeli: README.");
    case Id::showcase_pack: return trKey(L"Zamiast logo na kaflach konsol. Pobierane z GitHuba. Autorzy modeli: CREDITS.txt w paczce.");
    case Id::showcase_letters: return trKey(L"Cienkie są małe, jak w menu rajdówek sprzed lat.");
    case Id::glassy_dim: case Id::psfive_dim: return trKey(L"Ciemniejszy obraz tła zaznaczonej gry. 0%: tak jak dotąd.");
    case Id::glassy_tint: return trKey(L"Ciemne, neutralne albo w odcieniu okładki.");
    case Id::glassy_large_tiles: return trKey(L"Dwa razy większe okładki na liście gier.");
    case Id::glassy_title: return trKey(L"W środkowej karcie.");
    case Id::glassy_list_meta: return trKey(L"Pod tytułem każdej gry.");
    case Id::glassy_visualizer: return trKey(L"Słupki widma na prawej karcie, reagujące na muzykę gry.");
    case Id::glassy_video: return trKey(L"Zwiastun w prawej karcie zamiast w tle ekranu.");
    case Id::psfive_details: return trKey(L"Opis, informacje, zrzuty ekranu i podobne gry pod przyciskiem Graj.");
    case Id::psfive_summary: return trKey(L"Zdanie lub dwa o grze między jej logo a przyciskami Graj / …, jak na PS5.");
    case Id::home_tiles: return trKey(L"Kafle na początku albo końcu pierwszego rzędu. Jak w układzie: pływające skróty.");
    case Id::add_game_tile: return trKey(L"W pierwszym rzędzie; dodaje grę spoza sklepów.");
    case Id::stores_tile: case Id::screenshots_tile: case Id::music_tile: return trKey(L"W pierwszym rzędzie trybu TV.");
    case Id::glance_tile: return trKey(L"W pierwszym rzędzie trybu TV zamiast pływającego skrótu.");
    case Id::home_inside: return trKey(L"Kolekcja, konsola lub sklep pokaże gry w tym samym rzędzie, z kaflem powrotu, zamiast w bibliotece.");
    case Id::tv_scheme: return trKey(L"Ciemne, jasne albo takie jak w systemie.");
    case Id::ui_accent: return trKey(L"Przełączniki, suwaki, zaznaczenia i powiadomienia.");
    case Id::button_color: return trKey(L"Wypełnienie zaznaczonego przycisku. Kolor napisu dobiera się sam.");
    case Id::button_idle: return trKey(L"Tło przycisków bez zaznaczenia.");
    case Id::wallpaper_pick: return trKey(L"Widać ją tam, gdzie gra nie ma tła, a z opcją poniżej zawsze. Obraz lub wideo, także ze Steam Workshop.");
    case Id::wallpaper_tiles: return trKey(L"Ekran główny: kategorie XMB, Wszystkie, Glance, Asystent i gry bez tła.");
    case Id::wallpaper_menus: return trKey(L"Pod rozmytym szkłem Ustawień, Pobierania, Urządzeń, Glance i czatu.");
    case Id::wallpaper_artwork: return trKey(L"Przyciemniona za galerią zamiast czarnego tła.");
    case Id::theme_backdrop_preset: return trKey(L"Grafika gry w tle: jasna, wygaszona do koloru albo sama tapeta.");
    case Id::backdrop_fade: return trKey(L"Kierunek przyciemniania tła i wideo w układach Mist, PSFive, XMB i Snitch.");
    case Id::artwork_fit:
        return current == static_cast<int>(AppSettings::ArtworkFit::whole) ? trKey(L"Nic nie ucina. Brzeg obrazu wygasza się w tło.") :
               current == static_cast<int>(AppSettings::ArtworkFit::fill) ? trKey(L"Bez wygaszania. Boki obrazu mogą wyjść poza ekran.") :
                                                                             trKey(L"Wypełnia ekran, gdy ucina niewiele. Inaczej cały obraz z wygaszonym brzegiem.");
    case Id::artwork_zoom: return trKey(L"Gdy obraz nie wypełnia ekranu, powiększa go i przycina równo z obu stron.");
    case Id::wallpaper_upscale: return trKey(L"Tryb TV. Mniejsze tła powiększa AMD FSR 1, raz na obraz.");
    case Id::artwork_clarity: return trKey(L"Na ekranie głównym i w szczegółach gry. Wyżej: jaśniejszy obraz i lżejsze cienie.");
    case Id::hide_home_game_background: return trKey(L"We wszystkich układach, zamiast grafiki i wideo gry.");
    case Id::hide_details_game_background: return trKey(L"Zamiast grafiki i wideo gry.");
    case Id::theme_glass_preset: return trKey(L"Panele, menu i szuflady: pełne albo z rozmytym tłem.");
    case Id::glass: return trKey(L"Rozmycie pod oknami, menu, szufladami i Ustawieniami. 0%: pełne panele.");
    case Id::glass_colour: return trKey(L"Lekki kolor na oknach, menu i szufladach.");
    case Id::opacity: return trKey(L"Czarne tło pod listą znajomych i kolekcjami.");
    case Id::fade: return trKey(L"Jak daleko przyciemnienie sięga od krawędzi panelu.");
    case Id::background_grid: return trKey(L"Drobne kropki ukrywają niską rozdzielczość zwiastunów. 0%: wyłączona.");
    case Id::background_grid_style: return trKey(L"Kropki, linie albo kratka.");
    case Id::tv_corners: return trKey(L"Przyciski, okna, listy i pola. Okładki mają osobne ustawienie.");
    case Id::theme_focus_preset: return trKey(L"Zaznaczony kafel: sam obrys, obrys ze światłem albo mocna poświata.");
    case Id::accent: return trKey(L"Poświata i obramowanie zaznaczonej okładki.");
    case Id::console_colors: return trKey(L"Kolor platformy pod logo w rzędzie Emulacja. Wyłączone: ciemne tło.");
    case Id::tile_entrance: return trKey(L"Jak kafle pojawiają się na nowym ekranie trybu TV.");
    case Id::focus_gap: return trKey(L"Przerwa między ramką fokusu a krawędzią okładki.");
    case Id::glow_level: return trKey(L"Blask wokół obrysu zaznaczonej okładki. 0%: sam obrys.");
    case Id::glow_motion: return trKey(L"Pulsowanie: ramka jaśnieje i gaśnie. Wędrujący obrys: światło obiega ramkę.");
    case Id::cover_art_glow: return trKey(L"Kolory okładki rozlane za zaznaczonym kaflem.");
    case Id::glass_sweep: return trKey(L"Smuga światła na zaznaczonym kaflu, jak na PS5.");
    case Id::focus_spring: return trKey(L"Obrys przeskakuje sprężyście, jak na PS5.");
    case Id::theme_transition_mode: return trKey(L"Zmiana ekranu: od razu, płynnie albo z wygięciem jak na starym telewizorze.");
    case Id::details_mode: return trKey(L"Strona gry na całym ekranie albo w oknie nad ekranem głównym.");
    case Id::menu_dialog: return trKey(L"Gdzie pojawiają się opcje gry w trybie TV.");
    case Id::theme_hints_preset: return trKey(L"Przyciski w prawym dolnym rogu. Automatycznie: symbole aktywnego pada.");
    case Id::hint_style: return trKey(L"Wygląd klawiszy i przycisków pada. Muzealne są cienkie, w kształcie prawdziwych przycisków.");
    case Id::hint_size: return trKey(L"Podpowiedzi w prawym dolnym rogu ekranu.");
    case Id::show_battery: case Id::show_wifi: return trKey(L"W pasku podpowiedzi na ekranie głównym.");
    case Id::search_look: return trKey(L"Lista z podglądem albo duże okładki na całej szerokości.");
    case Id::panel_borders: return trKey(L"Wokół okien, menu i przewodnika.");
    case Id::panel_mode: return trKey(L"Dolny pasek i widżety osobno albo wszystko w jednym panelu z boku.");
    case Id::overlay_style: return trKey(L"Kółka albo szklany pasek z FPS. Tak samo wygląda nakładka w grze.");
    case Id::quick_bar_fold: return trKey(L"Powyżej sześciu ikon pozostałe są pod „Więcej”.");
#ifdef _WIN32
    case Id::guide_overlay: return trKey(L"Widżety, menu i ustawienia nad grą. Skróty wybierzesz w Ustawieniach → Tryb gry.");
#else
    case Id::guide_overlay: return trKey(L"Guide lub PS w trakcie gry pokazuje Launchme.");
#endif
    case Id::friends_bar: return trKey(L"Kto gra i kto jest dostępny, w małym panelu nad paskiem.");
    case Id::device_menu: return trKey(L"Małe nad paskiem albo na pełnym ekranie.");
    case Id::ui_sound: return trKey(L"Nawigacja, menu, uruchomienie gry i powiadomienia.");
    case Id::ui_sound_moves: return trKey(L"Ruch po listach, półkach i menu.");
    case Id::ui_sound_menus: return trKey(L"Menu kontekstowe, szybkie menu i Wstecz.");
    case Id::ui_sound_keys: return trKey(L"Litery, spacja, kasowanie i Gotowe.");
    case Id::ui_sound_jingles: return trKey(L"Krótkie melodie Launchme w trybie TV. Własny dźwięk startu ma pierwszeństwo.");
    case Id::boot_logo: return trKey(L"Logo Launchme z dźwiękiem zamiast wideo. Pominiesz je dowolnym przyciskiem.");
    case Id::boot_video_pick: return trKey(L"Krótki film przy starcie trybu TV: z SteamDeckRepo albo z dysku.");
    case Id::boot_video_random: return trKey(L"Spośród pobranych i dodanych z dysku.");
    case Id::boot_video_fill: return trKey(L"Dopasuj: cały kadr. Wypełnij: cały ekran.");
    case Id::launch_centre: return trKey(L"Co widać na środku, zanim gra się pokaże.");
    case Id::launch_status: return trKey(L"Logo i napis pod spodem.");
    case Id::emulation_launch_intro: return trKey(L"Wideo startowe konsoli przed grą z emulatora. Pominiesz je dowolnym przyciskiem.");
    case Id::exit_animation: return trKey(L"Jak znika obraz przy zamykaniu programu.");
    case Id::exit_color: return trKey(L"Kolor pionowej smugi światła przy zamykaniu programu.");
    default: return nullptr;
    }
}
}

std::vector<theme_ui::Option> Launcher::themeOptions(theme_ui::Tab tab, bool adv, bool desktop) {
    std::vector<theme_ui::Option> options;
    using theme_ui::Kind; using theme_ui::Look; using Option = theme_ui::Option;
    const auto toggle = [&](Id id, const wchar_t* title, bool on) {
        Option o; o.id = id; o.kind = Kind::toggle; o.title = tr(title); o.on = on;
        options.push_back(std::move(o));
    };
    const auto cards = [&](Id id, Look look, const wchar_t* title, int current, std::vector<theme_ui::Card> list) {
        Option o; o.id = id; o.kind = Kind::cards; o.look = look; o.title = tr(title);
        o.cards = std::move(list); o.current = std::clamp(current, 0, std::max(0, static_cast<int>(o.cards.size()) - 1));
        options.push_back(std::move(o));
    };
    const auto slider = [&](Id id, const wchar_t* title, float level, std::wstring value) {
        Option o; o.id = id; o.kind = Kind::slider; o.title = tr(title); o.level = std::clamp(level, 0.0f, 1.0f); o.value = std::move(value);
        options.push_back(std::move(o));
    };
    const auto action = [&](Id id, const wchar_t* title, std::wstring caption) {
        Option o; o.id = id; o.kind = Kind::action; o.title = tr(title); o.value = std::move(caption);
        options.push_back(std::move(o));
    };
    const auto fold = [&](const wchar_t* title, const wchar_t* note, bool open) {
        Option o; o.id = Id::theme_advanced; o.kind = Kind::fold; o.title = tr(title); o.note = note ? tr(note) : L""; o.on = open;
        options.push_back(std::move(o));
    };
    const auto names = [&](const auto& list, size_t count) {
        std::vector<theme_ui::Card> result;
        for (size_t i = 0; i < count; ++i) result.push_back({tr(list[i])});
        return result;
    };
    // A colour list: the presets and, when the current colour is none of them, it as "Własny".
    const auto colors = [&](Id id, const wchar_t* title, uint32_t current, const auto& values, const auto& labels) {
        std::vector<theme_ui::Card> list;
        int chosen = -1;
        for (size_t i = 0; i < values.size(); ++i) {
            list.push_back({tr(id == Id::exit_color ? labels[i] : settings_ui::accentName(labels[i], renderer_.light())), values[i]});
            if (values[i] == current) chosen = static_cast<int>(i);
        }
        if (chosen < 0) { wchar_t custom[32]{}; swprintf_s(custom, L"#%06X", current); list.push_back({custom, current}); chosen = static_cast<int>(list.size()) - 1; }
        cards(id, Look::swatch, title, chosen, std::move(list));
    };
    using HomeLayout = AppSettings::HomeLayout;
    const auto& s = settings_;
    const auto custom = [&] {
        auto& option = options.back();
        option.current = static_cast<int>(option.cards.size());
        option.cards.push_back({tr(L"Własny")});
    };
    const auto resetRow = [&](const wchar_t* title) { action(Id::layout_reset, title, tr(L"Przywróć")); };
    const auto nearValue = [](float a, float b) { return std::abs(a - b) < .001f; };
    switch (tab) {
    case theme_ui::Tab::looks: break; // Curated styles + Cofnij / Zapisz + user saved looks (first tab!).
    case theme_ui::Tab::layout: {
        cards(Id::home_layout, Look::layout, L"Układ trybu TV", std::min(static_cast<int>(s.home_layout), home_layout_count - 1), names(home_layouts, home_layout_count));
        if (homeTopFits()) {
            cards(Id::home_top, Look::top, L"Pasek u góry", static_cast<int>(s.home_top), names(home_tops, home_tops.size()));
            if (s.home_top == AppSettings::HomeTop::categories) {
                if (s.home_layout == HomeLayout::psfive) {
                    toggle(Id::psfive_category_tabs, L"Pasek kategorii", s.psfive_category_tabs);
                    if (!s.psfive_category_tabs) toggle(Id::home_tab_icons, L"Ikony zamiast nazw", s.home_tab_icons);
                } else if (s.home_layout == HomeLayout::metro) {
                    toggle(Id::metro_category_tabs, L"Pasek kategorii", s.metro_category_tabs);
                    if (!s.metro_category_tabs) toggle(Id::home_tab_icons, L"Ikony zamiast nazw", s.home_tab_icons);
                } else if (s.home_layout == HomeLayout::flix) {
                    toggle(Id::flix_category_tabs, L"Pasek kategorii", s.flix_category_tabs);
                }
            }
        }
        // Core layout options (the 2–4 choices that define the chosen dashboard).
        const auto layout_start = options.size();
        // XMB and Snitch have no rows to open one in; Blades always does (home_inside.cpp).
        if (s.home_layout != HomeLayout::xmb && s.home_layout != HomeLayout::snitch && s.home_layout != HomeLayout::blades && s.home_layout != HomeLayout::glassy)
            toggle(Id::home_inside, L"Otwieraj kolekcje na ekranie głównym", s.home_inside);
        if (s.home_layout == HomeLayout::shelves) {
            toggle(Id::mist_top, L"Kafle u góry", s.mist_top);
            if (!s.mist_top) {
                slider(Id::shelves_size, L"Rozmiar kafli", tileSizeLevel(s.shelves_size), std::to_wstring(s.shelves_size) + L"%");
                toggle(Id::shelves_posters, L"Pionowe plakaty", s.shelves_posters);
                toggle(Id::shelves_steam, L"Wygląd Steam", s.shelves_steam);
            } else {
                toggle(Id::mist_expand, L"Rozwiń zaznaczoną okładkę", s.mist_expand);
            }
        } else if (s.home_layout == HomeLayout::xmb) {
            slider(Id::xmb_size, L"Rozmiar kafli XMB", tileSizeLevel(s.xmb_size), std::to_wstring(s.xmb_size) + L"%");
            toggle(Id::xmb_posters, L"Pionowe plakaty", s.xmb_posters);
            toggle(Id::xmb_landscape, L"Poziome kafle", s.xmb_landscape);
        } else if (s.home_layout == HomeLayout::flix) {
            slider(Id::flix_size, L"Rozmiar kafli Flix", tileSizeLevel(s.flix_size), std::to_wstring(s.flix_size) + L"%");
            toggle(Id::flix_rail, L"Pasek boczny", s.flix_rail);
        } else if (s.home_layout == HomeLayout::metro) {
            toggle(Id::metro_3d, L"Efekt 3D", s.metro_3d);
            toggle(Id::metro_light, L"Jasny motyw", s.metro_light);
        } else if (s.home_layout == HomeLayout::psfive) {
            slider(Id::psfive_size, L"Rozmiar kafli PSFive", tileSizeLevel(s.psfive_size), std::to_wstring(s.psfive_size) + L"%");
            toggle(Id::psfive_details, L"Szczegóły pod rzędem", s.psfive_details);
            toggle(Id::psfive_summary, L"Krótki opis", s.psfive_summary);
        } else if (s.home_layout == HomeLayout::snitch) {
            toggle(Id::snitch_colour_icons, L"Kolorowe ikony", s.snitch_colour_icons);
        } else if (s.home_layout == HomeLayout::blades) {
            cards(Id::blades_shape, Look::place, L"Kształt zakładek", static_cast<int>(s.blade_shape), names(blade_shapes, blade_shapes.size()));
            cards(Id::blades_art, Look::place, L"Kształt grafik", static_cast<int>(s.blades_art), names(blade_arts, blade_arts.size()));
        } else if (s.home_layout == HomeLayout::showcase) {
            cards(Id::showcase_across, Look::showcase, L"Kierunek", s.showcase_across ? 1 : 0, names(showcase_ways, showcase_ways.size()));
            cards(Id::showcase_order, Look::showcase, L"Kolejność", static_cast<int>(s.showcase_order), names(showcase_orders, showcase_orders.size()));
            if (!s.showcase_across) toggle(Id::showcase_timeline, L"Oś czasu", s.showcase_timeline);
            if (consolePackPresent()) toggle(Id::showcase_consoles, L"Konsole 3D", s.showcase_consoles);
            else action(Id::showcase_pack, L"Konsole 3D", consolePackCaption());
            toggle(Id::box_scans, L"Skany pudełek", s.box_scans);
            cards(Id::showcase_ground, Look::showcase, L"Tło", static_cast<int>(showcaseGround()), names(showcase_grounds, showcase_grounds.size()));
            if (s.showcase_ground == AppSettings::ShowcaseGround::solid) {
                std::vector<theme_ui::Card> list;
                for (size_t i = 0; i < showcase_colours.size(); ++i)
                    list.push_back({tr(showcase_colours[i]), i == 0 ? 0x8A4B3Cu : i + 1 == showcase_colours.size() ? s.ui_accent_rgb : showcase_colour_values[i]});
                cards(Id::showcase_colour, Look::swatch, L"Kolor tła", static_cast<int>(s.showcase_colour), std::move(list));
            }
            cards(Id::showcase_letters, Look::showcase, L"Litery", static_cast<int>(s.showcase_letters), names(showcase_letters, showcase_letters.size()));
        } else if (s.home_layout == HomeLayout::glassy) {
            cards(Id::glassy_tint, Look::place, L"Odcień paneli", static_cast<int>(s.glassy_tint), names(glassy_tints, glassy_tints.size()));
            toggle(Id::glassy_large_tiles, L"Duże kafle", s.glassy_large_tiles);
            toggle(Id::glassy_video, L"Zwiastuny w karcie logo", s.glassy_video);
        } else if (s.home_layout == HomeLayout::strips) {
            toggle(Id::strips_slanted, L"Ukośne pasy", s.strips_slanted);
        }
        if (options.size() > layout_start) options[layout_start].section = tr(L"Opcje układu");
        fold(L"Więcej opcji układu", L"Szczegóły układu i dodatkowe kafle", adv);
        if (adv) {
            const auto extra_start = options.size();
            if (s.home_layout == HomeLayout::shelves) {
                if (!s.mist_top) {
                    slider(Id::shelves_lift, L"Wysokość rzędu", liftLevel(s.shelves_lift), L"+" + std::to_wstring(s.shelves_lift) + L"%");
                    toggle(Id::show_categories, L"Kategorie zawsze widoczne", s.show_categories);
                    toggle(Id::shelves_logo_center, L"Logo na środku", s.shelves_logo_center);
                } else {
                    toggle(Id::mist_compact, L"Mniejsze odstępy", s.mist_compact);
                }
                toggle(Id::shelves_hero_facts, L"Informacje pod logo", s.shelves_hero_facts);
                if (s.shelves_hero_facts) toggle(Id::shelves_achievements, L"Procent osiągnięć", s.shelves_achievements);
                toggle(Id::mist_summary, L"Opis gry pod logo", s.mist_summary);
                toggle(Id::mist_text, L"Tekst zamiast logo", s.mist_text);
                toggle(Id::shelves_category_all, L"Kafel „Wszystkie” w rzędach", s.shelves_category_all);
            } else if (s.home_layout == HomeLayout::xmb) {
                toggle(Id::xmb_recent_icon, L"„Ostatnio grane” jako ikona", s.xmb_recent_icon);
                toggle(Id::xmb_favorites_icon, L"„Ulubione” jako ikona gwiazdki", s.xmb_favorites_icon);
                toggle(Id::xmb_title_glow, L"Pulsująca poświata tytułu", s.xmb_title_glow);
                const wchar_t* labels[] = {trKey(L"Nazwa platformy"), trKey(L"Logo platformy"), trKey(L"Pasek osiągnięć")};
                cards(Id::xmb_achievements, Look::text, L"Pod tytułem gry", s.xmb_achievements ? 2 : int(s.xmb_platform_badge), names(labels, 3));
                toggle(Id::xmb_icons_only, L"Przygaszone ikony", s.xmb_icons_only);
                for (const auto& opt : layout_options::switches)
                    if (layout_options::visible(opt, s)) toggle(opt.id, opt.label, s.*opt.field);
            } else if (s.home_layout == HomeLayout::flix) {
                const wchar_t* fields[] = {trKey(L"Brak"), trKey(L"Czas gry"), trKey(L"Ostatnio grane"), trKey(L"Rok"),
                    trKey(L"Platforma"), trKey(L"Ocena"), trKey(L"Osiągnięcia")};
                const wchar_t* slots[] = {trKey(L"Informacja 1"), trKey(L"Informacja 2"), trKey(L"Informacja 3"), trKey(L"Informacja 4")};
                for (int i = 0; i < 4; ++i)
                    cards(static_cast<Id>(static_cast<int>(Id::flix_field1) + i), Look::text, slots[i], s.flix_fields[i], names(fields, 7));
                const wchar_t* summary[] = {trKey(L"Brak"), trKey(L"Opis gry"), trKey(L"Gdzie skończyłeś")};
                cards(Id::flix_summary, Look::text, L"Tekst pod logo", s.flix_summary, names(summary, 3));
                toggle(Id::flix_category_all, L"Kafel „Wszystkie” w rzędach", s.flix_category_all);
            } else if (s.home_layout == HomeLayout::metro) {
                toggle(Id::metro_title_corner, L"Tytuł w lewym dolnym rogu", s.metro_title_corner);
            } else if (s.home_layout == HomeLayout::psfive) {
                toggle(Id::psfive_clock, L"Zegar", s.psfive_clock);
                slider(Id::psfive_dim, L"Przyciemnienie tła", s.psfive_dim, percent(s.psfive_dim));
                for (const auto& opt : layout_options::switches)
                    if (layout_options::visible(opt, s)) toggle(opt.id, opt.label, s.*opt.field);
            } else if (s.home_layout == HomeLayout::glassy) {
                slider(Id::glassy_dim, L"Przyciemnienie tła", s.glassy_dim, percent(s.glassy_dim));
                toggle(Id::glassy_title, L"Tytuł pod okładką", s.glassy_title);
                toggle(Id::glassy_list_meta, L"Platforma i rok na liście", s.glassy_list_meta);
                toggle(Id::glassy_visualizer, L"Visualizer muzyki", s.glassy_visualizer);
                toggle(Id::glassy_clock, L"Zegar", s.glassy_clock);
            } else if (s.home_layout == HomeLayout::blades) {
                for (const auto& opt : layout_options::switches)
                    if (layout_options::visible(opt, s)) {
                        toggle(opt.id, opt.label, s.*opt.field);
                        if (opt.section) options.back().section = tr(opt.section);
                    }
            }
            if (options.size() > extra_start && options[extra_start].section.empty())
                options[extra_start].section = tr(L"Zaawansowane");
            if (s.home_layout != HomeLayout::glassy) {
                cards(Id::home_tiles, Look::place, L"Kafle Wszystkie, Glance i Asystent", static_cast<int>(s.home_tiles),
                      {{tr(placeName(0))}, {tr(placeName(1))}, {tr(placeName(2))}});
                options.back().section = tr(L"Dodatkowe kafle");
                toggle(Id::add_game_tile, L"Kafel „Dodaj grę”", s.add_game_tile);
                toggle(Id::stores_tile, L"Kafel „Sklepy”", s.stores_tile);
                toggle(Id::screenshots_tile, L"Kafel „Zrzuty ekranu”", s.screenshots_tile);
                if (s.glance && !s.handheld_mode) toggle(Id::glance_tile, L"Kafel „Glance”", s.glance_tile);
                toggle(Id::music_tile, L"Kafel „Muzyka”", s.music_tile);
            }
        }
        resetRow(L"Przywróć ustawienia tego układu");
        break;
    }
    case theme_ui::Tab::backdrop: { // Merged Background & Colours: calm essentials first, fine sliders in Zaawansowane.
        cards(Id::tv_scheme, Look::scheme, L"Kolory trybu TV", static_cast<int>(s.tv_scheme), names(schemes, schemes.size()));
        colors(Id::ui_accent, L"Kolor akcentu", s.ui_accent_rgb, ui_accents, ui_accent_names);
        {
            std::vector<theme_ui::Card> list;
            int chosen = 0;
            for (size_t i = 0; i < fonts.size(); ++i) { list.push_back({fonts[i]}); if (s.font_family == fonts[i]) chosen = static_cast<int>(i); }
            cards(Id::font, Look::font, L"Czcionka", chosen, std::move(list));
            options.back().section = tr(L"Czcionki");
            cards(Id::tv_text, Look::text_size, L"Wielkość tekstu", std::clamp(s.tv_text, 0, 2), names(tv_text_sizes, tv_text_sizes.size()));
        }
        if (!desktop) {
            action(Id::wallpaper_pick, L"Tapeta", wallpaperLabel());
            options.back().section = tr(L"Tło i szkło");
            options.back().trash = s.wallpaper != AppSettings::WallpaperKind::none;
            // Beside the picker: a wallpaper chosen there stays behind the games' own pictures until one of these is on.
            toggle(Id::hide_home_game_background, L"Moja tapeta na ekranie głównym i w bibliotece", s.hide_home_game_background);
            toggle(Id::hide_details_game_background, L"Moja tapeta w szczegółach gry", s.hide_details_game_background);
            const int bg_preset = (s.hide_home_game_background && s.hide_details_game_background) ? 2 : s.artwork_clarity >= 0.62f ? 0 : 1;
            cards(Id::theme_backdrop_preset, Look::backdrop_style, L"Styl tła gry", bg_preset, {{tr(L"Pełne tło")}, {tr(L"Wygaszone")}, {tr(L"Tylko tapeta")}});
            if (s.hide_home_game_background != s.hide_details_game_background ||
                (bg_preset != 2 && !nearValue(s.artwork_clarity, bg_preset ? .45f : .78f))) custom();
            if (bg_preset == 1 && !s.hide_home_game_background)
                cards(Id::backdrop_fade, Look::fade, L"Wygaszanie tła", static_cast<int>(s.backdrop_fade), names(backdrop_fades, backdrop_fades.size()));
            if (bg_preset != 2) {
                cards(Id::artwork_fit, Look::backdrop, L"Dopasowanie tła gry", static_cast<int>(s.artwork_fit), names(artwork_fits, artwork_fits.size()));
                if (s.artwork_fit == AppSettings::ArtworkFit::automatic)
                    slider(Id::artwork_zoom, L"Powiększenie tła", artworkZoomLevel(s.artwork_zoom), std::to_wstring(s.artwork_zoom) + L"%");
            }
            toggle(Id::wallpaper_upscale, L"Wyostrzanie teł (FSR 1)", s.wallpaper_upscale);
        }
        const int glass_preset = s.glass < 0.15f ? 0 : s.glass >= 0.82f ? 2 : 1;
        cards(Id::theme_glass_preset, Look::glass_preset, L"Styl szkła", glass_preset, {{tr(L"Płaskie")}, {tr(L"Szklane")}, {tr(L"Mocne szkło")}});
        if (!nearValue(s.glass, glass_preset == 0 ? 0.f : glass_preset == 1 ? .65f : .95f) ||
            !nearValue(s.drawer.opacity, glass_preset == 0 ? .94f : glass_preset == 1 ? .80f : .62f) ||
            !nearValue(s.drawer.fade_fraction, glass_preset == 0 ? .18f : glass_preset == 1 ? .30f : .42f)) custom();
        if (desktop) options.back().section = tr(L"Tło i szkło");
        fold(L"Zaawansowane", L"Kolory przycisków, tło gier, szkło i siatka", adv);
        if (adv) {
            colors(Id::button_color, L"Kolor przycisków", s.button_rgb, button_colors, button_color_names);
            options.back().section = tr(L"Kolory szczegółowe");
            cards(Id::button_idle, Look::idle, L"Pozostałe przyciski", static_cast<int>(s.button_idle), {{tr(idleName(0))}, {tr(idleName(1))}, {tr(idleName(2))}});
            if (!desktop) {
                if (!s.hide_home_game_background || !s.hide_details_game_background) {
                    slider(Id::artwork_clarity, L"Wyrazistość tła gry", s.artwork_clarity, percent(s.artwork_clarity));
                    options.back().section = tr(L"Tła gier");
                }
                if (s.wallpaper != AppSettings::WallpaperKind::none) {
                    toggle(Id::wallpaper_tiles, L"Pod kategoriami i kaflami bez grafiki", s.wallpaper_tiles);
                    options.back().section = tr(L"Gdzie wyświetlać tapetę");
                    toggle(Id::wallpaper_menus, L"W Ustawieniach i menu", s.wallpaper_menus);
                    toggle(Id::wallpaper_artwork, L"W „Zmień grafikę”", s.wallpaper_artwork);
                }
            }
            slider(Id::glass, L"Efekt szkła", s.glass, percent(s.glass));
            options.back().section = tr(L"Szkło i siatka");
            if (s.glass > 0.01f) {
                colors(Id::glass_colour, L"Odcień szkła", s.glass_rgb, glass_colours, glass_colour_names);
                if (s.glass_rgb) slider(Id::glass_colour_level, L"Siła odcienia", s.glass_rgb_level, percent(s.glass_rgb_level));
            }
            slider(Id::opacity, L"Krycie tła", s.drawer.opacity / 0.98f, percent(s.drawer.opacity));
            slider(Id::fade, L"Szerokość zanikania", (s.drawer.fade_fraction - 0.06f) / 0.69f, percent(s.drawer.fade_fraction));
            slider(Id::background_grid, L"Siatka na tle", s.background_grid, percent(s.background_grid));
            {
                std::vector<theme_ui::Card> patterns{{tr(L"Brak")}};
                for (const auto* name : grid_styles) patterns.push_back({tr(name)});
                cards(Id::background_grid_style, Look::grid, L"Wzór siatki tła wideo", s.background_grid <= 0.001f ? 0 : static_cast<int>(s.background_grid_style) + 1, std::move(patterns));
            }
        }
        resetRow(L"Przywróć ustawienia tła i kolorów");
        break;
    }
    case theme_ui::Tab::tiles: {
        cards(Id::tile_shape, Look::shape, L"Kształt kafli", static_cast<int>(s.tile_shape), names(tile_shapes, tile_shapes.size()));
        const int focus_preset = (s.glow_level < 0.05f && !s.cover_art_glow && !s.glass_sweep) ? 0
                               : (s.cover_art_glow || s.glow_level >= 1.15f) ? 2 : 1;
        cards(Id::theme_focus_preset, Look::focus_preset, L"Styl fokusu", focus_preset, {{tr(L"Czysty")}, {tr(L"Konsolowy")}, {tr(L"Neonowy")}});
        const bool animated = focus_preset != 0 && !s.less_motion;
        if (!nearValue(s.glow_level, .7f * focus_preset) || s.cover_art_glow != (focus_preset == 2) ||
            s.glow_pulse != (animated && focus_preset == 2) || s.glow_trace != (animated && focus_preset == 1) ||
            s.glass_sweep != animated || s.focus_spring != animated) custom();
        colors(Id::accent, L"Kolor akcentu okładek", s.cover_accent_rgb, accents, accent_names);
        toggle(Id::console_colors, L"Kolorowe kafle konsol", s.console_colors);
        if (desktop) {
            toggle(Id::desktop_platform_badges, L"Ikona platformy na okładkach", s.desktop_platform_badges);
            toggle(Id::desktop_gray_uninstalled, L"Niezainstalowane w czerni i bieli", s.desktop_gray_uninstalled);
            toggle(Id::desktop_poster_glow, L"Kolorowy obrys i poświata", s.desktop_poster_glow);
        }
        fold(L"Zaawansowane", L"Poświata, obrys i pojawianie się kafli", adv);
        if (adv) {
            cards(Id::tile_entrance, Look::entrance, L"Pojawianie się kafli", static_cast<int>(s.tile_entrance),
                  {{tr(entranceName(0))}, {tr(entranceName(1))}, {tr(entranceName(2))}});
            options.back().section = tr(L"Poświata i fokus");
            cards(Id::focus_gap, Look::gap, L"Odstęp obrysu od grafiki", static_cast<int>(s.focus_gap), {{tr(gapName(0))}, {tr(gapName(1))}, {tr(gapName(2))}});
            slider(Id::glow_level, L"Poświata", s.glow_level / 2.0f, percent(s.glow_level));
            cards(Id::glow_motion, Look::motion, L"Animacja poświaty", s.glow_pulse ? 1 : s.glow_trace ? 2 : 0,
                  {{tr(motionName(0))}, {tr(motionName(1))}, {tr(motionName(2))}});
            toggle(Id::cover_art_glow, L"Poświata z okładki", s.cover_art_glow);
            toggle(Id::glass_sweep, L"Szklany błysk", s.glass_sweep);
            toggle(Id::focus_spring, L"Sprężysty obrys fokusu", s.focus_spring);
        }
        resetRow(L"Przywróć ustawienia kafli");
        break;
    }
    case theme_ui::Tab::screens: {
        cards(Id::tv_corners, Look::corners, L"Rogi w trybie TV", s.tv_square ? 1 : 0, names(corner_shapes, corner_shapes.size()));
        const int trans_mode = !s.screen_transitions ? 0 : (s.screen_bend && !desktop) ? 2 : 1;
        if (!desktop) {
            cards(Id::theme_transition_mode, Look::transition_mode, L"Przejścia ekranów", trans_mode, {{tr(L"Wyłączone")}, {tr(L"Płynne")}, {tr(L"Wygięte")}});
            cards(Id::details_mode, Look::details, L"Szczegóły gry", s.details_window ? 1 : 0, {{tr(L"Cała strona")}, {tr(L"W oknie")}});
            cards(Id::menu_dialog, Look::menu, L"Menu gry", menuLook(), names(menu_looks, menu_looks.size()));
            cards(Id::search_look, Look::finder, L"Układ wyszukiwarki", static_cast<int>(s.search_look), names(search_looks, search_looks.size()));
            cards(Id::search_art, Look::art, L"Grafiki w wyszukiwarce", static_cast<int>(s.search_art), {{tr(artName(0))}, {tr(artName(1))}, {tr(artName(2))}});
            const int hints_preset = !s.input_hints ? 0 : s.hints_clean ? 1 : 2;
            cards(Id::theme_hints_preset, Look::hint, L"Podpowiedzi przycisków", hints_preset, {{tr(L"Wyłączone")}, {tr(L"Minimalne")}, {tr(L"Z tłem")}});
            options.back().section = tr(L"Podpowiedzi");
            if (s.input_hints) {
                cards(Id::input_hints, Look::hint, L"Symbole pada", static_cast<int>(s.hint_glyphs), names(hint_glyph_styles, hint_glyph_styles.size()));
                cards(Id::hint_style, Look::hint, L"Wygląd podpowiedzi", static_cast<int>(s.hint_style), names(hint_styles, hint_styles.size()));
                if (s.hint_style != AppSettings::HintStyle::solid && s.hint_style != AppSettings::HintStyle::outline) // Those are always in colour.
                    toggle(Id::hint_colors, L"Kolorowe przyciski pada", s.hint_colors);
                cards(Id::hint_size, Look::text_size, L"Rozmiar podpowiedzi", s.hint_size, names(hint_sizes, hint_sizes.size()));
            }
            if (device_battery_) {
                toggle(Id::show_battery, L"Stan baterii", s.show_battery);
                toggle(Id::show_wifi, L"Zasięg Wi-Fi", s.show_wifi);
            }
        } else {
            toggle(Id::screen_transitions, L"Animacje przejść ekranów", s.screen_transitions);
            cards(Id::search_art, Look::art, L"Grafiki w wyszukiwarce", static_cast<int>(s.search_art), {{tr(artName(0))}, {tr(artName(1))}, {tr(artName(2))}});
        }
        fold(L"Zaawansowane", crt_filter::available && !desktop ? L"Ramki okien i filtr CRT" : L"Ramki okien", adv);
        if (adv) {
            toggle(Id::panel_borders, L"Ramki okien", s.panel_borders);
            if (crt_filter::available && !desktop) {
                toggle(Id::crt, L"Filtr CRT", s.crt);
                options.back().section = tr(L"Efekty obrazu");
                if (s.crt) {
                    cards(Id::crt_mask, Look::text, L"Rodzaj filtra CRT", s.crt_mask, names(crt_view::mask_names, crt_view::mask_count));
                    slider(Id::crt_warp_x, L"Wygięcie ekranu w poziomie", s.crt_warp_x, percent(s.crt_warp_x));
                    slider(Id::crt_warp_y, L"Wygięcie ekranu w pionie", s.crt_warp_y, percent(s.crt_warp_y));
                    slider(Id::crt_scanlines, L"Linie skanowania", s.crt_scanlines, percent(s.crt_scanlines));
                    if (s.crt_mask != 0) slider(Id::crt_mask_level, L"Intensywność maski", s.crt_mask_level, percent(s.crt_mask_level));
                    slider(Id::crt_glow, L"Poświata ekranu", s.crt_glow, percent(s.crt_glow));
                    slider(Id::crt_phosphor, L"Fosfor (powidok)", s.crt_phosphor, percent(s.crt_phosphor));
                }
            }
        }
        resetRow(L"Przywróć ustawienia ekranów");
        break;
    }
    case theme_ui::Tab::bar: // Panel: mode picker + Guide overlay on top; individual bottom-bar toggles tucked under fold.
        cards(Id::panel_mode, Look::panel, L"Pasek i widżety", s.panel_combined ? 0 : 1, {{tr(L"Razem w panelu")}, {tr(L"Osobno")}});
        if (!s.panel_combined) {
            cards(Id::overlay_style, Look::overlay, L"Styl paska", static_cast<int>(s.overlay_style), names(overlay_styles, overlay_styles.size()));
            toggle(Id::quick_bar_fold, L"Zwijaj dolny pasek", s.quick_bar_fold);
        }
#ifndef _WIN32
        toggle(Id::guide_overlay, L"Guide wraca z gry", s.guide_overlay);
        options.back().section = tr(L"Nakładka w grze");
#else
        toggle(Id::guide_overlay, L"Nakładka w grze", s.guide_overlay);
        options.back().section = tr(L"Nakładka w grze");
#endif
        if (!s.panel_combined) {
            fold(L"Elementy dolnego paska", L"Ikony na pasku i menu urządzeń", adv);
            if (adv) {
                toggle(Id::quick_bar_store, L"Sklepy", (s.quick_bar_mask & quick_menu::bar_item::store) != 0);
                options.back().section = tr(L"Elementy paska");
                toggle(Id::quick_bar_downloads, L"Pobierania", (s.quick_bar_mask & quick_menu::bar_item::downloads) != 0);
                toggle(Id::screenshots_bar, L"Zrzuty ekranu", s.screenshots_bar);
                toggle(Id::quick_bar_controllers, L"Kontrolery", (s.quick_bar_mask & quick_menu::bar_item::controllers) != 0);
                toggle(Id::quick_bar_audio, L"Dźwięk", (s.quick_bar_mask & quick_menu::bar_item::audio) != 0);
                toggle(Id::music_bar, L"Muzyka", s.music_bar);
                toggle(Id::friends_bar, L"Znajomi", s.friends_bar);
                toggle(Id::quick_bar_widgets, L"Widżety", (s.quick_bar_mask & quick_menu::bar_item::widgets) != 0);
                cards(Id::device_menu, Look::text, L"Menu kontrolerów i dźwięku", static_cast<int>(s.device_menu), names(device_menus, device_menus.size()));
            }
        }
        resetRow(L"Przywróć ustawienia panelu");
        break;
    case theme_ui::Tab::audio: { // How it sounds; the volumes and moments are in Ustawienia → Dźwięk.
        if (!categoryOpen(static_cast<int>(settings_ui::Category::audio))) break;
        std::vector<theme_ui::Card> sounds;
        for (const auto id : ui_sound_choices) sounds.push_back({tr(ui_sounds[id].name)});
        int current = s.ui_sound == ui_sound_none ? 0 : 1;
        for (const auto& pack : ui_sound_packs_) {
            if (s.ui_sound != ui_sound_none && pack == s.ui_sound_pack) current = static_cast<int>(sounds.size());
            sounds.push_back({pack});
        }
        cards(Id::ui_sound, Look::waveform, L"Zestaw dźwięków", current, std::move(sounds));
        options.back().section = tr(L"Dźwięki interfejsu");
        std::vector<theme_ui::Card> tracks;
        for (const auto& track : music_themes) tracks.push_back({tr(track.name)});
        int selected = s.music_theme;
        for (const auto& file : sound_files_) {
            if (file == s.music_file) selected = static_cast<int>(tracks.size());
            tracks.push_back({file});
        }
        if (!s.music_path.empty() || (!s.music_file.empty() &&
            std::find(sound_files_.begin(), sound_files_.end(), s.music_file) == sound_files_.end())) {
            selected = static_cast<int>(tracks.size());
            tracks.push_back({s.music_path.empty() ? s.music_file : s.music_path.filename().wstring()});
        }
        cards(Id::music_theme, Look::waveform, L"Motyw muzyczny", selected, std::move(tracks));
        options.back().section = tr(L"Muzyka w tle");
        action(Id::theme_music_file, L"Wybierz plik muzyki", tr(L"Własny plik…"));
        resetRow(L"Przywróć ustawienia dźwięku");
        break;
    }
    case theme_ui::Tab::startup: {
        if (!desktop) {
            toggle(Id::boot_logo, L"Animowane logo na start", s.boot_logo);
            const bool any_stored = hasStoredBootVideos();
            const bool active_video = (!s.boot_video_file.empty() && any_stored) || (s.boot_video_random && any_stored);
            action(Id::boot_video_pick, L"Wideo startowe", bootVideoLabel(true));
            options.back().trash = !s.boot_video_file.empty() || s.boot_video_random;
            if (any_stored) toggle(Id::boot_video_random, L"Losuj przy uruchomieniu", s.boot_video_random);
            if (active_video) {
                cards(Id::boot_video_fill, Look::text, L"Kadr wideo startowego", s.boot_video_fill ? 1 : 0,
                      names(boot_video_fits, boot_video_fits.size()));
                action(Id::boot_video_preview, L"Podgląd wideo", tr(L"Odtwórz"));
            }
        }
        cards(Id::launch_centre, Look::text, L"Ekran ładowania gry", static_cast<int>(s.launch_centre), names(launch_centres, launch_centres.size()));
        options.back().section = tr(L"Animacje");
        toggle(Id::launch_status, L"Postęp ładowania gry", s.launch_status);
        toggle(Id::emulation_launch_intro, L"Intro startowe emulacji", s.emulation_launch_intro);
        cards(Id::exit_animation, Look::text, L"Animacja wyłączenia", s.exit_animation ? 1 + static_cast<int>(s.exit_style) : 0, names(exit_styles, exit_styles.size()));
        if (s.exit_animation && s.exit_style == AppSettings::ExitStyle::trail) colors(Id::exit_color, L"Kolor animacji wyłączenia", s.exit_color_rgb, exit_colors, exit_color_names);
        resetRow(L"Przywróć ustawienia rozruchu");
        break;
    }
    }
    if (s.less_motion) for (auto& option : options) {
        switch (option.id) {
        case Id::theme_transition_mode: case Id::screen_transitions: case Id::glow_motion:
        case Id::glass_sweep: case Id::focus_spring: case Id::tile_entrance: case Id::boot_logo:
            option.locked = true;
            option.note = tr(L"Mniej ruchu");
            break;
        default: break;
        }
    }
    for (auto& option : options)
        if (const auto* help = themeHelp(option.id, option.current)) option.help = tr(help);
    return options;
}

// "Przywróć ustawienia…" at the end of a tab: everything the tab shows, folded or not. Mniej ruchu keeps what it
// turned off, and gives the defaults back once it is off.
void Launcher::themeResetTab() {
    const auto tab = theme_.current();
    const bool reduced = settings_.less_motion != 0;
    if (reduced) setLessMotion(false);
    const AppSettings defaults{};
    auto& s = settings_;
    if (tab == theme_ui::Tab::backdrop) {
        s.tv_scheme = defaults.tv_scheme;
        s.ui_accent_rgb = defaults.ui_accent_rgb;
        s.button_rgb = defaults.button_rgb;
        s.button_idle = defaults.button_idle;
        s.font_family = defaults.font_family;
        s.tv_text = defaults.tv_text;
        renderer_.setTextSize(s.tv_text);
        s.wallpaper = defaults.wallpaper;
        s.wallpaper_file.clear();
        s.wallpaper_id = defaults.wallpaper_id;
        s.wallpaper_tiles = defaults.wallpaper_tiles;
        s.wallpaper_menus = defaults.wallpaper_menus;
        s.wallpaper_artwork = defaults.wallpaper_artwork;
        s.hide_home_game_background = defaults.hide_home_game_background;
        s.hide_details_game_background = defaults.hide_details_game_background;
        s.artwork_fit = defaults.artwork_fit;
        s.artwork_zoom = defaults.artwork_zoom;
        s.artwork_clarity = defaults.artwork_clarity;
        s.wallpaper_upscale = defaults.wallpaper_upscale;
        renderer_.setWallpaperUpscale(s.wallpaper_upscale);
        s.backdrop_fade = defaults.backdrop_fade;
        s.glass = defaults.glass;
        s.glass_rgb = defaults.glass_rgb;
        s.glass_rgb_level = defaults.glass_rgb_level;
        s.drawer.opacity = defaults.drawer.opacity;
        s.drawer.fade_fraction = defaults.drawer.fade_fraction;
        s.background_grid = defaults.background_grid;
        s.background_grid_style = defaults.background_grid_style;
        applyWallpaper();
    } else if (tab == theme_ui::Tab::tiles) {
        s.tile_shape = defaults.tile_shape;
        s.cover_accent_rgb = defaults.cover_accent_rgb;
        s.glow_level = defaults.glow_level;
        s.cover_art_glow = defaults.cover_art_glow;
        s.focus_gap = defaults.focus_gap;
        s.console_colors = defaults.console_colors;
        s.glow_pulse = defaults.glow_pulse;
        s.glow_trace = defaults.glow_trace;
        s.glass_sweep = defaults.glass_sweep;
        s.focus_spring = defaults.focus_spring;
        s.tile_entrance = defaults.tile_entrance;
    } else if (tab == theme_ui::Tab::screens) {
        s.tv_square = defaults.tv_square;
        s.screen_transitions = defaults.screen_transitions;
        s.screen_bend = defaults.screen_bend;
        s.details_window = defaults.details_window;
        s.menu_dialog = defaults.menu_dialog;
        s.menu_side = defaults.menu_side;
        s.input_hints = defaults.input_hints;
        s.hints_clean = defaults.hints_clean;
        s.hint_glyphs = defaults.hint_glyphs;
        s.hint_colors = defaults.hint_colors;
        s.hint_style = defaults.hint_style;
        s.hint_size = defaults.hint_size;
        s.show_battery = defaults.show_battery;
        s.show_wifi = defaults.show_wifi;
        device_status_at_ = 0;
        s.search_look = defaults.search_look;
        s.search_art = defaults.search_art;
        s.panel_borders = defaults.panel_borders;
        s.crt = defaults.crt;
        s.crt_mask = defaults.crt_mask;
        s.crt_warp_x = defaults.crt_warp_x;
        s.crt_warp_y = defaults.crt_warp_y;
        s.crt_mask_level = defaults.crt_mask_level;
        s.crt_scanlines = defaults.crt_scanlines;
        s.crt_glow = defaults.crt_glow;
        s.crt_phosphor = defaults.crt_phosphor;
    } else if (tab == theme_ui::Tab::bar) {
        s.panel_combined = defaults.panel_combined;
        s.handheld_panel = false;
        s.overlay_style = defaults.overlay_style;
        s.quick_bar_fold = defaults.quick_bar_fold;
        s.quick_bar_mask = defaults.quick_bar_mask;
        s.screenshots_bar = defaults.screenshots_bar;
        s.music_bar = defaults.music_bar;
        s.friends_bar = defaults.friends_bar;
        s.device_menu = defaults.device_menu;
        if (s.guide_overlay != defaults.guide_overlay) settingsToggle(Row{Id::guide_overlay, Control::toggle, {}, {}}); // It has a hook to put up or take down.
    } else if (tab == theme_ui::Tab::startup) {
        s.boot_logo = defaults.boot_logo;
        s.boot_video_file.clear();
        s.boot_video_id = defaults.boot_video_id;
        s.boot_video_title.clear();
        s.boot_video_random = defaults.boot_video_random;
        s.boot_video_fill = defaults.boot_video_fill;
        s.launch_centre = defaults.launch_centre;
        s.launch_status = defaults.launch_status;
        s.emulation_launch_intro = defaults.emulation_launch_intro;
        s.exit_animation = defaults.exit_animation;
        s.exit_style = defaults.exit_style;
        s.exit_color_rgb = defaults.exit_color_rgb;
    } else if (tab == theme_ui::Tab::audio) {
        s.ui_sound = defaults.ui_sound;
        s.ui_sound_pack.clear();
        s.music_theme = defaults.music_theme;
        s.music_file.clear();
        s.music_path.clear();
        applyUiSounds();
        requestMusic();
        requestSound(SoundCue::navigation, s.ui_sound, true);
    } else layout_options::reset(s);
    if (reduced) setLessMotion(true);
}
