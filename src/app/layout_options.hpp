#pragma once
#include "../platform/user_config.hpp"
#include "../ui/settings_view.hpp"

// Shared by Settings and the live Theme Studio. Only reset options owned by this layout.
namespace layout_options {
using Home = AppSettings::HomeLayout;
using Id = settings_ui::Id;
struct Switch {
    Home home;
    Id id;
    bool AppSettings::*field;
    const wchar_t* label;
    const wchar_t* help;
    const wchar_t* section = nullptr; // A heading over this one and those after it.
};
inline constexpr Switch switches[]{
    {Home::shelves, Id::mist_top, &AppSettings::mist_top, trKey(L"Kafle u góry"),
        trKey(L"Tytuł i informacje pod rzędem gier. Kategorie zmieniasz przyciskami LB i RB.")},
    {Home::shelves, Id::mist_expand, &AppSettings::mist_expand, trKey(L"Rozwiń zaznaczoną okładkę"),
        trKey(L"Gdy jest dostępny baner, zaznaczony plakat rozszerza się w poziomie.")},
    {Home::shelves, Id::mist_text, &AppSettings::mist_text, trKey(L"Tekst zamiast logo"),
        trKey(L"Zawsze pokazuj tytuł gry jako tekst.")},
    {Home::shelves, Id::mist_compact, &AppSettings::mist_compact, trKey(L"Mniejsze odstępy"),
        trKey(L"Zbliż kafle w górnym rzędzie.")},
    {Home::shelves, Id::mist_summary, &AppSettings::mist_summary, trKey(L"Opis gry pod logo"),
        trKey(L"Krótki opis ze sklepu pod logo i informacjami.")},
    {Home::shelves, Id::shelves_logo_center, &AppSettings::shelves_logo_center, trKey(L"Logo na środku"),
        trKey(L"Logo i informacje o grze na środku ekranu zamiast po lewej.")},
    {Home::xmb, Id::xmb_text, &AppSettings::xmb_text, trKey(L"Tekst zamiast logo"),
        trKey(L"Pokaż nazwę gry bez dodatkowego logo w rogu.")},
    {Home::xmb, Id::xmb_lower, &AppSettings::xmb_lower, trKey(L"Obniż rząd"),
        trKey(L"Przesuń rząd kafli w dół.")},
    {Home::xmb, Id::xmb_compact, &AppSettings::xmb_compact, trKey(L"Mniejsze odstępy"),
        trKey(L"Zbliż kafle w górnym rzędzie.")},
    {Home::xmb, Id::xmb_hide_meta, &AppSettings::xmb_hide_meta, trKey(L"Ukryj platformę"),
        trKey(L"Pozostaw tytuł gry bez oznaczenia platformy.")},
    {Home::psfive, Id::psfive_text, &AppSettings::psfive_text, trKey(L"Tekst zamiast logo"),
        trKey(L"Zawsze pokazuj tytuł gry jako tekst.")},
    {Home::psfive, Id::psfive_lower, &AppSettings::psfive_lower, trKey(L"Obniż rząd"),
        trKey(L"Przesuń rząd kafli w dół.")},
    {Home::psfive, Id::psfive_compact, &AppSettings::psfive_compact, trKey(L"Mniejsze odstępy"),
        trKey(L"Zbliż kafle w górnym rzędzie.")},
    {Home::psfive, Id::psfive_hide_meta, &AppSettings::psfive_hide_meta, trKey(L"Ukryj platformę"),
        trKey(L"Pozostaw tytuł gry bez oznaczenia platformy.")},
    {Home::strips, Id::strips_slanted, &AppSettings::strips_slanted, trKey(L"Ukośne pasy"),
        trKey(L"Wyłączone: proste, pionowe krawędzie.")},
    {Home::blades, Id::blades_categories, &AppSettings::blades_categories, trKey(L"Kategorie u góry"),
        trKey(L"Pasek kategorii zamiast nazwy otwartej strony.")},
    {Home::blades, Id::blades_library, &AppSettings::blades_library, trKey(L"Wszystkie gry"), trKey(L"Kafel z biblioteką i okładkami najdłużej granych gier."), trKey(L"Kafle pod grami")},
    {Home::blades, Id::blades_stores, &AppSettings::blades_stores, trKey(L"Sklepy"), trKey(L"Kafel ze sklepami, promocjami i pluginami.")},
    {Home::blades, Id::blades_downloads, &AppSettings::blades_downloads, trKey(L"Pobierania"), trKey(L"Kafel z postępem pobierania.")},
    {Home::blades, Id::blades_shots, &AppSettings::blades_shots, trKey(L"Zrzuty ekranu"), trKey(L"Kafel z najnowszym zdjęciem z gier.")},
    {Home::blades, Id::blades_glance, &AppSettings::blades_glance, trKey(L"Glance"), trKey(L"Kafel z newsami i premierami, gdy Glance jest włączone.")},
    {Home::blades, Id::blades_assistant, &AppSettings::blades_assistant, trKey(L"Asystent"), trKey(L"Kafel z czatem, gdy asystent jest włączony.")},
    {Home::blades, Id::blades_music, &AppSettings::blades_music, trKey(L"Muzyka"), trKey(L"Kafel ze ścieżkami dźwiękowymi, gdy starcza na niego miejsca.")},
    {Home::blades, Id::blades_achievements, &AppSettings::blades_achievements, trKey(L"Osiągnięcia"), trKey(L"Kafel z ostatnio zdobytym osiągnięciem na stronie Profil."), trKey(L"Kafle na stronie Profil")},
    {Home::blades, Id::blades_longest, &AppSettings::blades_longest, trKey(L"Najdłużej grana gra"), trKey(L"Kafel z jej grafiką na stronie Profil.")},
    {Home::blades, Id::blades_gallery, &AppSettings::blades_gallery, trKey(L"Zrzuty na stronie Profil"), trKey(L"Ten sam album zdjęć także obok osiągnięć.")},
    {Home::blades, Id::blades_phone, &AppSettings::blades_phone, trKey(L"Telefon"), trKey(L"Kafel z pilotem i biblioteką w telefonie na stronie Profil.")},
};

inline bool visible(const Switch& item, const AppSettings& s) {
    return item.home == s.home_layout && (s.mist_top ? item.id != Id::shelves_logo_center : item.id != Id::mist_expand && item.id != Id::mist_compact);
}

inline void reset(AppSettings& s) {
    const AppSettings defaults;
    for (const auto& opt : switches) if (opt.home == s.home_layout) s.*opt.field = defaults.*opt.field;
    switch (s.home_layout) {
    case Home::shelves:
        s.show_categories = defaults.show_categories;
        s.shelves_posters = defaults.shelves_posters;
        s.shelves_steam = defaults.shelves_steam;
        s.shelves_category_all = defaults.shelves_category_all;
        s.shelves_achievements = defaults.shelves_achievements;
        s.shelves_hero_facts = defaults.shelves_hero_facts;
        s.shelves_size = defaults.shelves_size;
        s.shelves_lift = defaults.shelves_lift;
        break;
    case Home::xmb:
        s.xmb_size = defaults.xmb_size;
        s.xmb_landscape = defaults.xmb_landscape;
        s.xmb_posters = defaults.xmb_posters;
        s.xmb_recent_icon = defaults.xmb_recent_icon;
        s.xmb_favorites_icon = defaults.xmb_favorites_icon;
        s.xmb_achievements = defaults.xmb_achievements;
        s.xmb_platform_badge = defaults.xmb_platform_badge;
        s.xmb_icons_only = defaults.xmb_icons_only;
        s.xmb_title_glow = defaults.xmb_title_glow;
        break;
    case Home::psfive:
        s.psfive_size = defaults.psfive_size;
        s.psfive_dim = defaults.psfive_dim;
        s.psfive_summary = defaults.psfive_summary;
        s.psfive_details = defaults.psfive_details;
        s.psfive_clock = defaults.psfive_clock;
        s.psfive_category_tabs = defaults.psfive_category_tabs;
        break;
    case Home::flix:
        s.flix_size = defaults.flix_size;
        s.flix_fields = defaults.flix_fields;
        s.flix_summary = defaults.flix_summary;
        s.flix_category_all = defaults.flix_category_all;
        s.flix_category_tabs = defaults.flix_category_tabs;
        s.flix_rail = defaults.flix_rail;
        break;
    case Home::metro:
        s.metro_category_tabs = defaults.metro_category_tabs;
        s.metro_3d = defaults.metro_3d;
        s.metro_light = defaults.metro_light;
        s.metro_title_corner = defaults.metro_title_corner;
        break;
    case Home::blades:
        s.blade_shape = defaults.blade_shape;
        s.blades_art = defaults.blades_art;
        break;
    case Home::strips: break; // Its switch is above.
    case Home::showcase:
        s.showcase_ground = defaults.showcase_ground;
        s.showcase_letters = defaults.showcase_letters;
        s.showcase_colour = defaults.showcase_colour;
        s.showcase_order = defaults.showcase_order;
        s.showcase_across = defaults.showcase_across;
        s.showcase_timeline = defaults.showcase_timeline;
        s.showcase_consoles = defaults.showcase_consoles;
        break;
    case Home::snitch:
        s.snitch_colour_icons = defaults.snitch_colour_icons;
        break;
    case Home::glassy:
        s.glassy_dim = defaults.glassy_dim;
        s.glassy_tint = defaults.glassy_tint;
        s.glassy_large_tiles = defaults.glassy_large_tiles;
        s.glassy_title = defaults.glassy_title;
        s.glassy_list_meta = defaults.glassy_list_meta;
        s.glassy_visualizer = defaults.glassy_visualizer;
        s.glassy_video = defaults.glassy_video;
        s.glassy_clock = defaults.glassy_clock;
        break;
    }
}
}
