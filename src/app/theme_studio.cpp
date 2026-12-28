// Settings → Interfejs → Dostosuj wygląd: the theme studio (src/ui/theme_studio.hpp). Every choice is
// applied to the running launcher at once through the settings' own handlers, so the screen behind and
// the preview on the right are the real thing; Cofnij restores the look the studio was opened with.
// The Wyglądy tab (ready-made and saved looks) is src/app/theme_looks.cpp.
#include "launcher.hpp"
#include "layout_options.hpp"
#include "../platform/theme_preset.hpp"
#include "../platform/flac.hpp"
#include "../platform/sound_cues.hpp"
#include "../platform/sound_packs.hpp"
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
    static constexpr std::array<const wchar_t*, 3> names{trKey(L"Okładki"), trKey(L"Plakaty"), trKey(L"Kafle")};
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
}

bool Launcher::themeStudioOpen() const { return theme_.open; }

void Launcher::themeStudio(bool open) {
    auto& state = theme_;
    if (open == state.open) return;
    if (open) {
        if (gameOverlayOpen()) return;
        const bool from_settings = settingsOpen() && !desktop_mode_;
        if (from_settings) { saveSettings(); showCategory(category_); } // The real home behind the studio is its preview.
        // From Zasilanie or the drawer (Tryb TV): the home behind it, whatever screen was open.
        else if (!desktop_mode_ && !glassyActive() && screen_ != ScreenMode::shelves) showCategory(category_);
        state = {};
        state.open = true;
        state.tab = static_cast<int>(theme_ui::Tab::looks);
        state.tab_pos = static_cast<float>(state.tab);
        state.bar = true;
        state.item = theme_ui::State::first_saved;
        state.from_settings = from_settings;
        theme_backup_ = settings_;
        themeListLooks();
        if (state.saved.empty()) state.item = theme_ui::State::undo_item;
        themeBuildOptions();
        themeRefreshActive();
        closeKeyboard(); cancelEnterHold(); cancelTabHold();
        audio_.context();
    } else {
        themeTouch(); // The home leaves with its focus where it was.
        if (state.example != 0 && !desktop_mode_) { state.example = 0; themeApplyExample(); }
        const bool back_to_settings = state.from_settings;
        const int back_category = state.back_category;
        const Id back_row = state.back_row;
        state = {};
        saveSettings();
        audio_.navigate();
        if (back_to_settings) { // Back to Interfejs on the studio's own row, or to the row that opened it.
            auto search = std::exchange(settings_search_return_, std::nullopt);
            if (search && search->desktop) setDesktopMode(true);
            openSettings();
            if (search && search->desktop == desktop_mode_) {
                settings_search_return_ = std::move(search);
                if (restoreSettingsSearch()) return;
            }
            settings_state_.selectCategory(back_category >= 0 ? back_category : 0); buildSettingsRows();
            revealSetting(back_row);
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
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
            slider(Id::xmb_size, L"Rozmiar kafelków XMB", tileSizeLevel(s.xmb_size), std::to_wstring(s.xmb_size) + L"%");
            toggle(Id::xmb_posters, L"Pionowe plakaty", s.xmb_posters);
            toggle(Id::xmb_landscape, L"Poziome kafle", s.xmb_landscape);
        } else if (s.home_layout == HomeLayout::flix) {
            slider(Id::flix_size, L"Rozmiar kafelków Flix", tileSizeLevel(s.flix_size), std::to_wstring(s.flix_size) + L"%");
            toggle(Id::flix_rail, L"Pasek boczny", s.flix_rail);
        } else if (s.home_layout == HomeLayout::metro) {
            toggle(Id::metro_3d, L"Efekt 3D", s.metro_3d);
            toggle(Id::metro_light, L"Jasny motyw", s.metro_light);
        } else if (s.home_layout == HomeLayout::psfive) {
            slider(Id::psfive_size, L"Rozmiar kafelków PSFive", tileSizeLevel(s.psfive_size), std::to_wstring(s.psfive_size) + L"%");
            toggle(Id::psfive_details, L"Szczegóły pod rzędem", s.psfive_details);
            toggle(Id::psfive_summary, L"Krótki opis", s.psfive_summary);
        } else if (s.home_layout == HomeLayout::snitch) {
            toggle(Id::snitch_colour_icons, L"Kolorowe ikony", s.snitch_colour_icons);
        } else if (s.home_layout == HomeLayout::blades) {
            cards(Id::blades_shape, Look::place, L"Kształt zakładek", static_cast<int>(s.blade_shape), names(blade_shapes, blade_shapes.size()));
            cards(Id::blades_art, Look::place, L"Kształt grafik", static_cast<int>(s.blades_art), names(blade_arts, blade_arts.size()));
        } else if (s.home_layout == HomeLayout::showcase) {
            cards(Id::showcase_ground, Look::place, L"Tło", static_cast<int>(s.showcase_ground), names(showcase_grounds, showcase_grounds.size()));
            cards(Id::showcase_letters, Look::place, L"Litery", static_cast<int>(s.showcase_letters), names(showcase_letters, showcase_letters.size()));
        } else if (s.home_layout == HomeLayout::glassy) {
            cards(Id::glassy_tint, Look::place, L"Odcień paneli", static_cast<int>(s.glassy_tint), names(glassy_tints, glassy_tints.size()));
            toggle(Id::glassy_large_tiles, L"Duże kafle", s.glassy_large_tiles);
            toggle(Id::glassy_video, L"Zwiastuny w karcie logo", s.glassy_video);
        } else if (s.home_layout == HomeLayout::strips) {
            toggle(Id::strips_slanted, L"Ukośne pasy", s.strips_slanted);
        }
        if (options.size() > layout_start) options[layout_start].section = tr(L"Opcje układu");
        fold(L"Więcej opcji układu", L"Szczegóły układu i dodatkowe kafelki", adv);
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
                toggle(Id::mist_summary, L"Opis gry pod logo", s.mist_summary);
                toggle(Id::mist_text, L"Tekst zamiast logo", s.mist_text);
                toggle(Id::shelves_category_all, L"Kafelek „Wszystkie” w rzędach", s.shelves_category_all);
            } else if (s.home_layout == HomeLayout::xmb) {
                toggle(Id::xmb_recent_icon, L"„Ostatnio grane” jako ikona", s.xmb_recent_icon);
                toggle(Id::xmb_favorites_icon, L"„Ulubione” jako ikona gwiazdki", s.xmb_favorites_icon);
                toggle(Id::xmb_title_glow, L"Pulsująca poświata tytułu", s.xmb_title_glow);
                toggle(Id::xmb_platform_badge, L"Platforma jako logo", s.xmb_platform_badge);
                toggle(Id::xmb_icons_only, L"Przygaszone ikony", s.xmb_icons_only);
                for (const auto& opt : layout_options::switches)
                    if (layout_options::visible(opt, s)) toggle(opt.id, opt.label, s.*opt.field);
            } else if (s.home_layout == HomeLayout::flix) {
                toggle(Id::flix_category_all, L"Kafelek „Wszystkie” w rzędach", s.flix_category_all);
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
                cards(Id::home_tiles, Look::place, L"Kafle Wszystkie, Glance i Towarzyszka", static_cast<int>(s.home_tiles),
                      {{tr(placeName(0))}, {tr(placeName(1))}, {tr(placeName(2))}});
                options.back().section = tr(L"Dodatkowe kafelki");
                toggle(Id::add_game_tile, L"Kafel „Dodaj grę”", s.add_game_tile);
                toggle(Id::screenshots_tile, L"Kafel „Zrzuty ekranu”", s.screenshots_tile);
                if (s.glance && !s.handheld_mode) toggle(Id::glance_tile, L"Kafel „Glance”", s.glance_tile);
                toggle(Id::music_tile, L"Kafel „Muzyka”", s.music_tile);
            }
        }
        action(Id::layout_reset, L"Przywróć ustawienia tego układu", tr(L"Przywróć"));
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
            const int bg_preset = (s.hide_home_game_background && s.hide_details_game_background) ? 2 : s.artwork_clarity >= 0.62f ? 0 : 1;
            cards(Id::theme_backdrop_preset, Look::backdrop_style, L"Styl tła gry", bg_preset, {{tr(L"Pełne tło")}, {tr(L"Wygaszone")}, {tr(L"Tylko tapeta")}});
            if (s.hide_home_game_background != s.hide_details_game_background ||
                (bg_preset != 2 && !nearValue(s.artwork_clarity, bg_preset ? .45f : .78f))) custom();
            if (bg_preset == 1 && !s.hide_home_game_background)
                cards(Id::backdrop_fade, Look::fade, L"Wygaszanie tła", static_cast<int>(s.backdrop_fade), names(backdrop_fades, backdrop_fades.size()));
        }
        const int glass_preset = s.glass < 0.15f ? 0 : s.glass >= 0.82f ? 2 : 1;
        cards(Id::theme_glass_preset, Look::glass_preset, L"Styl szkła", glass_preset, {{tr(L"Płaskie")}, {tr(L"Szklane")}, {tr(L"Mocne szkło")}});
        if (!nearValue(s.glass, glass_preset == 0 ? 0.f : glass_preset == 1 ? .65f : .95f) ||
            !nearValue(s.drawer.opacity, glass_preset == 0 ? .94f : glass_preset == 1 ? .80f : .62f) ||
            !nearValue(s.drawer.fade_fraction, glass_preset == 0 ? .18f : glass_preset == 1 ? .30f : .42f)) custom();
        if (desktop) options.back().section = tr(L"Tło i szkło");
        fold(L"Zaawansowane", L"Kolory przycisków, kadrowanie, szkło i siatka", adv);
        if (adv) {
            colors(Id::button_color, L"Kolor przycisków", s.button_rgb, button_colors, button_color_names);
            options.back().section = tr(L"Kolory szczegółowe");
            cards(Id::button_idle, Look::idle, L"Pozostałe przyciski", static_cast<int>(s.button_idle), {{tr(idleName(0))}, {tr(idleName(1))}, {tr(idleName(2))}});
            colors(Id::accent, L"Kolor akcentu okładek", s.cover_accent_rgb, accents, accent_names);
            if (!desktop) {
                toggle(Id::hide_home_game_background, L"Ukrywaj tło gry na ekranie głównym i w bibliotece", s.hide_home_game_background);
                options.back().section = tr(L"Tła gier");
                toggle(Id::hide_details_game_background, L"Ukrywaj tło gry w szczegółach gry", s.hide_details_game_background);
                if (!s.hide_home_game_background || !s.hide_details_game_background) {
                    cards(Id::artwork_fit, Look::backdrop, L"Dopasowanie tła gry", static_cast<int>(s.artwork_fit), names(artwork_fits, artwork_fits.size()));
                    slider(Id::artwork_clarity, L"Wyrazistość tła gry", s.artwork_clarity, percent(s.artwork_clarity));
                }
                if (s.wallpaper != AppSettings::WallpaperKind::none) {
                    toggle(Id::wallpaper_tiles, L"Pod kategoriami i kaflami bez grafiki", s.wallpaper_tiles);
                    options.back().section = tr(L"Gdzie wyświetlać tapetę");
                    toggle(Id::wallpaper_snitch, L"Na ekranie Snitch", s.wallpaper_snitch);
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
        action(Id::layout_reset, L"Przywróć ustawienia tła", tr(L"Przywróć"));
        break;
    }
    case theme_ui::Tab::tiles: {
        cards(Id::tile_shape, Look::shape, L"Kształt kafelków", static_cast<int>(s.tile_shape), names(tile_shapes, tile_shapes.size()));
        cards(Id::tv_corners, Look::corners, L"Rogi w trybie TV", s.tv_square ? 1 : 0, names(corner_shapes, corner_shapes.size()));
        const int focus_preset = (s.glow_level < 0.05f && !s.cover_art_glow && !s.glass_sweep) ? 0
                               : (s.cover_art_glow || s.glow_level >= 1.15f) ? 2 : 1;
        cards(Id::theme_focus_preset, Look::focus_preset, L"Styl fokusu", focus_preset, {{tr(L"Czysty")}, {tr(L"Konsolowy")}, {tr(L"Neonowy")}});
        const bool animated = focus_preset != 0 && !s.less_motion;
        if (!nearValue(s.glow_level, .7f * focus_preset) || s.cover_art_glow != (focus_preset == 2) ||
            s.glow_pulse != (animated && focus_preset == 2) || s.glow_trace != (animated && focus_preset == 1) ||
            s.glass_sweep != animated || s.focus_spring != animated) custom();
        const int trans_mode = !s.screen_transitions ? 0 : (s.screen_bend && !desktop) ? 2 : 1;
        if (!desktop) {
            cards(Id::theme_transition_mode, Look::transition_mode, L"Przejścia ekranów", trans_mode, {{tr(L"Wyłączone")}, {tr(L"Płynne")}, {tr(L"Wygięte")}});
            options.back().section = tr(L"Ekrany i ruch");
            cards(Id::details_mode, Look::details, L"Szczegóły gry", s.details_window ? 1 : 0, {{tr(L"Cała strona")}, {tr(L"W oknie")}});
            cards(Id::menu_dialog, Look::menu, L"Menu gry", menuLook(), names(menu_looks, menu_looks.size()));
            const int hints_preset = !s.input_hints ? 0 : s.hints_clean ? 1 : 2;
            cards(Id::theme_hints_preset, Look::hint, L"Podpowiedzi przycisków", hints_preset, {{tr(L"Wyłączone")}, {tr(L"Minimalne")}, {tr(L"Z tłem")}});
            if (s.input_hints) {
                cards(Id::input_hints, Look::hint, L"Symbole pada", static_cast<int>(s.hint_glyphs), names(hint_glyph_styles, hint_glyph_styles.size()));
                toggle(Id::hint_colors, L"Kolorowe przyciski pada", s.hint_colors);
                cards(Id::hint_style, Look::hint, L"Wygląd podpowiedzi", static_cast<int>(s.hint_style), names(hint_styles, hint_styles.size()));
            }
        } else {
            toggle(Id::screen_transitions, L"Animacje przejść ekranów", s.screen_transitions);
            options.back().section = tr(L"Ekrany i ruch");
            toggle(Id::desktop_platform_badges, L"Ikona platformy na okładkach", s.desktop_platform_badges);
            toggle(Id::desktop_gray_uninstalled, L"Niezainstalowane w czerni i bieli", s.desktop_gray_uninstalled);
            toggle(Id::desktop_poster_glow, L"Kolorowy obrys i poświata", s.desktop_poster_glow);
        }
        fold(L"Zaawansowane", L"Poświata, animacje, wyszukiwarka i CRT", adv);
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
            toggle(Id::console_colors, L"Kolorowe kafelki konsol", s.console_colors);
            const auto ui_start = options.size();
            if (!desktop) cards(Id::search_look, Look::finder, L"Układ wyszukiwarki", static_cast<int>(s.search_look), names(search_looks, search_looks.size()));
            cards(Id::search_art, Look::art, L"Grafiki w wyszukiwarce", static_cast<int>(s.search_art), {{tr(artName(0))}, {tr(artName(1))}, {tr(artName(2))}});
            toggle(Id::panel_borders, L"Ramki okien", s.panel_borders);
            toggle(Id::less_motion, L"Mniej ruchu", s.less_motion != 0);
            if (options.size() > ui_start) options[ui_start].section = tr(L"Interfejs");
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
        action(Id::layout_reset, L"Przywróć ustawienia kafelków", tr(L"Przywróć"));
        break;
    }
    case theme_ui::Tab::bar: // Panel: mode picker + Guide overlay on top; individual bottom-bar toggles tucked under fold.
        cards(Id::panel_mode, Look::panel, L"Pasek i widżety", s.panel_combined ? 1 : 0, {{tr(L"Osobno")}, {tr(L"Razem w panelu")}});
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
        if (s.guide_overlay) {
            cards(Id::overlay_key, Look::text, L"Skrót klawiaturowy nakładki", static_cast<int>(s.overlay_key), names(overlay_keys, overlay_keys.size()));
            cards(Id::overlay_pad, Look::text, L"Skrót na padzie nakładki", static_cast<int>(s.overlay_pad), names(overlay_pads, overlay_pads.size()));
        }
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
        break;
    case theme_ui::Tab::audio: {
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
        action(Id::sound_themes, L"Motywy AudioLoadera", L"DeckThemes");
        options.back().note = tr(L"Zestawy graczy z deckthemes.com.");
        if (s.ui_sound != ui_sound_none) {
            slider(Id::ui_volume, L"Głośność interfejsu", s.ui_volume / 100.f, percent(s.ui_volume / 100.f));
            toggle(Id::ui_muted, L"Wycisz", s.ui_muted);
        }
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
        slider(Id::music, L"Muzyka w tle", s.music_volume / .4f, percent(s.music_volume));
        if (s.ui_sound == ui_sound_none) break;
        fold(L"Zaawansowane", L"Dźwięki interfejsu", adv);
        if (adv) {
            toggle(Id::ui_sound_moves, L"Przejście między elementami", s.ui_sound_moves);
            toggle(Id::ui_sound_menus, L"Otwieranie menu i powrót", s.ui_sound_menus);
            toggle(Id::ui_sound_launch, L"Uruchomienie gry", s.ui_sound_launch);
            toggle(Id::ui_sound_keys, L"Klawiatura ekranowa", s.ui_sound_keys);
            toggle(Id::ui_sound_jingles, L"Start i wyłączenie", s.ui_sound_jingles);
        }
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
    return options;
}

void Launcher::themeBuildOptions() {
    auto& state = theme_;
    auto options = themeOptions(state.current(), state.advanced[static_cast<size_t>(state.tab)], desktop_mode_);
    for (auto& o : options) { // What is drawn glides from where the same option stood.
        o.on_shown = o.on ? 1.0f : 0.0f; o.level_shown = o.level;
        for (const auto& before : state.options)
            if (before.id == o.id && before.kind == o.kind) { o.on_shown = before.on_shown; o.level_shown = before.level_shown; break; }
    }
    {
        const auto view = renderer_.viewport();
        const theme_ui::Layout layout{view.width, view.height};
        for (auto& o : options) {
            o.strip_shown = layout.stripTarget(o);
            for (const auto& before : state.options)
                if (before.id == o.id && before.kind == o.kind) { o.strip_shown = before.strip_shown; break; }
        }
    }
    state.options = std::move(options);
    state.layout = static_cast<int>(settings_.home_layout);
    const int count = static_cast<int>(state.options.size());
    state.row = std::clamp(state.row, 0, std::max(0, count - 1));
    if (count && state.options[static_cast<size_t>(state.row)].kind == theme_ui::Kind::cards)
        state.card = state.options[static_cast<size_t>(state.row)].current;
}

void Launcher::themeEnsureVisible() {
    auto& state = theme_;
    const auto view = renderer_.viewport();
    const theme_ui::Layout layout{view.width, view.height};
    if (state.current() == theme_ui::Tab::looks) { // The focused row of Wyglądy.
        const float top = layout.lookTop(state.item, state.builtins), bottom = top + (state.item < theme_ui::State::first_saved ? layout.row_h : layout.look_h) + layout.bottom_pad, room = layout.list().bottom - layout.list().top;
        if (top < state.scroll) state.scroll = top;
        else if (bottom > state.scroll + room) state.scroll = bottom - room;
        state.scroll = std::clamp(state.scroll, 0.0f, layout.scrollLimit(state));
        return;
    }
    if (state.options.empty()) { state.scroll = 0; return; }
    const int row = std::clamp(state.row, 0, static_cast<int>(state.options.size()) - 1);
    const auto& option = state.options[static_cast<size_t>(row)];
    const float y = layout.optionTop(state.options, row);
    const float top = y - layout.headingHeight(option), bottom = y + layout.optionHeight(option) + layout.bottom_pad;
    const float room = layout.list().bottom - layout.list().top;
    if (top < state.scroll) state.scroll = top;
    else if (bottom > state.scroll + room) state.scroll = bottom - room;
    state.scroll = std::clamp(state.scroll, 0.0f, layout.maxScroll(state.options));
}

void Launcher::themeLoadAudio() {
    ui_sound_packs_.clear();
    for (const auto& pack : sound_packs::list(sound_packs::root(userConfigDirectory()))) ui_sound_packs_.push_back(pack.name);
    sound_files_ = soundFolderFiles(settings_.sound_folder);
}

void Launcher::themeSetTab(int tab) {
    auto& state = theme_;
    tab = std::clamp(tab, 0, theme_ui::tab_count - 1);
    if (tab == state.tab) { navigationBoundary(); return; }
    state.tab = tab; state.tab_fade = 0; state.row = 0; state.card = 0; state.scroll = 0; state.shown_scroll = 0; state.bar = state.current() == theme_ui::Tab::looks;
    state.item = (state.bar && !state.saved.empty()) ? theme_ui::State::first_saved : theme_ui::State::undo_item;
    state.naming = false; state.delete_armed = false; state.status.clear();
    if (state.current() == theme_ui::Tab::audio) themeLoadAudio();
    themeBuildOptions();
    themeSyncExample();
    // The overlay's preview shows the mode of the display the launcher is on.
    if (state.current() == theme_ui::Tab::bar) overlay_display_ = display_mode::query(hwnd_).value_or(display_mode::Info{});
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A card chosen, a switch flipped, a slider moved: applied to the launcher, the options drawn again.
void Launcher::themeChooseCard(int option, int card) {
    auto& state = theme_;
    if (option < 0 || option >= static_cast<int>(state.options.size())) return;
    const auto& o = state.options[static_cast<size_t>(option)];
    if (o.locked || o.kind != theme_ui::Kind::cards || card < 0 || card >= static_cast<int>(o.cards.size()) ||
        card == o.current) {
        if (!o.locked && o.id == Id::ui_sound && card == o.current) audio_.navigate(true);
        return;
    }
    const Id id = o.id;
    if (id == Id::home_layout) setHomeLayout(card);
    else if (id == Id::panel_mode || id == Id::details_mode) settingsPicture(id, card);
    else if (id == Id::theme_focus_preset) {
        const bool reduced = settings_.less_motion != 0;
        if (reduced) setLessMotion(false);
        settings_.glow_level = .7f * card;
        settings_.glow_pulse = card == 2;
        settings_.glow_trace = card == 1;
        settings_.cover_art_glow = card == 2;
        settings_.glass_sweep = card != 0;
        settings_.focus_spring = card != 0;
        if (reduced) setLessMotion(true);
        settingsChanged();
    } else if (id == Id::theme_glass_preset) {
        if (card == 0) { settings_.glass = 0.0f; settings_.drawer.opacity = 0.94f; settings_.drawer.fade_fraction = 0.18f; }
        else if (card == 1) { settings_.glass = 0.65f; settings_.drawer.opacity = 0.80f; settings_.drawer.fade_fraction = 0.30f; }
        else { settings_.glass = 0.95f; settings_.drawer.opacity = 0.62f; settings_.drawer.fade_fraction = 0.42f; }
        settingsChanged();
    } else if (id == Id::theme_transition_mode) {
        settings_.screen_transitions = card > 0;
        settings_.screen_bend = card == 2;
        settingsChanged();
    } else if (id == Id::theme_backdrop_preset) {
        if (card == 0) {
            settings_.hide_home_game_background = false;
            settings_.hide_details_game_background = false;
            settings_.artwork_clarity = 0.78f;
        } else if (card == 1) {
            settings_.hide_home_game_background = false;
            settings_.hide_details_game_background = false;
            settings_.artwork_clarity = 0.45f;
        } else {
            settings_.hide_home_game_background = true;
            settings_.hide_details_game_background = true;
        }
        settingsChanged();
    } else if (id == Id::input_hints) {
        settings_.hint_glyphs = static_cast<AppSettings::HintGlyphs>(card);
        settingsChanged();
    } else if (id == Id::theme_hints_preset) {
        settings_.input_hints = card > 0;
        if (card == 1) settings_.hints_clean = true;
        else if (card == 2) settings_.hints_clean = false;
        settingsChanged();
    }
    else if (id == Id::crt_mask) { settings_.crt_mask = std::clamp(card, 0, crt_view::mask_count - 1); settingsChanged(); }
    else if (id == Id::background_grid_style) { // Brak first: no grid; a pattern brings it back.
        if (card == 0) settings_.background_grid = 0;
        else {
            settings_.background_grid_style = static_cast<AppSettings::GridStyle>(std::clamp(card - 1, 0, 2));
            if (settings_.background_grid <= 0.001f) settings_.background_grid = 0.5f;
        }
        settingsChanged();
    }
    else {
        // The rest go through the settings' own choice handler.
        Row row{id, Control::choice, o.title, {}};
        for (const auto& c : o.cards) row.choices.push_back({c.label, c.color});
        row.choice = card;
        const int keep = settings_state_.choice;
        settings_state_.choice = card;
        if (id == Id::font) row.choices[static_cast<size_t>(card)].label = fonts[static_cast<size_t>(card)];
        settingsChoose(row);
        settings_state_.choice = keep;
    }
    state.active = -1;
    if (state.current() == theme_ui::Tab::layout || id == Id::tile_shape) themeRefreshHome(id == Id::home_layout); // Only another layout goes through black.
    themeBuildOptions();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeToggle(int option) {
    auto& state = theme_;
    if (option < 0 || option >= static_cast<int>(state.options.size())) return;
    const auto& o = state.options[static_cast<size_t>(option)];
    if (o.kind != theme_ui::Kind::toggle) return;
    if (o.locked) { navigationBoundary(); return; }
    Row row{o.id, Control::toggle, o.title, {}};
    settingsToggle(row);
    state.active = -1;
    if (state.current() == theme_ui::Tab::layout) themeRefreshHome(false);
    themeBuildOptions();
    // A variant can hide options above its own switch. Keep A/Enter on that switch.
    if (row.id == Id::mist_top) {
        for (size_t i = 0; i < state.options.size(); ++i)
            if (state.options[i].id == row.id) { state.row = static_cast<int>(i); break; }
    }
    themeEnsureVisible(); // Options may appear or go.
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeSetLevel(int option, float level) {
    auto& state = theme_;
    if (option < 0 || option >= static_cast<int>(state.options.size())) return;
    const auto id = state.options[static_cast<size_t>(option)].id;
    level = std::clamp(level, 0.0f, 1.0f);
    switch (id) {
    case Id::music: settings_.music_volume = std::round(level * 40) / 100.f; break;
    case Id::ui_volume: settings_.ui_volume = static_cast<int>(std::round(level * 20)) * 5; break;
    case Id::glass: settings_.glass = std::round(level * 20) / 20.0f; break;
    case Id::glass_colour_level: settings_.glass_rgb_level = std::max(0.05f, std::round(level * 20) / 20.0f); break;
    case Id::psfive_dim: settings_.psfive_dim = std::round(level * 20) / 20.0f; break;
    case Id::glassy_dim: settings_.glassy_dim = std::round(level * 20) / 20.0f; break;
    case Id::artwork_clarity: settings_.artwork_clarity = std::round(level * 20) / 20.0f; break;
    case Id::background_grid: settings_.background_grid = std::round(level * 20) / 20.0f; break;
    case Id::glow_level: settings_.glow_level = std::round(level * 20) / 10.0f; break;
    case Id::xmb_size: settings_.xmb_size = tileSizeAt(level); break;
    case Id::flix_size: settings_.flix_size = tileSizeAt(level); break;
    case Id::psfive_size: settings_.psfive_size = tileSizeAt(level); break;
    case Id::shelves_size: settings_.shelves_size = tileSizeAt(level); break;
    case Id::shelves_lift: settings_.shelves_lift = liftAt(level); break;
    case Id::opacity: settings_.drawer.opacity = std::round(level * 98) / 100.0f; break;
    case Id::fade: settings_.drawer.fade_fraction = (6 + std::round(level * 69)) / 100.0f; break;
    case Id::crt_warp_x: settings_.crt_warp_x = std::round(level * 20) / 20.0f; break;
    case Id::crt_warp_y: settings_.crt_warp_y = std::round(level * 20) / 20.0f; break;
    case Id::crt_scanlines: settings_.crt_scanlines = std::round(level * 20) / 20.0f; break;
    case Id::crt_mask_level: settings_.crt_mask_level = std::round(level * 20) / 20.0f; break;
    case Id::crt_glow: settings_.crt_glow = std::round(level * 20) / 20.0f; break;
    case Id::crt_phosphor: settings_.crt_phosphor = std::round(level * 20) / 20.0f; break;
    default: return;
    }
    settingsChanged();
    if (id == Id::ui_volume) audio_.navigate(true);
    state.active = -1;
    themeBuildOptions();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeAction(int option) {
    auto& state = theme_;
    if (option < 0 || option >= static_cast<int>(state.options.size())) return;
    const auto id = state.options[static_cast<size_t>(option)].id;
    Row row{id, Control::action, {}, {}};
    if (id == Id::theme_music_file) {
        themeTouch();
        state.resume = true; state.open = false;
        pickMusicFile();
        return;
    }
    if (id == Id::sound_themes && categoryOpen(static_cast<int>(settings_ui::Category::audio))) {
        themeTouch();
        state.resume = true; state.open = false;
        auto origin = std::exchange(settings_search_return_, std::nullopt);
        openSettings();
        settings_search_return_ = std::move(origin);
        settings_state_.selectCategory(static_cast<int>(settings_ui::Category::audio));
        buildSettingsRows();
        openSettingsPage(Page::sound_themes);
        settings_page_exits_ = true;
        return;
    }
    if ((id == Id::wallpaper_pick || id == Id::boot_video_pick) && !desktop_mode_) { // The picker is a screen of its own: the studio waits and comes back.
        themeTouch();
        state.resume = true; state.open = false;
        if (id == Id::boot_video_pick) openBootVideoBrowser();
        else openWallpaperBrowser();
        if (screen_ != ScreenMode::artwork) { state.resume = false; state.open = true; }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == Id::layout_reset) {
        const AppSettings defaults{};
        auto& s = settings_;
        if (state.current() == theme_ui::Tab::backdrop) {
            s.wallpaper = defaults.wallpaper;
            s.wallpaper_file.clear();
            s.wallpaper_id = defaults.wallpaper_id;
            s.wallpaper_tiles = defaults.wallpaper_tiles;
            s.wallpaper_snitch = defaults.wallpaper_snitch;
            s.wallpaper_menus = defaults.wallpaper_menus;
            s.wallpaper_artwork = defaults.wallpaper_artwork;
            s.hide_home_game_background = defaults.hide_home_game_background;
            s.hide_details_game_background = defaults.hide_details_game_background;
            s.artwork_fit = defaults.artwork_fit;
            s.artwork_clarity = defaults.artwork_clarity;
            s.backdrop_fade = defaults.backdrop_fade;
            s.glass = defaults.glass;
            s.glass_rgb = defaults.glass_rgb;
            s.glass_rgb_level = defaults.glass_rgb_level;
            s.drawer.opacity = defaults.drawer.opacity;
            s.drawer.fade_fraction = defaults.drawer.fade_fraction;
            s.background_grid = defaults.background_grid;
            s.background_grid_style = defaults.background_grid_style;
            applyWallpaper();
        } else if (state.current() == theme_ui::Tab::tiles) {
            s.tile_shape = defaults.tile_shape;
            s.tv_square = defaults.tv_square;
            s.glow_level = defaults.glow_level;
            s.cover_art_glow = defaults.cover_art_glow;
            s.focus_gap = defaults.focus_gap;
            s.console_colors = defaults.console_colors;
            if (!s.less_motion) {
                s.glow_pulse = defaults.glow_pulse;
                s.glow_trace = defaults.glow_trace;
                s.glass_sweep = defaults.glass_sweep;
                s.focus_spring = defaults.focus_spring;
                s.tile_entrance = defaults.tile_entrance;
            }
        } else layout_options::reset(s);
        settingsChanged();
        prefetchPosters();
        themeRefreshHome(false);
        themeBuildOptions();
        themeEnsureVisible();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == Id::boot_video_preview) {
        previewBootVideo();
        return;
    }
    if (id == Id::wallpaper_pick || id == Id::boot_video_pick) {
        themeStudio(false);
        settingsExtraActivate(row);
        return;
    }
    settingsExtraActivate(row);
    state.active = -1;
    themeBuildOptions();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The appearance of `look` over the running launcher: layout through its own switch (it rebuilds the screen).
void Launcher::themeApplyLook(const AppSettings& look) {
    const auto layout = look.home_layout, previous = settings_.home_layout;
    const bool reduced = settings_.less_motion != 0;
    const bool music = look.music_theme != settings_.music_theme || look.music_file != settings_.music_file ||
                       look.music_path != settings_.music_path;
    const bool sounds = look.ui_sound != settings_.ui_sound || look.ui_sound_pack != settings_.ui_sound_pack;
    const bool toast = sounds || look.toast_sound != settings_.toast_sound;
    theme_preset::copyLook(look, settings_);
    if (reduced) setLessMotion(true);
    settings_.home_layout = previous;
    applyWallpaper();
    setHomeLayout(static_cast<int>(layout));
    xmb_slots_ = ~uint64_t{0};
    settingsChanged(true);
    if (music) requestMusic();
    if (sounds) requestSound(SoundCue::navigation, settings_.ui_sound, true);
    if (toast) requestSound(SoundCue::toast, settings_.toast_sound, false);
    prefetchPosters();
    themeRefreshHome(layout != previous);
}

// Tapeta / Wideo startowe bin: clears the active item.
void Launcher::themeClearWallpaper() {
    auto& state = theme_;
    if (state.row >= 0 && state.row < static_cast<int>(state.options.size()) &&
        state.options[static_cast<size_t>(state.row)].id == Id::boot_video_pick) {
        clearBootVideo();
    } else {
        Row row{Id::wallpaper_clear, Control::action, {}, {}};
        settingsExtraActivate(row);
        audio_.context();
    }
    state.active = -1; state.card = 0;
    themeBuildOptions();
    themeEnsureVisible();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The home behind the preview built again after a change of the layout or of what it shows (the settings do
// that on leaving). The preview comes back from black instead of the tiles flying about.
void Launcher::themeRefreshHome(bool black) {
    if (desktop_mode_ || categories_.empty()) return;
    const auto focused = !black && selected_ < cards_.size() && isGame(cards_[selected_].game) ?
        gameKey(cards_[selected_].game) : std::string{};
    const size_t category = category_;
    buildShelves();
    if (focused.empty() || theme_.example != 0 || category >= categories_.size()) themeApplyExample();
    else {
        showCategory(category);
        for (size_t i = 0; i < cards_.size(); ++i)
            if (gameKey(cards_[i].game) == focused) { focusCard(i); break; }
        theme_.idle = 0;
        theme_.demoing = false;
    }
    if (black) theme_.scene_in = 0;
}

// What the preview shows suits the option in focus: a collection's row for "Kafelek Wszystkie", the end of the
// first row for the home's own tiles, the library for fonts, the tile without art for the wallpaper; the home otherwise.
int Launcher::themeWantedExample() const {
    const auto& state = theme_;
    if (state.bar || state.row < 0 || state.row >= static_cast<int>(state.options.size())) return 0;
    const auto id = state.options[static_cast<size_t>(state.row)].id;
    if (id == Id::wallpaper_pick || id == Id::wallpaper_tiles || id == Id::wallpaper_snitch ||
        id == Id::wallpaper_menus || id == Id::wallpaper_artwork) return 4; // Custom wallpaper shows behind a tile without art.
    if (id == Id::shelves_category_all || id == Id::flix_category_all) return 1;
    if (id == Id::home_tiles || id == Id::add_game_tile || id == Id::screenshots_tile || id == Id::glance_tile || id == Id::music_tile) return 3;
    return (id == Id::font || id == Id::tv_text) ? 2 : 0;
}

void Launcher::themeSyncExample() {
    if (desktop_mode_ || !theme_.open) return;
    const int want = themeWantedExample();
    if (want == theme_.example) return;
    theme_.example = want;
    themeApplyExample();
}

void Launcher::themeApplyExample() {
    if (desktop_mode_ || categories_.empty()) return;
    dismissMenu();
    size_t row = 0;
    if (theme_.example == 1)
        for (size_t i = 1; i < categories_.size(); ++i)
            if (std::any_of(categories_[i].games.begin(), categories_[i].games.end(), [](const Game& game) { return isGame(game); })) { row = i; break; }
    if (theme_.example == 2 && !public_library_.empty()) { showCategory(0); openLibrary(); return; }
    showCategory(row);
    if (theme_.example == 3 && !cards_.empty()) focusCard(cards_.size() - 1);
    if (theme_.example == 4 && !cards_.empty()) { // Wszystkie gry has no art: the wallpaper (a picture or a video) is its background.
        size_t tile = cards_.size() - 1;
        for (size_t i = 0; i < cards_.size(); ++i) if (cards_[i].game.kind == GameKind::all) { tile = i; break; }
        focusCard(tile);
    }
    theme_.idle = 0; theme_.demoing = false;
}

void Launcher::themeStudioKey(WPARAM key, bool repeated) {
    auto& state = theme_;
    if (!state.open) return;
    themeTouch();
    if (state.naming) {
        if (key == VK_ESCAPE) { state.naming = false; audio_.navigate(); }
        else if (key == VK_RETURN) { if (!repeated) themeSaveLook(); return; }
        else if (key == VK_BACK) { if (!state.name.empty()) state.name.pop_back(); }
        else return;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (key != VK_DELETE) state.delete_armed = false;
    state.hover = {};
    const int count = static_cast<int>(state.options.size());
    const auto changed = [&] { themeSyncExample(); audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); };
    switch (key) {
    case VK_ESCAPE: case VK_BACK: if (!repeated) themeStudio(false); return;
    case VK_PRIOR: case 'Q': themeSetTab(state.tab - 1); return;
    case VK_NEXT: case 'E': themeSetTab(state.tab + 1); return;
    case VK_UP:
        if (state.bar) { // Wyglądy: back up the rows.
            if (state.item < theme_ui::State::first_saved) { navigationBoundary(); return; }
            state.item = state.item == theme_ui::State::first_saved ? theme_ui::State::save_item : state.item - 1;
            themeEnsureVisible(); changed();
        } else if (state.row > 0) {
            --state.row;
            const auto& o = state.options[static_cast<size_t>(state.row)];
            state.card = o.kind == theme_ui::Kind::cards ? o.current : 0;
            themeEnsureVisible(); changed();
        } else navigationBoundary();
        return;
    case VK_DOWN:
        if (state.bar) {
            if (state.item < theme_ui::State::first_saved && state.saved.empty()) { navigationBoundary(); return; }
            if (state.item < theme_ui::State::first_saved) state.item = theme_ui::State::first_saved;
            else if (state.item + 1 < state.items()) ++state.item;
            else { navigationBoundary(); return; }
            themeEnsureVisible(); changed();
        } else if (state.row + 1 < count) {
            ++state.row;
            const auto& o = state.options[static_cast<size_t>(state.row)];
            state.card = o.kind == theme_ui::Kind::cards ? o.current : 0;
            themeEnsureVisible(); changed();
        } else navigationBoundary(); // The preview is not part of the navigation: nothing below the last option.
        return;
    case VK_LEFT: case VK_RIGHT: {
        const int step = key == VK_LEFT ? -1 : 1;
        if (state.bar) {
            const int next = std::clamp(state.item + step, 0, theme_ui::State::save_item); // Cofnij and Zapisz side by side.
            if (state.item >= theme_ui::State::first_saved || next == state.item) { navigationBoundary(); return; }
            state.item = next; changed();
            return;
        }
        if (!count) return;
        const auto& o = state.options[static_cast<size_t>(state.row)];
        if (o.kind == theme_ui::Kind::cards) {
            const int next = std::clamp(o.current + step, 0, static_cast<int>(o.cards.size()) - 1);
            if (next == o.current) { navigationBoundary(); return; }
            state.card = next;
            const bool preview = o.id == Id::ui_sound;
            themeChooseCard(state.row, next);
            if (!preview) audio_.navigate();
        } else if (o.kind == theme_ui::Kind::toggle) {
            if (o.on == (step > 0)) { navigationBoundary(); return; }
            themeToggle(state.row);
        } else if (o.kind == theme_ui::Kind::slider) {
            const float next = std::clamp(o.level + step * 0.05f, 0.0f, 1.0f);
            if (next == o.level) { navigationBoundary(); return; }
            const bool preview = o.id == Id::ui_volume;
            themeSetLevel(state.row, next);
            if (!preview) audio_.navigate();
        } else if (o.kind == theme_ui::Kind::fold) {
            const bool want = step > 0;
            auto& open = state.advanced[static_cast<size_t>(std::clamp(state.tab, 0, theme_ui::tab_count - 1))];
            if (open == want) { navigationBoundary(); return; }
            open = want;
            themeBuildOptions(); themeEnsureVisible(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (o.kind == theme_ui::Kind::action && o.trash) { // The bin is left of the button.
            const int next = step < 0 ? 1 : 0;
            if (next == state.card) { navigationBoundary(); return; }
            state.card = next; changed();
        } else navigationBoundary();
        return;
    }
    case VK_RETURN: case VK_SPACE:
        if (repeated) return;
        if (state.bar) { themeActivateBar(); return; }
        if (count) {
            const auto kind = state.options[static_cast<size_t>(state.row)].kind;
            if (kind == theme_ui::Kind::cards && state.options[static_cast<size_t>(state.row)].id == Id::ui_sound)
                audio_.navigate(true);
            else if (kind == theme_ui::Kind::toggle) { themeToggle(state.row); audio_.context(); }
            else if (kind == theme_ui::Kind::fold) {
                auto& open = state.advanced[static_cast<size_t>(std::clamp(state.tab, 0, theme_ui::tab_count - 1))];
                open = !open;
                themeBuildOptions(); themeEnsureVisible(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
            }
            else if (kind == theme_ui::Kind::action) { if (state.card == 1 && state.options[static_cast<size_t>(state.row)].trash) themeClearWallpaper(); else themeAction(state.row); }
        }
        return;
    case VK_DELETE:
        if (!state.bar && count && state.options[static_cast<size_t>(state.row)].trash) { themeClearWallpaper(); return; }
        if (state.bar && state.item >= theme_ui::State::first_saved) themeDeleteLook(state.item - theme_ui::State::first_saved);
        return;
    case VK_HOME: case VK_END:
        if (!count || state.bar) return;
        state.row = key == VK_HOME ? 0 : count - 1;
        { const auto& o = state.options[static_cast<size_t>(state.row)]; state.card = o.kind == theme_ui::Kind::cards ? o.current : 0; }
        themeEnsureVisible(); changed();
        return;
    default: return;
    }
}

void Launcher::themeStudioChar(wchar_t ch) {
    auto& state = theme_;
    if (!state.open || !state.naming) return;
    if (ch < 32 || ch == 127 || state.name.size() >= 40 || std::wstring_view(L"<>:\"/\\|?*").find(ch) != std::wstring_view::npos) return;
    state.name.push_back(ch);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeStudioWheel(float amount) {
    auto& state = theme_;
    if (!state.open) return;
    themeTouch();
    const auto view = renderer_.viewport();
    const theme_ui::Layout layout{view.width, view.height};
    state.scroll = std::clamp(state.scroll + amount, 0.0f, layout.scrollLimit(state));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A press: the thing under the pointer. Sliders follow the pointer until it is released (themeStudioDrag).
void Launcher::themeStudioClick(float x, float y) {
    auto& state = theme_;
    themeTouch();
    const auto view = renderer_.viewport();
    const theme_ui::Layout layout{view.width, view.height};
    const auto hit = layout.hit(state, x, y);
    state.pressed = hit;
    using H = theme_ui::Hit;
    if (hit.kind >= H::option && hit.kind <= H::fold) { state.bar = false; state.row = hit.index; themeSyncExample(); }
    switch (hit.kind) {
    case H::close: themeStudio(false); return;
    case H::tab: themeSetTab(hit.index); return;
    case H::card: {
        state.bar = false; state.row = hit.index; state.card = hit.slot;
        const bool preview = state.options[static_cast<size_t>(hit.index)].id == Id::ui_sound;
        themeChooseCard(hit.index, hit.slot);
        if (!preview) audio_.navigate();
        return;
    }
    case H::toggle: state.bar = false; state.row = hit.index; themeToggle(hit.index); audio_.context(); return;
    case H::minus: case H::plus: {
        state.bar = false; state.row = hit.index;
        const bool preview = state.options[static_cast<size_t>(hit.index)].id == Id::ui_volume;
        themeSetLevel(hit.index, state.options[static_cast<size_t>(hit.index)].level + (hit.kind == H::plus ? 0.05f : -0.05f));
        if (!preview) audio_.navigate();
        return;
    }
    case H::track: state.bar = false; state.row = hit.index; state.dragging = true; themeSetLevel(hit.index, hit.level); return;
    case H::action: state.bar = false; state.row = hit.index; themeAction(hit.index); return;
    case H::trash: state.row = hit.index; themeClearWallpaper(); return;
    case H::fold: {
        state.bar = false; state.row = hit.index;
        auto& open = state.advanced[static_cast<size_t>(std::clamp(state.tab, 0, theme_ui::tab_count - 1))];
        open = !open;
        themeBuildOptions(); themeEnsureVisible(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    case H::revert: state.bar = true; state.item = theme_ui::State::undo_item; themeRevert(); return;
    case H::save: state.bar = true; state.item = theme_ui::State::save_item; themeBeginSave(); return;
    case H::chip: state.bar = true; state.item = theme_ui::State::first_saved + hit.index; themeLoadLook(hit.index); return;
    case H::chip_delete: themeDeleteLook(hit.index); return;
    case H::name_ok: themeSaveLook(); return;
    case H::name_cancel: state.naming = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    default: return;
    }
}

void Launcher::themeStudioDrag(float x, float y) {
    auto& state = theme_;
    if (!state.open || !state.dragging) return;
    themeTouch();
    const auto view = renderer_.viewport();
    const theme_ui::Layout layout{view.width, view.height};
    if (state.row < 0 || state.row >= static_cast<int>(state.options.size())) return;
    const auto track = layout.track(layout.option(state.options, state.row, state.scroll));
    (void)y;
    themeSetLevel(state.row, (x - track.left) / (track.right - track.left));
}

void Launcher::themeStudioRelease() { theme_.dragging = false; theme_.pressed = {}; }

void Launcher::themeStudioHover(float x, float y) {
    auto& state = theme_;
    if (!state.open) return;
    themeTouch();
    const auto view = renderer_.viewport();
    const theme_ui::Layout layout{view.width, view.height};
    const auto hit = layout.hit(state, x, y);
    if (hit == state.hover) return;
    state.hover = hit;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::themeStudioHot(float x, float y) const {
    if (!theme_.open) return false;
    const auto view = renderer_.viewport();
    const theme_ui::Layout layout{view.width, view.height};
    const auto hit = layout.hit(theme_, x, y);
    return hit.kind != theme_ui::Hit::none && hit.kind != theme_ui::Hit::option && hit.kind != theme_ui::Hit::name_field;
}

// Per frame: the opening, the tab pill, the arriving options, the scroll, the switches and sliders; and the
// studio's return from the wallpaper picker. True while something moves (the real home behind it always does).
bool Launcher::themeAnimate(float dt) {
    auto& state = theme_;
    if (state.resume) {
        if (fileBrowserOpen()) return false;
        if (screen_ == ScreenMode::shelves) {
            state.resume = false; state.open = true; state.appear = 1;
            if (state.current() == theme_ui::Tab::audio) {
                themeLoadAudio();
                if (state.row >= 0 && state.row < static_cast<int>(state.options.size()) &&
                    state.options[static_cast<size_t>(state.row)].id == Id::sound_themes) state.row = 0;
            }
            themeBuildOptions(); themeRefreshActive();
            if (state.current() == theme_ui::Tab::audio) themeEnsureVisible();
            return true;
        }
        if (screen_ != ScreenMode::artwork && !(state.current() == theme_ui::Tab::audio && settingsOpen())) { state = {}; saveSettings(); }
        return false;
    }
    if (!state.open) return false;
    const float k = 1.0f - std::exp(-dt * 14.0f);
    bool moving = false;
    const auto glide = [&](float& shown, float target, float rate) {
        if (std::abs(target - shown) < 0.002f) { shown = target; return; }
        shown += (target - shown) * rate; moving = true;
    };
    const auto rise = [&](float& value, float seconds) {
        if (value >= 1.0f) return;
        value = std::min(1.0f, value + dt / seconds); moving = true;
    };
    rise(state.appear, 0.34f);
    rise(state.tab_fade, 0.24f);
    rise(state.scene_in, 0.5f);
    const bool overlay = themeOverlayFocused();
    const bool panel = themePanelFocused();
    glide(state.bar_shown, overlay || settings_.panel_combined ? 0.0f : themeBarItem() || (state.current() == theme_ui::Tab::bar && !desktop_mode_) ? 1.0f : 0.0f, std::min(1.0f, k * 0.8f));
    glide(state.overlay_shown, overlay ? 1.0f : 0.0f, std::min(1.0f, k * 0.8f));
    glide(state.panel_shown, panel ? 1.0f : 0.0f, std::min(1.0f, k * 0.8f));
    glide(state.tab_pos, static_cast<float>(state.tab), k);
    glide(state.shown_scroll, state.scroll, k);
    const auto view = renderer_.viewport();
    const theme_ui::Layout layout{view.width, view.height};
    for (auto& o : state.options) {
        if (layout.strip(o)) glide(o.strip_shown, layout.stripTarget(o), k);
        glide(o.on_shown, o.on ? 1.0f : 0.0f, k);
        glide(o.level_shown, o.level, std::min(1.0f, k * 1.6f));
    }
    if (!desktop_mode_ && !state.naming && state.current() != theme_ui::Tab::audio) { // Quiet for 1.5 s: the preview walks along the tiles by itself.
        state.idle += dt;
        if (state.idle >= 1.5f) {
            if (!state.demoing) { state.demoing = true; state.demo_origin = selected_; state.demo_clock = 1.2f; state.demo_dir = 1; }
            state.demo_clock += dt;
            if (state.demo_clock >= 1.7f) { state.demo_clock = 0; themeDemoStep(); }
        }
    }
    return moving || (!desktop_mode_ && state.current() != theme_ui::Tab::audio);
}

void Launcher::themeTouch() {
    auto& state = theme_;
    state.idle = 0;
    if (!state.demoing) return;
    state.demoing = false;
    if (!desktop_mode_ && screen_ == ScreenMode::shelves && !cards_.empty()) focusCard(std::min(state.demo_origin, cards_.size() - 1));
}

// One step of the demo: along one row of the layout (a Flix row, a Metro page, XMB's tile row, the shelf), a few
// tiles to the right and back. Silent, and never into another row or page: that would scroll the whole layout.
void Launcher::themeDemoStep() {
    auto& state = theme_;
    if (cards_.size() < 2 || screen_ != ScreenMode::shelves) return;
    std::vector<size_t> track;
    if (flixActive()) {
        if (flix_row_ >= flix_rows_.size()) return;
        const auto& row = flix_rows_[flix_row_];
        for (size_t i = 0; i < row.count && row.begin + i < cards_.size(); ++i) track.push_back(row.begin + i);
    } else if (metroActive()) {
        if (selected_ >= metro_tiles_.size() || metro_tiles_.size() != cards_.size()) return;
        const auto& page = metro_pages_[metro_tiles_[selected_].page];
        for (size_t i = page.begin; i < page.begin + page.count && i < cards_.size(); ++i) track.push_back(i);
        std::stable_sort(track.begin(), track.end(), [&](size_t a, size_t b) {
            const auto &x = metro_tiles_[a].rect, &y = metro_tiles_[b].rect;
            return x.left != y.left ? x.left < y.left : x.top < y.top;
        });
    } else if (xmbActive()) {
        for (size_t i = 0; i < xmb_top_.size() && i < cards_.size(); ++i) track.push_back(i);
    } else {
        for (size_t i = 0; i < cards_.size(); ++i) track.push_back(i);
    }
    const auto here = std::find(track.begin(), track.end(), selected_);
    if (here == track.end() || track.size() < 2) return;
    const auto origin = std::find(track.begin(), track.end(), state.demo_origin);
    const int at = static_cast<int>(here - track.begin());
    const int low = origin == track.end() ? 0 : static_cast<int>(origin - track.begin());
    const int high = std::min(static_cast<int>(track.size()) - 1, low + 5);
    int next = at + state.demo_dir;
    if (next > high || next < low) { state.demo_dir = -state.demo_dir; next = at + state.demo_dir; }
    next = std::clamp(next, 0, static_cast<int>(track.size()) - 1);
    if (next != at) focusCard(track[static_cast<size_t>(next)]);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Paski, on one of the overlay's own options: the preview shows the overlay, not the bar.
bool Launcher::themeOverlayFocused() const {
    const auto& state = theme_;
    if (!state.open || desktop_mode_ || state.bar || state.row < 0 || state.row >= static_cast<int>(state.options.size())) return false;
    const auto id = state.options[static_cast<size_t>(state.row)].id;
    return id == Id::guide_overlay || id == Id::overlay_key || id == Id::overlay_pad;
}

// Side panel / drawer / glass / opacity options: show the real side panel in the live preview.
bool Launcher::themePanelFocused() const {
    const auto& state = theme_;
    if (!state.open || desktop_mode_ || state.bar || state.row < 0 || state.row >= static_cast<int>(state.options.size())) return false;
    const auto id = state.options[static_cast<size_t>(state.row)].id;
    return id == Id::panel_mode || id == Id::theme_glass_preset || id == Id::opacity || id == Id::fade || id == Id::glass ||
           id == Id::glass_colour || id == Id::glass_colour_level;
}

// The bottom bar's item behind the focused "Paski" option (0 for none): the preview shows the bar while it is
// focused, the circle on that item when it is in the bar.
uint32_t Launcher::themeBarItem() const {
    const auto& state = theme_;
    if (!state.open || desktop_mode_ || state.bar || state.row < 0 || state.row >= static_cast<int>(state.options.size())) return 0;
    using settings_ui::Id;
    switch (state.options[static_cast<size_t>(state.row)].id) {
    case Id::quick_bar_store: return quick_menu::bar_item::store;
    case Id::quick_bar_downloads: return quick_menu::bar_item::downloads;
    case Id::screenshots_bar: return quick_menu::bar_item::screenshots;
    case Id::quick_bar_controllers: return quick_menu::bar_item::controllers;
    case Id::quick_bar_audio: return quick_menu::bar_item::audio;
    case Id::music_bar: return quick_menu::bar_item::music;
    case Id::friends_bar: return quick_menu::bar_item::friends;
    case Id::quick_bar_widgets: return quick_menu::bar_item::widgets;
    default: return 0;
    }
}
