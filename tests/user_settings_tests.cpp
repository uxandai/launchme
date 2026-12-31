#include "../src/platform/user_config.hpp"
#include "../src/platform/hud_look.hpp"

#include <cmath>
#include <fstream>
#include <iterator>
#include <iostream>
#include <Windows.h>

int main() {
#ifdef __linux__
    const auto legacy_hud = parseAppSettings("hud_pins=cpu,gpu\nhud_cpu_load=0\nhud_gpu_load=0\n");
    if (!legacy_hud.hud_cpu_load || !legacy_hud.hud_gpu_load) return 415;
    const auto loads = parseAppSettings("hud_pins=\nhud_cpu_load=1\nhud_gpu_load=0\n");
    if (!loads.hud_cpu_load || loads.hud_gpu_load || !loads.hud_pins.empty()) return 416;
#endif
    // Themes are saved by id; the old numbered list maps "Brak" (10) and Horizons (11), and its
    // never-shipped themes fall back to the default (Horizons).
    if (AppSettings{}.music_theme != 1 ||
        parseAppSettings("music_track=none\n").music_theme != 0 ||
        parseAppSettings("music_track=exploratory-silence\n").music_theme != 2 ||
        parseAppSettings("music_track=gone\n").music_theme != 1 ||
        parseAppSettings("music_theme=9\n").music_theme != 1 ||
        parseAppSettings("music_theme=10\n").music_theme != 0 ||
        parseAppSettings("music_theme=11\n").music_theme != 1 ||
        parseAppSettings("music_theme=12\n").music_theme != 1 ||
        parseAppSettings("music_theme=-1\n").music_theme != 1 ||
        parseAppSettings("music_theme=4junk\n").music_theme != 1 ||
        parseAppSettings("music_track=none\nmusic_theme=11\n").music_theme != 0 ||
        parseAppSettings("music_theme=11\nmusic_track=none\n").music_theme != 0) return 7;
    {
        AppSettings saved; saved.music_theme = 2;
        const auto file = std::filesystem::temp_directory_path() / L"launchme-music-track-test.ini";
        if (!saveAppSettings(saved, file) || loadAppSettings(file).music_theme != 2) return 7;
        std::error_code error; std::filesystem::remove(file, error);
    }
    {
        // A damaged settings.ini (part zeroed, or no key=value at all) is no fresh start: marked, so
        // its first save keeps it as settings.unreadable.ini instead of replacing it unseen.
        const auto folder = std::filesystem::temp_directory_path() / (L"launchme-settings-damaged-" + std::to_wstring(GetCurrentProcessId()));
        std::error_code error; std::filesystem::create_directories(folder, error);
        const auto file = folder / L"settings.ini";
        const auto write = [&](std::string_view bytes) { std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size())); };
        write(std::string_view("quick_resume=1\n\0\0\0\0", 19));
        const auto zeroed = loadAppSettings(file);
        if (!zeroed.load_failed || !zeroed.quick_resume) return 300; // What parsed is kept.
        write("\x89PNG garbage without settings");
        if (!loadAppSettings(file).load_failed) return 301;
        write("quick_resume=1\n");
        if (loadAppSettings(file).load_failed) return 302;
        write(std::string_view("quick_resume=1\n\0\0", 17));
        if (!saveAppSettings(loadAppSettings(file), file) || !std::filesystem::exists(folder / L"settings.unreadable.ini")) return 303;
        std::filesystem::remove_all(folder, error);
    }
    {   // Discord's channels opened last: a bar in a name does not break the line, a wrong line is left out.
        AppSettings saved;
        saved.discord_channels = {{"300000000000000001", "400000000000000001", L"og\u00f3lny", L"Ekipa | gry", L"https://cdn.discordapp.com/icons/3/i.webp?size=96"}, {"300000000000000002", "400000000000000002", L"raid", L"", L""}};
        const auto file = std::filesystem::temp_directory_path() / L"launchme-discord-channels-test.ini";
        if (!saveAppSettings(saved, file)) return 310;
        auto expected = saved.discord_channels; expected[0].place = L"Ekipa / gry";
        if (loadAppSettings(file).discord_channels != expected) return 311;
        std::error_code error; std::filesystem::remove(file, error);
        if (!parseAppSettings("discord_channel=1 2 |a|b\ndiscord_channel=300000000000000001\ndiscord_channel=300000000000000001 400000000000000001 ||b\n").discord_channels.empty()) return 312;
        if (parseAppSettings("discord_channel=300000000000000001 400000000000000001 https://elsewhere.example/a.png|a|b\n").discord_channels.at(0).icon != L"") return 313;
    }
    if (AppSettings{}.ui_sound || AppSettings{}.toast_sound || AppSettings{}.boot_sound ||
        parseAppSettings("ui_sound=3\n").ui_sound || parseAppSettings("toast_sound=-1\n").toast_sound ||
        parseAppSettings("boot_sound=2\n").boot_sound || parseAppSettings("boot_sound=1junk\n").boot_sound ||
        parseAppSettings(" boot_sound = 1 \r\n").boot_sound) return 29; // One built-in start sound ("Brak") is left.
    const auto style = parseDrawerStyle("# appearance\n drawer_opacity = 0.74\r\n"
                                        "drawer_fade_fraction=0.24\n");
    if (std::abs(style.opacity - 0.74f) > 0.001f ||
        std::abs(style.fade_fraction - 0.24f) > 0.001f) {
        std::cerr << "Drawer appearance was not loaded from settings\n";
        return 1;
    }
    const auto invalid = parseDrawerStyle("drawer_opacity=oops\ndrawer_fade_fraction=-10\n");
    if (std::abs(invalid.opacity - 0.9f) > 0.001f ||
        std::abs(invalid.fade_fraction - 0.06f) > 0.001f) {
        std::cerr << "Invalid or out-of-range drawer settings were not handled\n";
        return 1;
    }
    const auto config = parseAppSettings("show_uninstalled=0\nshow_emulation=0\nfont_family=Arial\n"
                                         "accent_color=#AABBCC\nui_accent_color=#4B8ED9\nhome_layout=xmb\nhidden_collections=user-collections.foo\n"
                                         "collection_order=user-collections.bar,user-collections.foo\n");
    if (config.show_uninstalled || config.show_emulation || config.font_family != L"Arial" ||
        config.cover_accent_rgb != 0xAABBCC || config.ui_accent_rgb != 0x4B8ED9 ||
        config.home_layout != AppSettings::HomeLayout::xmb || parseAppSettings("home_layout=psp\n").home_layout != AppSettings::HomeLayout::shelves ||
        !config.hidden_collections.contains("user-collections.foo") ||
        config.collection_order.size() != 2) {
        std::cerr << "Launcher appearance/library settings were not parsed\n";
        return 1;
    }
    const auto trimmed = parseAppSettings("\xef\xbb\xbf show_store = 1\r\n music_volume = 0.23 \n show_emulation=garbage\npc_platforms=gog,epic,unknown\n");
    if (!trimmed.show_store || std::abs(trimmed.music_volume - 0.23f) > 0.001f || !trimmed.show_emulation ||
        trimmed.enabled_pc_sources != std::unordered_set<std::string>{"gog", "epic"}) return 2;
    // Experimental quick resume is opt-in and survives a save/load round trip.
    if (AppSettings{}.quick_resume || !parseAppSettings("quick_resume=1\n").quick_resume || parseAppSettings("quick_resume=yes\n").quick_resume) return 9;
    const auto root = std::filesystem::temp_directory_path() / (L"launchme-settings-" + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{root};
    const auto file = root / "settings.ini";
    {
        // The desktop sidebar's folded and opened groups, every one of them (Platformy opened stays opened).
        auto groups = config;
        groups.desktop_collapsed = {"library", "recent"};
        groups.desktop_expanded = {"platforms", "emulation", "collections", "developers"};
        groups.tile_backgrounds = {"console:Game Boy", "source:steam"};
        groups.tile_logos = {"local:abc"};
        groups.hidden_sidebar = {"source:gog"};
        groups.hidden_band = {"42:collection"};
        if (!saveAppSettings(groups, file)) return 160;
        const auto read = loadAppSettings(file);
        if (read.tile_backgrounds != groups.tile_backgrounds || read.tile_logos != groups.tile_logos ||
            read.hidden_sidebar != groups.hidden_sidebar || read.hidden_band != groups.hidden_band) return 312;
        if (read.desktop_collapsed != groups.desktop_collapsed || read.desktop_expanded != groups.desktop_expanded) return 161;
    }
    {
        auto feed = config;
        feed.companion_feed_folder = L"C:\\Zdjęcia\\companion_feed";
        if (!AppSettings{}.companion_feed_folder.empty() || !saveAppSettings(feed, file) || loadAppSettings(file).companion_feed_folder != feed.companion_feed_folder ||
            !parseAppSettings("companion_feed_folder=\n").companion_feed_folder.empty()) return 150;
        feed.setCompanionImportFolder(L"C:\\Zdjęcia\\companion_import");
        if (!saveAppSettings(feed, file)) return 151;
        const auto imported = loadAppSettings(file);
        if (imported.companion_import_folder != feed.companion_import_folder ||
            imported.companion_photo_folder != (std::filesystem::path(feed.companion_import_folder) / L"photos").wstring() ||
            imported.companion_feed_folder != (std::filesystem::path(feed.companion_import_folder) / L"feed").wstring()) return 152;
        const auto ordered = parseAppSettings("companion_import_folder=C:\\import\ncompanion_photo_folder=C:\\old-photos\ncompanion_feed_folder=C:\\old-feed\n");
        if (ordered.companion_photo_folder != (std::filesystem::path(L"C:\\import") / L"photos").wstring() ||
            ordered.companion_feed_folder != (std::filesystem::path(L"C:\\import") / L"feed").wstring()) return 153;
        feed.setCompanionImportFolder({});
        if (!saveAppSettings(feed, file) || !loadAppSettings(file).companion_photo_folder.empty() || !loadAppSettings(file).companion_feed_folder.empty()) return 154;
    }
    if (!parseAppSettings("").glance || !parseAppSettings("glance=bad\n").glance || parseAppSettings("glance=0\n").glance) return 90;
    if (!parseAppSettings("").plugin_notices || parseAppSettings("plugin_notices=0\n").plugin_notices) return 90;
    for (bool enabled : {false,true}) {
        auto chosen = config; chosen.glance = enabled;
        if (!saveAppSettings(chosen,file) || loadAppSettings(file).glance != enabled) return 91;
    }
    // Companions by key (any number of them): the chosen one (none by default: the app takes the
    // first by key) and each one's costume; the first version's white/red are Yuki/Akane.
    {
        const AppSettings fresh;
        if (!fresh.companion_look.empty() || !fresh.companion_guests || fresh.companion_model_info || !fresh.companion_memory || !fresh.companion_notes) return 92;
        const auto own = parseAppSettings("companion_look=hana\ncompanion_persona_mei=kuudere\ncompanion_guests=0\n"); // Characters are not settings.
        if (own.companion_look != "hana" || own.companion_guests) return 94;
        if (!parseAppSettings("companion_look=../x\n").companion_look.empty() || parseAppSettings("companion_look=white\n").companion_look != "yuki" ||
            parseAppSettings("companion_look=red\n").companion_look != "akane") return 93;
        auto chosen = config;
        chosen.companion_look = "rin";
        chosen.companion_guests = false; chosen.companion_debug = true;
        chosen.companion_gamification = true;
        chosen.companion_costumes = {{"hana", "costume_10_kimono"}};
        const auto loaded = saveAppSettings(chosen, file) ? loadAppSettings(file) : AppSettings{};
        if (loaded.companion_look != "rin" || loaded.companion_guests || !loaded.companion_debug || fresh.companion_debug) return 95;
        if (!loaded.companion_gamification || !fresh.companion_gamification || !parseAppSettings("companion_gamification=2\n").companion_gamification ||
            parseAppSettings("companion_gamification=0\n").companion_gamification) return 96;
        // Who she talks with: a name or nickname (one clean line, ≤ 40 characters) and a gender (auto by default).
        {
            auto named = config;
            named.companion_user_name = L"Marek \u2039x|y\u203A";
            named.companion_user_name = companionUserName(named.companion_user_name);
            named.companion_user_gender = AppSettings::CompanionUserGender::female;
            const auto back = saveAppSettings(named, file) ? loadAppSettings(file) : AppSettings{};
            if (named.companion_user_name != L"Marek xy" || back.companion_user_name != L"Marek xy" ||
                back.companion_user_gender != AppSettings::CompanionUserGender::female || fresh.companion_user_gender != AppSettings::CompanionUserGender::automatic ||
                !fresh.companion_user_name.empty() || companionUserName(L"  Ola\n  Nowak  ") != L"Ola Nowak" ||
                companionUserName(std::wstring(60, L'a')).size() != 40 ||
                parseAppSettings("companion_user_gender=male\n").companion_user_gender != AppSettings::CompanionUserGender::male ||
                parseAppSettings("companion_user_gender=bogus\n").companion_user_gender != AppSettings::CompanionUserGender::automatic) return 101;
        }
        // Her costume: a folder name only (costume_…); anything else stays the basic outfit.
        const auto dressed = parseAppSettings("companion_costume_rin=costume_05_maid\ncompanion_costume_hana=../evil\ncompanion_costume_Bad=costume_01\n");
        if (loaded.companion_costumes != chosen.companion_costumes || dressed.companion_costumes.size() != 1 || dressed.companion_costumes.at("rin") != "costume_05_maid") return 97;
        // Her photos: from a folder or off (ComfyUI's are gone).
        if (parseAppSettings("companion_photos=comfyui\n").companion_photos != AppSettings::CompanionPhotos::off ||
            parseAppSettings("companion_photos=folder\n").companion_photos != AppSettings::CompanionPhotos::folder) return 98;
        // Her ElevenLabs voice: a model for all (empty: each one's own) and voices picked per companion;
        // VOICEVOX's old lines are skipped.
        auto voiced = config;
        voiced.companion_voice = AppSettings::CompanionVoice::chat;
        voiced.companion_voice_model = "eleven_v4";
        voiced.companion_voice_ids = {{"hana", "cgSgspJ2msm6clMCkdW9"}};
        const auto heard = saveAppSettings(voiced, file) ? loadAppSettings(file) : AppSettings{};
        if (heard.companion_voice != AppSettings::CompanionVoice::chat || heard.companion_voice_model != "eleven_v4" ||
            heard.companion_voice_ids != voiced.companion_voice_ids || !fresh.companion_voice_model.empty() || !fresh.companion_voice_ids.empty()) return 99;
        const auto odd = parseAppSettings("companion_voice_engine=hybrid_pl\ncompanion_voice_style=6\ncompanion_voice_model=Bad Model\n"
                                          "companion_voice_id_rin=abc/../x\ncompanion_voice_id_Bad=abc\ncompanion_voice_id_mei=Xb7hH8MSUJpSbSDYk0k2\n");
        if (!odd.companion_voice_model.empty() || odd.companion_voice_ids.size() != 1 || odd.companion_voice_ids.at("mei") != "Xb7hH8MSUJpSbSDYk0k2") return 100;
        // Where they live: one city for all (empty: each her own) and per companion ("home": her own).
        auto moved = config;
        moved.companion_city = "los-angeles";
        moved.companion_cities = {{"hana", "tokyo"}, {"rin", "home"}};
        const auto housed = saveAppSettings(moved, file) ? loadAppSettings(file) : AppSettings{};
        if (housed.companion_city != "los-angeles" || housed.companion_cities != moved.companion_cities || !fresh.companion_city.empty() ||
            !fresh.companion_cities.empty()) return 102;
        const auto bad = parseAppSettings("companion_city=Los Angeles\ncompanion_city_Bad=tokyo\ncompanion_city_mei=osaka\ncompanion_city_rin=../x\n");
        if (!bad.companion_city.empty() || bad.companion_cities.size() != 1 || bad.companion_cities.at("mei") != "osaka") return 103;
    }
    if (parseAppSettings("windowed=no\n").windowed || !parseAppSettings("windowed=1\n").windowed) return 60;
    for (const bool windowed : {false, true}) {
        auto chosen = config; chosen.windowed = windowed;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).windowed != windowed) return 61;
    }
    // The launch picture is always on: its old switch (and the older cd_loading key) is ignored and
    // never written again.
    if (!AppSettings{}.launch_animation || !parseAppSettings("").launch_animation ||
        !parseAppSettings("launch_animation=0\n").launch_animation || !parseAppSettings(" cd_loading = 0 \r\n").launch_animation) return 44;
    {
        auto chosen = config; chosen.launch_animation = false;
        if (!saveAppSettings(chosen, file) || !loadAppSettings(file).launch_animation) return 45;
    }
    // The default game action is Szczegóły; the earlier key (it saved "launch" for everyone) is
    // ignored, a choice made since is kept.
    if (AppSettings{}.accept_action != AppSettings::AcceptAction::details ||
        parseAppSettings("accept_action=launch\n").accept_action != AppSettings::AcceptAction::details ||
        parseAppSettings("game_action=launch\n").accept_action != AppSettings::AcceptAction::launch) return 146;
    for (const auto action : {AppSettings::AcceptAction::launch, AppSettings::AcceptAction::details}) {
        auto chosen = config; chosen.accept_action = action;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).accept_action != action) return 147;
    }
    // Silent Steam launch is enabled by default; only strict 0/1 values are read.
    if (!AppSettings{}.steam_silent_launch || !parseAppSettings("").steam_silent_launch ||
        !parseAppSettings("steam_silent_launch=off\n").steam_silent_launch ||
        parseAppSettings(" steam_silent_launch = 0 \r\n").steam_silent_launch) return 64;
    for (const bool enabled : {false, true}) {
        auto chosen = config; chosen.steam_silent_launch = enabled;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).steam_silent_launch != enabled) return 65;
    }
    // Hiding to the tray while playing is opt-in, strict 0/1 too.
    if (AppSettings{}.hide_while_playing || parseAppSettings("hide_while_playing=yes\n").hide_while_playing ||
        !parseAppSettings("hide_while_playing=1\n").hide_while_playing) return 155;
    if (AppSettings{}.close_to_tray || !parseAppSettings("close_to_tray=1\nclose_to_tray_told=1\n").close_to_tray ||
        !parseAppSettings("close_to_tray=1\nclose_to_tray_told=1\n").close_to_tray_told) return 15501;
    // Standalone sessions whose saves are still to go up (Aurelia): app ids alone.
    if (!AppSettings{}.aurelia_cloud_pending.empty() ||
        parseAppSettings("aurelia_cloud_pending=902\naurelia_cloud_pending=../x\n").aurelia_cloud_pending != std::unordered_set<std::string>{"902"}) return 15502;
    {
        auto chosen = config; chosen.aurelia_cloud_pending = {"902", "620"};
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).aurelia_cloud_pending != chosen.aurelia_cloud_pending) return 15503;
    }
    // The desktop sidebar's entries (shown by default) and the Widżety's Discord client (absolute paths only).
    {
        const AppSettings defaults;
        if (!defaults.desktop_sidebar_store || !defaults.desktop_sidebar_platforms || !defaults.desktop_sidebar_studios || !defaults.discord_program.empty()) return 15504;
        auto chosen = config; chosen.desktop_sidebar_store = false; chosen.desktop_sidebar_studios = false;
        chosen.discord_program = std::filesystem::temp_directory_path() / L"Vesktop" / L"Vesktop.exe";
        if (!saveAppSettings(chosen, file)) return 15505;
        const auto loaded = loadAppSettings(file);
        if (loaded.desktop_sidebar_store || !loaded.desktop_sidebar_platforms || loaded.desktop_sidebar_studios || loaded.discord_program != chosen.discord_program) return 15506;
        if (!parseAppSettings("discord_program=Vesktop.exe\n").discord_program.empty()) return 15507;
    }
    for (const bool enabled : {false, true}) {
        auto chosen = config; chosen.hide_while_playing = enabled;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).hide_while_playing != enabled) return 156;
    }
    { std::error_code removed; std::filesystem::remove(file, removed); }
    // First-run walkthrough: only a missing file is a first start; older files count as done.
    if (std::filesystem::exists(file) || loadAppSettings(file).tour_done || !AppSettings{}.tour_done ||
        !parseAppSettings("show_store=1\n").tour_done || parseAppSettings("tour_done=0\n").tour_done ||
        !parseAppSettings("tour_done=no\n").tour_done) return 39;
    {
        AppSettings pending; pending.tour_done = false;
        if (!saveAppSettings(pending, file) || loadAppSettings(file).tour_done) return 40;
        pending.tour_done = true;
        if (!saveAppSettings(pending, file) || !loadAppSettings(file).tour_done) return 41;
        std::error_code removed; std::filesystem::remove(file, removed);
    }
    const auto widgets = parseAppSettings("widget_layout=cpu:icon,example.plugin/widget:wide,steam:square,cpu:wide,broken:huge,=bad:icon\n");
    // Processor, graphics card and FPS are one widget now ("perf", the first one's size); ":off" keeps a hidden one.
    if (widgets.widget_layout != std::vector<widgets::Preference>{{"perf", widgets::Size::icon}, {"example.plugin/widget", widgets::Size::wide}, {"steam", widgets::Size::square}} ||
        !saveAppSettings(widgets, file) || loadAppSettings(file).widget_layout != widgets.widget_layout) return 36;
    const auto hidden_widgets = parseAppSettings("widget_layout=gpu:wide:off,fps:icon,discord:square:off,media:wide\n");
    if (hidden_widgets.widget_layout != std::vector<widgets::Preference>{{"perf", widgets::Size::wide, true}, {"discord", widgets::Size::square, true}, {"media", widgets::Size::wide}} ||
        !saveAppSettings(hidden_widgets, file) || loadAppSettings(file).widget_layout != hidden_widgets.widget_layout) return 236;
    const auto overlay_defaults = parseAppSettings("guide_overlay=yes\ngame_fps=on\ngame_fps_low=true\ngame_fps_corner=4\n");
    if (overlay_defaults.guide_overlay || overlay_defaults.game_fps || overlay_defaults.game_fps_low) return 33;
    // Legacy pin/corner keys are ignored. They cannot enable a separate HUD.
    for (const bool low : {false, true}) {
        auto overlay = parseAppSettings("guide_overlay=1\ngame_fps=1\ngame_fps_low=1\ngame_fps_pinned=1\ngame_fps_corner=3\n");
        overlay.game_fps_low = low;
        if (!saveAppSettings(overlay, file)) return 34;
        const auto restored = loadAppSettings(file);
        if (!restored.guide_overlay || !restored.game_fps || restored.game_fps_low != low || restored.quick_resume) return 35;
    }
    // Permanent categories are opt-in and remembered even while another home layout is selected.
    if (parseAppSettings("").show_categories || parseAppSettings("show_categories=yes\n").show_categories ||
        !parseAppSettings(" show_categories = 1 \r\n").show_categories) return 22;
    for (const bool enabled : {false, true}) {
        auto chosen = config; chosen.show_categories = enabled;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).show_categories != enabled ||
            loadAppSettings(file).home_layout != chosen.home_layout) return 23;
    }
    // XMB keeps its artwork and size preferences even when another layout is selected.
    using XmbSize = AppSettings::XmbSize;
    if (parseAppSettings("").xmb_posters || parseAppSettings("xmb_posters=yes\n").xmb_posters ||
        !parseAppSettings(" xmb_posters = 1 \r\n").xmb_posters ||
        parseAppSettings("xmb_size=unknown\n").xmb_size != 110 ||
        parseAppSettings("xmb_size=small\n").xmb_size != XmbSize::compact ||
        parseAppSettings(" xmb_size = large \r\n").xmb_size != XmbSize::large) return 24;
    for (const auto size : {XmbSize::compact, XmbSize::normal, XmbSize::large})
        for (const bool posters : {false, true}) {
            auto chosen = config; chosen.home_layout = AppSettings::HomeLayout::shelves;
            chosen.xmb_posters = posters; chosen.xmb_size = size;
            if (!saveAppSettings(chosen, file)) return 25;
            const auto loaded = loadAppSettings(file);
            if (loaded.xmb_size != size || loaded.xmb_posters != posters || loaded.home_layout != chosen.home_layout) return 26;
        }
    // Flix: two tile sizes, also kept while another layout is selected.
    // In percent since 0.9.25; the words of older files are read, nonsense is not.
    if (parseAppSettings("xmb_size=115\n").xmb_size != 115 || parseAppSettings("shelves_size=70\n").shelves_size != 70 ||
        parseAppSettings("shelves_size=200\nshelves_lift=90\n").shelves_size != 110 || parseAppSettings("shelves_lift=12\n").shelves_lift != 12 ||
        parseAppSettings("shelves_lift=90\n").shelves_lift || parseAppSettings("flix_size=1x\n").flix_size != 100) return 31;
    {
        auto chosen = config; chosen.shelves_size = 125; chosen.shelves_lift = 14; chosen.shelves_logo_center = true;
        if (!saveAppSettings(chosen, file)) return 32;
        const auto loaded = loadAppSettings(file);
        if (loaded.shelves_size != 125 || loaded.shelves_lift != 14 || !loaded.shelves_logo_center) return 32;
    }
    using FlixSize = AppSettings::FlixSize;
    if (parseAppSettings("").flix_size != FlixSize::normal || parseAppSettings("flix_size=small\n").flix_size != FlixSize::normal ||
        parseAppSettings(" flix_size = large \r\n").flix_size != FlixSize::large ||
        parseAppSettings("flix_size=large\nflix_size=default\n").flix_size != FlixSize::normal) return 31;
    for (const auto size : {FlixSize::normal, FlixSize::large}) {
        auto chosen = config; chosen.home_layout = AppSettings::HomeLayout::xmb; chosen.flix_size = size;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).flix_size != size) return 32;
    }
    if (parseAppSettings("exit_style=spin\ntv_text=3\nless_motion=x\n").exit_style != AppSettings::ExitStyle::trail || parseAppSettings("tv_text=3\n").tv_text ||
        parseAppSettings("less_motion=900\n").less_motion != 511 || !parseAppSettings("").boot_logo || !parseAppSettings("").ui_sound_jingles) return 72;
    // The logo at the start: on once for everybody but those with a video or less motion; a later choice stays.
    if (!parseAppSettings("boot_logo=0\n").boot_logo || parseAppSettings("boot_logo=0\nboot_logo_offered=1\n").boot_logo || parseAppSettings("boot_logo=0\nless_motion=1\n").boot_logo ||
        parseAppSettings("boot_logo=0\nboot_video_random=1\n").boot_logo || !parseAppSettings("boot_logo=1\nboot_logo_offered=1\nless_motion=1\n").boot_logo) return 74;
    {
        auto chosen = config; chosen.boot_logo = false;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).boot_logo) return 74;
    }
    for (const auto style : {AppSettings::ExitStyle::trail, AppSettings::ExitStyle::smear, AppSettings::ExitStyle::tv, AppSettings::ExitStyle::tiles}) {
        auto chosen = config; chosen.exit_style = style; chosen.tv_text = 2; chosen.less_motion = 5;
        chosen.boot_logo = chosen.quick_bar_fold = chosen.dualsense_game_light = true; chosen.ui_sound_keys = chosen.ui_sound_jingles = false;
        if (!saveAppSettings(chosen, file)) return 73;
        const auto loaded = loadAppSettings(file);
        if (loaded.exit_style != style || loaded.tv_text != 2 || loaded.less_motion != 5 || !loaded.boot_logo || !loaded.quick_bar_fold ||
            !loaded.dualsense_game_light || loaded.ui_sound_keys || loaded.ui_sound_jingles) return 73;
    }
    using Shape = AppSettings::TileShape;
    if (parseAppSettings("").tile_shape != Shape::squircle ||
        parseAppSettings("tile_shape=unknown\n").tile_shape != Shape::squircle ||
        parseAppSettings(" tile_shape = rounded \r\n").tile_shape != Shape::rounded ||
        parseAppSettings("tile_shape=square\n").tile_shape != Shape::square) return 20;
    for (const auto shape : {Shape::squircle, Shape::rounded, Shape::square}) {
        auto chosen = config; chosen.tile_shape = shape;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).tile_shape != shape) return 21;
    }
    if (!saveAppSettings(config, file)) return 3;
    const auto loaded = loadAppSettings(file);
    if (loaded.font_family != config.font_family || loaded.hidden_collections != config.hidden_collections ||
        loaded.collection_order != config.collection_order || loaded.cover_accent_rgb != config.cover_accent_rgb ||
        loaded.ui_accent_rgb != config.ui_accent_rgb || loaded.home_layout != config.home_layout || loaded.quick_resume) return 4;
    auto experimental = config; experimental.quick_resume = true;
    if (!saveAppSettings(experimental, file) || !loadAppSettings(file).quick_resume || !saveAppSettings(config, file)) return 10;
    // Steam Controller without Steam: opt-in, strict 0/1, survives a round trip.
    if (AppSettings{}.steam_controller || !parseAppSettings(" steam_controller = 1 \r\n").steam_controller ||
        parseAppSettings("steam_controller=on\n").steam_controller || loadAppSettings(file).steam_controller) return 27;
    experimental = config; experimental.steam_controller = true; experimental.steam_controller_prompt_dismissed = true;
    if (!saveAppSettings(experimental, file) || !loadAppSettings(file).steam_controller || !loadAppSettings(file).steam_controller_prompt_dismissed || !saveAppSettings(config, file)) return 28;
    // DualSense over Bluetooth: the bridge, its speaker and the dismissed offer are off by default and survive a round trip.
    if (parseAppSettings("dualsense_bt_speaker=1\n").dualsense_bt_mic || AppSettings{}.dualsense_bt_bridge || AppSettings{}.dualsense_bt_speaker || AppSettings{}.dualsense_bt_prompt_dismissed ||
        !parseAppSettings("dualsense_bt_bridge=1\ndualsense_bt_speaker=1\ndualsense_bt_prompt_dismissed=1\n").dualsense_bt_speaker ||
        parseAppSettings("dualsense_bt_bridge=on\n").dualsense_bt_bridge || loadAppSettings(file).dualsense_bt_bridge) return 15508;
    experimental = config;
    experimental.dualsense_bt_bridge = experimental.dualsense_bt_mic = experimental.dualsense_bt_speaker = experimental.dualsense_bt_prompt_dismissed = true;
    if (const auto saved = saveAppSettings(experimental, file) ? loadAppSettings(file) : AppSettings{};
        !saved.dualsense_bt_bridge || !saved.dualsense_bt_mic || !saved.dualsense_bt_speaker || !saved.dualsense_bt_prompt_dismissed || !saveAppSettings(config, file)) return 15509;
    // Its haptics strength: 100 % by default, only the offered steps are taken, and it survives a round trip.
    if (AppSettings{}.dualsense_bt_haptics != 100 || parseAppSettings("dualsense_bt_haptics=200\n").dualsense_bt_haptics != 200 ||
        parseAppSettings("dualsense_bt_haptics=120\n").dualsense_bt_haptics != 100 || parseAppSettings("dualsense_bt_haptics=x\n").dualsense_bt_haptics != 100)
        return 15510;
    experimental = config;
    experimental.dualsense_bt_haptics = 300;
    if (!saveAppSettings(experimental, file) || loadAppSettings(file).dualsense_bt_haptics != 300 || !saveAppSettings(config, file)) return 15511;
    // DSX UDP receiver (on by default) and per-pad DualSense lightbar colours survive a round trip.
    if (!AppSettings{}.dualsense_dsx_udp || parseAppSettings("dualsense_dsx_udp=0\n").dualsense_dsx_udp) return 15512;
    {
        const auto parsed = parseAppSettings("dualsense_color_aabbccddeeff=22c55e\ndualsense_color_112233445566=off\ndualsense_color_bad=xyz\n");
        if (parsed.dualsense_colors.size() != 2 || parsed.dualsense_colors.at("aabbccddeeff") != 0x22c55eu ||
            parsed.dualsense_colors.at("112233445566") != 0x01000000u) return 15513;
        experimental = config;
        experimental.dualsense_dsx_udp = false;
        experimental.dualsense_colors["aabbccddeeff"] = 0xE62E2Du;
        experimental.dualsense_colors["112233445566"] = 0x01000000u;
        const auto saved = saveAppSettings(experimental, file) ? loadAppSettings(file) : AppSettings{};
        if (saved.dualsense_dsx_udp || saved.dualsense_colors.size() != 2 ||
            saved.dualsense_colors.at("aabbccddeeff") != 0xE62E2Du ||
            saved.dualsense_colors.at("112233445566") != 0x01000000u || !saveAppSettings(config, file)) return 15514;
    }
    // Springy focus outline: opt-out, strict 0/1, survives a round trip.
    if (!AppSettings{}.focus_spring || !parseAppSettings("focus_spring=1\n").focus_spring ||
        !parseAppSettings("focus_spring=true\n").focus_spring || !loadAppSettings(file).focus_spring) return 29;
    if (AppSettings{}.tv_scheme != AppSettings::Scheme::dark || AppSettings{}.desktop_scheme != AppSettings::Scheme::dark) return 31;
    experimental = config; experimental.tv_scheme = AppSettings::Scheme::light; experimental.desktop_scheme = AppSettings::Scheme::system;
    if (!saveAppSettings(experimental, file) || loadAppSettings(file).tv_scheme != AppSettings::Scheme::light ||
        loadAppSettings(file).desktop_scheme != AppSettings::Scheme::system) return 31;
    experimental = config; experimental.tv_square = true;
    if (AppSettings{}.tv_square || AppSettings{}.desktop_square || !saveAppSettings(experimental, file) ||
        !loadAppSettings(file).tv_square || loadAppSettings(file).desktop_square) return 31;
    experimental = config; experimental.glass_sweep = true;
    if (AppSettings{}.glass_sweep || !saveAppSettings(experimental, file) || !loadAppSettings(file).glass_sweep) return 30;
    experimental = config; experimental.dualsense_game_light = true;
    if (AppSettings{}.dualsense_game_light || !saveAppSettings(experimental, file) || !loadAppSettings(file).dualsense_game_light) return 30;
    experimental = config; experimental.focus_spring = false;
    if (!saveAppSettings(experimental, file) || loadAppSettings(file).focus_spring || !saveAppSettings(config, file)) return 30;
    // 1.2.0: the side panel, Szczegóły w oknie, the settings' tiles on top, the glass tint, Blades with its categories.
    {
        const AppSettings plain;
        if (!plain.hints_clean || parseAppSettings("hints_clean=0\n").hints_clean) return 269;
        if (!plain.panel_combined || plain.details_window || plain.settings_icons_top || plain.glass_rgb || plain.blades_categories) return 260;
        auto pack = config;
        pack.home_layout = AppSettings::HomeLayout::blades;
        pack.panel_combined = pack.details_window = pack.settings_icons_top = pack.blades_categories = true;
        pack.glass_rgb = 0x2A6FB0; pack.glass_rgb_level = 0.6f;
        pack.hints_clean = false;
        if (!saveAppSettings(pack, file)) return 261;
        const auto read = loadAppSettings(file);
        if (read.home_layout != AppSettings::HomeLayout::blades || !read.panel_combined || !read.details_window || !read.settings_icons_top ||
            !read.blades_categories || read.hints_clean || read.glass_rgb != 0x2A6FB0 || std::abs(read.glass_rgb_level - 0.6f) > 0.001f) return 262;
        const auto junk = parseAppSettings("glass_color=blue\nglass_color_level=nan\npanel_combined=yes\n");
        if (junk.glass_rgb || junk.glass_rgb_level != plain.glass_rgb_level || !junk.panel_combined || parseAppSettings("glass_color_level=7\n").glass_rgb_level != 1.0f ||
            parseAppSettings("glass_color=#000000\n").glass_rgb != 0x010101 || !saveAppSettings(config, file)) return 263;
    }
    // Frames around dialogs, context menus and the walkthrough: off by default, strict 0/1, survives a round trip.
    if (AppSettings{}.panel_borders || !parseAppSettings(" panel_borders = 1 \r\n").panel_borders ||
        parseAppSettings("panel_borders=on\n").panel_borders || loadAppSettings(file).panel_borders) return 42;
    auto framed = config; framed.panel_borders = true;
    if (!saveAppSettings(framed, file) || !loadAppSettings(file).panel_borders || !saveAppSettings(config, file)) return 43;
    // Screen entrances are on for both new and legacy settings; malformed values
    // retain that default, and an explicit opt-out survives restarting the app.
    if (!AppSettings{}.screen_transitions || !parseAppSettings("").screen_transitions ||
        !parseAppSettings("screen_transitions=off\n").screen_transitions ||
        parseAppSettings(" screen_transitions = 0 \r\n").screen_transitions) return 69;
    for (const bool enabled : {false, true}) {
        auto transitions = config; transitions.screen_transitions = enabled;
        if (!saveAppSettings(transitions, file) || loadAppSettings(file).screen_transitions != enabled) return 70;
    }
    if (!saveAppSettings(config, file)) return 71;
    // Console tiles on their platform colour: on by default (also without the key), strict 0/1, survives a round trip.
    if (!AppSettings{}.console_colors || parseAppSettings(" console_colors = 0 \r\n").console_colors ||
        !parseAppSettings("console_colors=off\n").console_colors || !loadAppSettings(file).console_colors) return 46;
    auto dark = config; dark.console_colors = false;
    if (!saveAppSettings(dark, file) || loadAppSettings(file).console_colors || !saveAppSettings(config, file)) return 47;
    // Steam's hidden and private games: off by default, strict 0/1, survives a round trip.
    if (AppSettings{}.show_private || !parseAppSettings(" show_private = 1 \r\n").show_private ||
        parseAppSettings("show_private=yes\n").show_private || loadAppSettings(file).show_private) return 37;
    auto revealed = config; revealed.show_private = true;
    if (!saveAppSettings(revealed, file) || !loadAppSettings(file).show_private || !saveAppSettings(config, file)) return 38;
    // Flix home layout survives a round trip.
    auto flix = config; flix.home_layout = AppSettings::HomeLayout::flix;
    if (parseAppSettings("home_layout=flix\n").home_layout != AppSettings::HomeLayout::flix ||
        !saveAppSettings(flix, file) || loadAppSettings(file).home_layout != AppSettings::HomeLayout::flix || !saveAppSettings(config, file)) return 11;
    // So does Metro.
    auto snitch = config; snitch.home_layout = AppSettings::HomeLayout::snitch;
    if (parseAppSettings("home_layout=snitch\n").home_layout != AppSettings::HomeLayout::snitch ||
        !saveAppSettings(snitch, file) || loadAppSettings(file).home_layout != AppSettings::HomeLayout::snitch || !saveAppSettings(config, file)) return 80;
    auto strips = config; strips.home_layout = AppSettings::HomeLayout::strips; strips.strips_slanted = strips.album_slanted = false;
    if (!AppSettings{}.strips_slanted || !AppSettings{}.album_slanted || !saveAppSettings(strips, file) || loadAppSettings(file).home_layout != AppSettings::HomeLayout::strips ||
        loadAppSettings(file).strips_slanted || loadAppSettings(file).album_slanted || !saveAppSettings(config, file)) return 81;
    // Gablota, its ground and its letters.
    auto showcase = config; showcase.home_layout = AppSettings::HomeLayout::showcase; showcase.showcase_ground = AppSettings::ShowcaseGround::paper; showcase.showcase_letters = AppSettings::ShowcaseLetters::bold;
    if (AppSettings{}.showcase_ground != AppSettings::ShowcaseGround::colour || AppSettings{}.showcase_letters != AppSettings::ShowcaseLetters::thin || !saveAppSettings(showcase, file) ||
        loadAppSettings(file).home_layout != AppSettings::HomeLayout::showcase || loadAppSettings(file).showcase_ground != AppSettings::ShowcaseGround::paper ||
        loadAppSettings(file).showcase_letters != AppSettings::ShowcaseLetters::bold || !saveAppSettings(config, file)) return 82;
    auto metro = config; metro.home_layout = AppSettings::HomeLayout::metro;
    if (parseAppSettings("home_layout=metro\n").home_layout != AppSettings::HomeLayout::metro ||
        !saveAppSettings(metro, file) || loadAppSettings(file).home_layout != AppSettings::HomeLayout::metro || !saveAppSettings(config, file)) return 48;
    // PSfive and its tile size (small / default / large, separate from XMB's; unknown values ignored).
    auto psfive = config; psfive.home_layout = AppSettings::HomeLayout::psfive; psfive.psfive_size = AppSettings::XmbSize::large; psfive.psfive_clock = false;
    if (AppSettings{}.psfive_size != AppSettings::XmbSize::normal || parseAppSettings("home_layout=psfive\n").home_layout != AppSettings::HomeLayout::psfive ||
        parseAppSettings("psfive_size=small\n").psfive_size != AppSettings::XmbSize::compact ||
        parseAppSettings("psfive_size=small\n").xmb_size != 110 ||
        parseAppSettings("psfive_size=huge\n").psfive_size != AppSettings::XmbSize::normal ||
        !AppSettings{}.psfive_clock || parseAppSettings("psfive_clock=0\n").psfive_clock || !parseAppSettings("psfive_clock=off\n").psfive_clock) return 62;
    if (!saveAppSettings(psfive, file) || loadAppSettings(file).home_layout != AppSettings::HomeLayout::psfive ||
        loadAppSettings(file).psfive_size != AppSettings::XmbSize::large || loadAppSettings(file).xmb_size != config.xmb_size ||
        loadAppSettings(file).psfive_clock ||
        !saveAppSettings(config, file)) return 63;
    auto posters = config; posters.shelves_posters = true; // Default layout posters: off by default, strict 0/1.
    if (AppSettings{}.shelves_posters || !parseAppSettings("shelves_posters=1\n").shelves_posters || parseAppSettings("shelves_posters=on\n").shelves_posters ||
        !saveAppSettings(posters, file) || !loadAppSettings(file).shelves_posters || !saveAppSettings(config, file)) return 50;
    // Wygląd Steam: off by default, strict 0/1, and it implies the posters.
    {
        auto look = config;
        look.default_view_all = 1;
        look.default_grids["console"] = {0, 5};
        look.default_grids["pc"] = {2, 4};
        look.mist_top = look.mist_expand = look.mist_text = look.psfive_lower = look.xmb_compact = true;
        look.enabled_pc_sources.insert("gacha");
        look.gacha_folder = std::filesystem::absolute(file).parent_path() / "Gacha";
        look.gacha_hoyo = look.gacha_folder / "launcher.exe";
        look.gacha_pins = {look.gacha_folder / "Sample game.lnk"};
        if (!saveAppSettings(look, file)) return 10940;
        const auto restored = loadAppSettings(file);
        if (restored.default_view_all != 1 || restored.default_grids != look.default_grids) return 10974;
        if (!restored.mist_top || !restored.mist_expand || !restored.mist_text || !restored.psfive_lower ||
            !restored.xmb_compact || restored.gacha_pins != look.gacha_pins || restored.gacha_hoyo != look.gacha_hoyo ||
            restored.gacha_folder != look.gacha_folder || !restored.enabled_pc_sources.contains("gacha") ||
            AppSettings{}.mist_top || !saveAppSettings(config, file)) return 10941;
    }
    auto steam_look = config; steam_look.shelves_steam = steam_look.shelves_posters = true;
    if (AppSettings{}.shelves_steam || !parseAppSettings("shelves_steam=1\n").shelves_posters || parseAppSettings("shelves_steam=on\n").shelves_steam ||
        !saveAppSettings(steam_look, file) || !loadAppSettings(file).shelves_steam || !saveAppSettings(config, file)) return 8346;
    // Snitch's coloured dock icons: on by default, strict 0/1.
    if (!AppSettings{}.snitch_colour_icons || !parseAppSettings("snitch_colour_icons=1\n").snitch_colour_icons ||
        !parseAppSettings("snitch_colour_icons=on\n").snitch_colour_icons) return 8347;
    // Sound folder and files picked from it (UTF-8): an absolute folder, plain file names only.
    auto picked = config; picked.sound_folder = std::filesystem::temp_directory_path() / L"Muzyka ąę"; picked.music_file = L"Temat ł.mp3"; picked.boot_file = L"start.wav";
    if (!saveAppSettings(picked, file)) return 51;
    const auto picked_loaded = loadAppSettings(file);
    if (picked_loaded.sound_folder != picked.sound_folder || picked_loaded.music_file != picked.music_file || picked_loaded.boot_file != picked.boot_file ||
        !parseAppSettings("sound_folder=relative\nmusic_file=..\\x.mp3\n").sound_folder.empty() ||
        !parseAppSettings("music_file=..\\x.mp3\n").music_file.empty() || !saveAppSettings(config, file) || !loadAppSettings(file).music_file.empty()) return 52;
    {
        // Interface looks added later: white buttons on grey glass, the PS5-like entrance, no focus gap,
        // square search results, no facts under the logo and no Flix icons by default; all survive a
        // round trip, junk keeps the defaults, "accent" means the interface accent.
        const AppSettings defaults;
        if (defaults.button_rgb != 0 || defaults.button_idle != AppSettings::ButtonIdle::gray ||
            defaults.tile_entrance != AppSettings::TileEntrance::grow || defaults.focus_gap != AppSettings::FocusGap::none || defaults.search_art != AppSettings::SearchArt::poster || defaults.search_look != AppSettings::SearchLook::list ||
            !defaults.shelves_hero_facts) return 110;
        auto looks = config;
        looks.button_rgb = 0x0070D1; looks.button_idle = AppSettings::ButtonIdle::tinted; looks.tile_entrance = AppSettings::TileEntrance::none;
        looks.focus_gap = AppSettings::FocusGap::inside; looks.search_art = AppSettings::SearchArt::landscape; looks.search_look = AppSettings::SearchLook::covers; looks.shelves_hero_facts = true;
        if (!saveAppSettings(looks, file)) return 111;
        const auto read = loadAppSettings(file);
        if (read.button_rgb != 0x0070D1 || read.button_idle != AppSettings::ButtonIdle::tinted || read.tile_entrance != AppSettings::TileEntrance::none ||
            read.focus_gap != AppSettings::FocusGap::inside || read.search_art != AppSettings::SearchArt::landscape || read.search_look != AppSettings::SearchLook::covers || !read.shelves_hero_facts) return 112;
        looks.button_rgb = 0xF5F5F5; // Chosen: it stays. The one every settings file of 1.5.0 has does not.
        if (!saveAppSettings(looks, file) || loadAppSettings(file).button_rgb != 0xF5F5F5 || parseAppSettings("button_color=#F5F5F5\n").button_rgb != 0 ||
            parseAppSettings("button_color=#0070D1\n").button_rgb != 0x0070D1) return 122;
        looks.button_rgb = 0;
        if (!saveAppSettings(looks, file) || loadAppSettings(file).button_rgb != 0) return 113;
        // 0.5.8: Wydawcy and Developerzy each on its own (the old switch sets both), Najmniej gier (1, 2, 3 or
        // 5; 3 by default), the Steam rows, the tab icons and Flix's side bar.
        if (!defaults.show_publishers || !defaults.show_developers || defaults.studio_min_games != 3 || !defaults.show_updated_row ||
            !defaults.show_discovery_row || defaults.home_tab_icons || defaults.flix_rail) return 118;
        auto rows = config;
        rows.show_publishers = false; rows.studio_min_games = 5; rows.show_updated_row = false; rows.home_tab_icons = true; rows.flix_rail = true;
        if (!saveAppSettings(rows, file)) return 119;
        const auto again = loadAppSettings(file);
        if (again.show_publishers || !again.show_developers || again.studio_min_games != 5 || again.show_updated_row || !again.show_discovery_row ||
            !again.home_tab_icons || !again.flix_rail) return 120;
        rows.two_pads_category = "couch-fixture"; rows.two_pads_library = true;
        if (defaults.two_pads_category != "auto" || defaults.two_pads_library || !saveAppSettings(rows, file)) return 310;
        if (const auto pads = loadAppSettings(file); pads.two_pads_category != "couch-fixture" || !pads.two_pads_library) return 311;
        const auto old = parseAppSettings("studio_libraries=0\nstudio_min_games=4\n");
        if (old.show_publishers || old.show_developers || old.studio_min_games != 3) return 121;
        // The first version's focus_gap=1 was the outline moved outward.
        if (parseAppSettings("focus_gap=1\n").focus_gap != AppSettings::FocusGap::outside ||
            parseAppSettings("focus_gap=outside\n").focus_gap != AppSettings::FocusGap::outside) return 115;
        const auto junk = parseAppSettings("button_color=#XYZ123\nbutton_idle=neon\ntile_entrance=spin\nsearch_art=round\nsearch_look=pile\nfocus_gap=yes\n");
        if (junk.button_rgb != defaults.button_rgb || junk.button_idle != defaults.button_idle || junk.tile_entrance != defaults.tile_entrance ||
            junk.search_art != defaults.search_art || junk.search_look != defaults.search_look || junk.focus_gap != AppSettings::FocusGap::none || !saveAppSettings(config, file)) return 114;
    }
    metro.metro_3d = false; // Its 3D effect: on by default, strict 0/1.
    if (!AppSettings{}.metro_3d || !parseAppSettings("metro_3d=1\n").metro_3d || !parseAppSettings("metro_3d=yes\n").metro_3d ||
        !saveAppSettings(metro, file) || loadAppSettings(file).metro_3d || !saveAppSettings(config, file)) return 49;
    // Interface language: system by default, explicit choices survive a round trip, junk is ignored.
    using Language = AppSettings::LanguageChoice;
    if (AppSettings{}.language != Language::system || parseAppSettings("language=pl\n").language != Language::pl ||
        parseAppSettings(" language = en \r\n").language != Language::en || parseAppSettings("language=de\n").language != Language::de ||
        parseAppSettings("language=fr\n").language != Language::fr || parseAppSettings("language=xx\n").language != Language::system ||
        parseAppSettings("language=en\nlanguage=system\n").language != Language::system) return 11;
    for (const auto language : {Language::system, Language::pl, Language::en, Language::pt_br, Language::es, Language::de, Language::fr}) {
        auto chosen = config; chosen.language = language;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).language != language) return 12;
    }
    // Screensaver: on, game backgrounds, one minute by default; only known values are accepted.
    using Style = AppSettings::ScreensaverStyle;
    const AppSettings defaults;
    if (!defaults.screensaver || defaults.screensaver_style != Style::backgrounds || defaults.screensaver_minutes != 1) return 14;
    const auto saver = parseAppSettings("screensaver=0\nscreensaver_style=visualizer\nscreensaver_minutes=10\n");
    if (saver.screensaver || saver.screensaver_style != Style::visualizer || saver.screensaver_minutes != 10) return 15;
    const auto junk = parseAppSettings("screensaver=off\nscreensaver_style=cubes\nscreensaver_minutes=7\n");
    if (!junk.screensaver || junk.screensaver_style != Style::backgrounds || junk.screensaver_minutes != 1 ||
        parseAppSettings(" screensaver_style = visualizer \r\nscreensaver_minutes=3\n").screensaver_style != Style::visualizer ||
        parseAppSettings("screensaver_minutes=3\n").screensaver_minutes != 3 || parseAppSettings("screensaver_minutes=05\n").screensaver_minutes != 1) return 16;
    for (const auto saver_style : {Style::backgrounds, Style::visualizer})
        for (const int minutes : {1, 3, 5, 10})
            for (const bool enabled : {false, true}) {
                auto chosen = config; chosen.screensaver = enabled; chosen.screensaver_style = saver_style; chosen.screensaver_minutes = minutes;
                if (!saveAppSettings(chosen, file)) return 17;
                const auto loaded_saver = loadAppSettings(file);
                if (loaded_saver.screensaver != enabled || loaded_saver.screensaver_style != saver_style ||
                    loaded_saver.screensaver_minutes != minutes || loaded_saver.font_family != config.font_family) return 18;
            }
    // The drawer sliders (now under Appearance) keep their keys.
    auto drawer = config; drawer.drawer.opacity = 0.5f; drawer.drawer.fade_fraction = 0.2f;
    if (!saveAppSettings(drawer, file) || std::abs(loadAppSettings(file).drawer.opacity - 0.5f) > 0.001f ||
        std::abs(loadAppSettings(file).drawer.fade_fraction - 0.2f) > 0.001f) return 19;
    auto sounds = config;
    sounds.ui_sound = 0;
    sounds.toast_sound = 0;
    sounds.boot_sound = 0;
    sounds.music_theme = 0; // "Brak"
    if (!saveAppSettings(sounds, file) || loadAppSettings(file).boot_sound != 0 ||
        loadAppSettings(file).ui_sound != 0 || loadAppSettings(file).toast_sound != 0 ||
        loadAppSettings(file).music_theme != 0) return 30;
    // The desktop's sort and filters: every order (1..9) and all ten Filter bits (Game Pass, Kupione).
    auto desktop = config; desktop.desktop_sort = 9; desktop.desktop_filters = 0x300;
    if (!saveAppSettings(desktop, file) || loadAppSettings(file).desktop_sort != 9 || loadAppSettings(file).desktop_filters != 0x300) return 304;
    // Existing profiles keep both backgrounds. The two switches persist independently.
    const auto old_look = parseAppSettings("wallpaper_tiles=1\n");
    if (old_look.hide_home_game_background || old_look.hide_details_game_background) return 702;
    for (bool home : {true, false}) {
        auto look = config;
        look.hide_home_game_background = home;
        look.hide_details_game_background = !home;
        if (!saveAppSettings(look, file)) return 703;
        const auto loaded = loadAppSettings(file);
        if (loaded.hide_home_game_background != home || loaded.hide_details_game_background == home) return 704;
    }
    // Aurelia and Steam: what Aurelia manages, its cloud, Steam switched off and a game's account.
    auto steam = config; steam.steam_enabled = false; steam.aurelia_default = true; steam.aurelia_windows_builds = true; steam.aurelia_stand_in = true; steam.friends_bar = false; steam.steam_windows_mode = "steamplay-mac"; steam.aurelia_cloud = false;
    steam.openbnet_enabled = true;
    steam.openbnet_folder = std::filesystem::absolute(file).parent_path() / "Battle.net Games";
    steam.epic_launch_accounts["Example-01"] = "account-B";
    steam.aurelia_steam = {"620"}; steam.steam_launch_accounts["400"] = 76561198000000002ULL;
    if (!saveAppSettings(steam, file)) return 31;
    {
        const auto loaded = loadAppSettings(file);
        if (loaded.epic_launch_accounts != steam.epic_launch_accounts ||
            !parseAppSettings("epic_account=../x:abc\nepic_account=Game:a:b\n").epic_launch_accounts.empty()) return 718;
        if (AppSettings{}.openbnet_enabled || !loaded.openbnet_enabled || loaded.openbnet_folder != steam.openbnet_folder ||
            !parseAppSettings("openbnet_folder=relative\n").openbnet_folder.empty()) return 701;
        if (loaded.steam_enabled || !loaded.aurelia_default || !loaded.aurelia_windows_builds || !loaded.aurelia_stand_in || loaded.friends_bar || loaded.steam_windows_mode != "steamplay-mac" || loaded.aurelia_cloud || loaded.aurelia_steam != std::unordered_set<std::string>{"620"} ||
            loaded.steam_launch_accounts.size() != 1 || loaded.steam_launch_accounts.at("400") != 76561198000000002ULL) return 31;
        if (!AppSettings{}.steam_enabled || AppSettings{}.aurelia_default || AppSettings{}.aurelia_windows_builds || AppSettings{}.aurelia_stand_in || !AppSettings{}.friends_bar || AppSettings{}.steam_windows_mode != "wine" || !AppSettings{}.aurelia_cloud ||
            !parseAppSettings("steam_account=../x:1\nsteam_account=400:junk\n").steam_launch_accounts.empty()) return 31;
    }
    if (!saveAppSettings(config, file)) return 13;
    // Older files only had accent_color: it must stay a cover colour and leave the UI on its default.
    const auto legacy = parseAppSettings("accent_color=#D64649\n");
    if (legacy.cover_accent_rgb != 0xD64649 || legacy.ui_accent_rgb != AppSettings{}.ui_accent_rgb) return 8;
    // White is the interface default; the former default (sage, always written) becomes white too.
    if (AppSettings{}.ui_accent_rgb != 0xEEEEEE || parseAppSettings("ui_accent_color=#A3D1C7\n").ui_accent_rgb != 0xEEEEEE ||
        parseAppSettings("ui_accent_color=#107C10\n").ui_accent_rgb != 0x107C10) return 53;
    // Outline tracing: opt-in, strict 0/1, excludes pulse even in conflicting hand-edited files.
    if (AppSettings{}.glow_trace || parseAppSettings("glow_trace=on\n").glow_trace ||
        !parseAppSettings("glow_trace=on\n").glow_pulse) return 66;
    for (const auto text : {"glow_trace=1\n", "glow_pulse=1\nglow_trace=1\n", "glow_trace=1\nglow_pulse=1\n"}) {
        const auto tracing = parseAppSettings(text);
        if (!tracing.glow_trace || tracing.glow_pulse || !saveAppSettings(tracing, file) ||
            !loadAppSettings(file).glow_trace || loadAppSettings(file).glow_pulse) return 67;
    }
    for (const bool tracing : {false, true}) {
        auto chosen = config; chosen.glow_trace = tracing; chosen.glow_pulse = false;
        if (!saveAppSettings(chosen, file) || loadAppSettings(file).glow_trace != tracing || loadAppSettings(file).glow_pulse) return 68;
    }
    // Focus glow: 100% and pulsing by default, clamped to 0-200%, strict 0/1, survives a round trip.
    if (std::abs(AppSettings{}.glow_level - 1.0f) > 0.001f || !AppSettings{}.glow_pulse ||
        std::abs(parseAppSettings("glow_level=0.4\n").glow_level - 0.4f) > 0.001f || parseAppSettings("glow_level=7\n").glow_level != 2.0f ||
        parseAppSettings("glow_level=-1\n").glow_level != 0.0f || parseAppSettings("glow_level=x\n").glow_level != 1.0f ||
        parseAppSettings("glow_pulse=0\n").glow_pulse || !parseAppSettings("glow_pulse=off\n").glow_pulse) return 54;
    // Background dot grid: 50% by default, clamped to 0-100%.
    {   // The cards: on where nothing else shows them, off where the store or the emulator does; the place by name.
        const AppSettings usual;
        const auto read = parseAppSettings("achievement_place=top_left\nachievement_xbox=1\nachievement_epic=0\nachievement_recomp=0\nachievement_sound=classic\n");
        if (!usual.achievement_cards || !usual.achievement_local || !usual.achievement_recomp || !usual.achievement_gog || !usual.achievement_epic || !usual.achievement_aurelia || usual.achievement_xbox ||
            usual.achievement_retro || usual.achievement_trophies || usual.achievement_place != AppSettings::AchievementPlace::bottom_right ||
            read.achievement_place != AppSettings::AchievementPlace::top_left || !read.achievement_xbox || read.achievement_epic || read.achievement_recomp || usual.achievement_sound != AppSettings::AchievementSound::set ||
            read.achievement_sound != AppSettings::AchievementSound::classic ||
            parseAppSettings("achievement_place=middle\n").achievement_place != usual.achievement_place) return 59;
    }
    if (AppSettings{}.steam_achievement_toasts || !parseAppSettings("steam_achievement_toasts=1\n").steam_achievement_toasts) return 59;
    if (!AppSettings{}.keep_achievements || parseAppSettings("keep_achievements=0\n").keep_achievements || !parseAppSettings("keep_achievements=no\n").keep_achievements) return 59;
    // Filled unless chosen otherwise; "auto" and artwork_full were the default until 1.2.0, not a choice.
    if (AppSettings{}.artwork_fit != AppSettings::ArtworkFit::fill || parseAppSettings("artwork_full=1\n").artwork_fit != AppSettings::ArtworkFit::fill ||
        parseAppSettings("artwork_fit=auto\n").artwork_fit != AppSettings::ArtworkFit::fill || parseAppSettings("artwork_fit=whole\n").artwork_fit != AppSettings::ArtworkFit::whole ||
        parseAppSettings("artwork_fit=smart\n").artwork_fit != AppSettings::ArtworkFit::automatic || std::abs(AppSettings{}.artwork_clarity - 0.5f) > 0.001f ||
        std::abs(parseAppSettings("artwork_clarity=0.8\n").artwork_clarity - 0.8f) > 0.001f || parseAppSettings("artwork_clarity=7\n").artwork_clarity != 1.0f ||
        std::abs(parseAppSettings("artwork_clarity=x\n").artwork_clarity - 0.5f) > 0.001f) return 58;
    // The zoom: 100-150%, in tens; anything else falls on the nearest of them or the default.
    if (AppSettings{}.artwork_zoom != 100 || parseAppSettings("artwork_zoom=130\n").artwork_zoom != 130 || parseAppSettings("artwork_zoom=900\n").artwork_zoom != 150 ||
        parseAppSettings("artwork_zoom=20\n").artwork_zoom != 100 || parseAppSettings("artwork_zoom=x\n").artwork_zoom != 100 ||
        parseAppSettings("artwork_zoom=123\n").artwork_zoom % 10 != 0) return 58;
    if (std::abs(AppSettings{}.background_grid - 0.5f) > 0.001f ||
        std::abs(parseAppSettings("background_grid=0.25\n").background_grid - 0.25f) > 0.001f ||
        parseAppSettings("background_grid=3\n").background_grid != 1.0f || parseAppSettings("background_grid=-1\n").background_grid != 0.0f ||
        std::abs(parseAppSettings("background_grid=x\n").background_grid - 0.5f) > 0.001f ||
        AppSettings{}.background_grid_style != AppSettings::GridStyle::dots ||
        parseAppSettings("background_grid_style=lines\n").background_grid_style != AppSettings::GridStyle::lines ||
        parseAppSettings("background_grid_style=mesh\n").background_grid_style != AppSettings::GridStyle::mesh ||
        parseAppSettings("background_grid_style=x\n").background_grid_style != AppSettings::GridStyle::dots) return 57;
    {
        auto glow = config; glow.glow_level = 1.5f; glow.glow_pulse = false; glow.background_grid = 0.35f;
        glow.background_grid_style = AppSettings::GridStyle::mesh; glow.artwork_zoom = 140; glow.handheld_panel = true;
        glow.file_browser_folder = std::filesystem::temp_directory_path() / L"Gry ąę";
        if (!saveAppSettings(glow, file)) return 55;
        const auto restored = loadAppSettings(file);
        if (std::abs(restored.glow_level - 1.5f) > 0.001f || restored.glow_pulse || restored.file_browser_folder != glow.file_browser_folder ||
            restored.artwork_zoom != 140 || !restored.handheld_panel || std::abs(restored.background_grid - 0.35f) > 0.001f || restored.background_grid_style != AppSettings::GridStyle::mesh ||
            !parseAppSettings("file_browser_folder=relative\n").file_browser_folder.empty() || !saveAppSettings(config, file)) return 56;
    }
    {
        // Emulacja: an emulator's program and arguments by hand, a system's emulator; odd IDs and relative paths are dropped.
        AppSettings emulation;
        emulation.emulator_overrides["pcsx2"] = {(std::filesystem::temp_directory_path() / L"PCSX2 ą" / L"pcsx2-qt.exe").wstring(), L"-batch %ROM%"};
        emulation.emulator_overrides["retroarch"] = {{}, L"-L %CORE%"};
        emulation.system_emulator["switch"] = "ryujinx";
        emulation.system_roms["ps2"] = (std::filesystem::temp_directory_path() / L"Gry ąę" / L"PlayStation 2").wstring();
        emulation.system_roms["switch2"] = (std::filesystem::temp_directory_path() / L"Nintendo").wstring();
        if (!saveAppSettings(emulation, file)) return 57;
        const auto restored = loadAppSettings(file);
        if (restored.emulator_overrides != emulation.emulator_overrides || restored.system_emulator != emulation.system_emulator ||
            restored.system_roms != emulation.system_roms) return 58;
        const auto odd = parseAppSettings("emulator.Bad Id.program=C:\\x.exe\nemulator.cemu.program=relative.exe\nsystem_emulator.ps2=PCSX2!\n"
                                          "system_roms.Bad Id=D:\\roms\nsystem_roms.ps2=relative\nsystem_roms.ps5=D:\\games\nsystem_roms.ps5=\n");
        if (!odd.emulator_overrides.empty() || !odd.system_emulator.empty() || !odd.system_roms.empty() || !saveAppSettings(config, file)) return 59;
    }
    {
        // Limit klatek and the counter: the switches, the global limit and the limits of single games survive a save; nonsense does not load.
        AppSettings limiter;
        limiter.fps_graph = true; limiter.fps_limiter = true; limiter.fps_limit = 90; limiter.fps_limit_precise = false;
        limiter.fps_game_limits = {{"steam:42", 30}, {"epic:a:b", 0}};
        limiter.show_companies = true;
        limiter.fps_limit_mode = 1; limiter.fps_badges = false; limiter.hud_pins = {"fps", "ram", "vram", "cpu", "gpu"};
        limiter.steam_hide_launch_window = false; limiter.hud_enabled = false; limiter.hud_layout = 1; limiter.hud_label_colors = true; limiter.hud_size = 70; limiter.cpu_temp_source = 1;
        const auto other = file.parent_path() / L"limiter_settings.ini";
        if (!saveAppSettings(limiter, other)) return 62;
        const auto restored = loadAppSettings(other);
        if (!restored.fps_graph || !restored.fps_limiter || restored.fps_limit != 90 || restored.fps_limit_precise ||
            restored.fps_game_limits != limiter.fps_game_limits || !restored.show_companies ||
            restored.fps_limit_mode != 1 || restored.fps_badges || restored.hud_pins != limiter.hud_pins) return 60;
        if (restored.steam_hide_launch_window || !AppSettings{}.steam_hide_launch_window || restored.hud_enabled || restored.hud_layout != 1 || !restored.hud_label_colors || restored.hud_size != 70 || restored.cpu_temp_source != 1) return 63;
        // Exclusive fullscreen: the games it was said of, and the Windows values as they were before the repair.
        limiter.fullscreen_told = {"steam:42", "epic:a:b"}; limiter.overlay_keeps_focus = {"steam:7", "epic:c:d"};
        limiter.fullscreen_layers = {{L"C:\\Gry\\Żółw\\gra.exe", L"~ RUNASADMIN DISABLEDXMAXIMIZEDWINDOWEDMODE"}};
        if (!saveAppSettings(limiter, other)) return 165;
        const auto again = loadAppSettings(other);
        if (again.fullscreen_told != limiter.fullscreen_told || again.overlay_keeps_focus != limiter.overlay_keeps_focus || again.fullscreen_layers != limiter.fullscreen_layers) return 166;
        if (!parseAppSettings("fullscreen_layer=C:\\a.exe\nfullscreen_layer=|x\nfullscreen_layer=C:\\a.exe|\n").fullscreen_layers.empty()) return 167;
        const auto strange = parseAppSettings("hud_size=20\nhud_layout=7\ncpu_temp_source=x\n");
        if (!strange.hud_enabled || strange.hud_size != 100 || strange.hud_layout != 0 || strange.cpu_temp_source != 0) return 64;
        const auto odd = parseAppSettings("fps_limit=5\nfps_game_limit=7:x\nfps_game_limit=60\nfps_game_limit=abc:y\nfps_limit=99999\nfps_limiter=2\n");
        if (odd.fps_limit != 0 || !odd.fps_game_limits.empty() || odd.fps_limiter) return 61;
    }
    {
        // The counter's level and its look: saved and read back; a file from before the levels keeps the picture it had.
        using Level = AppSettings::HudLevel;
        AppSettings counter;
        if (counter.hud_level != Level::off || counter.hud_text_rgb != 0xF7F7F7 || counter.hud_background != 62 || counter.hud_corner != AppSettings::HudCorner::top_left) return 200;
        const auto other = file.parent_path() / L"counter_settings.ini";
        for (size_t i = 0; i < hud_level_names.size(); ++i) {
            counter.hud_level = static_cast<Level>(i); counter.hud_corner = static_cast<AppSettings::HudCorner>(i % hud_corner_names.size());
            counter.hud_text_rgb = i % 2 ? 0 : 0x57D1F0; counter.hud_background = static_cast<int>(i) * 20; counter.hud_size = 150;
            counter.game_fps = true; // Stays saved at any level, and does not raise it.
            if (!saveAppSettings(counter, other)) return 201;
            const auto restored = loadAppSettings(other);
            if (restored.hud_level != counter.hud_level || restored.hud_corner != counter.hud_corner || restored.hud_text_rgb != counter.hud_text_rgb ||
                restored.hud_background != counter.hud_background || restored.hud_size != 150 || !restored.game_fps) return 202;
        }
        const auto level = [](const char* text) { return parseAppSettings(text).hud_level; };
        if (level("") != Level::off || level("hud_pins=ram\nhud_enabled=0\n") != Level::off || level("hud_enabled=1\n") != Level::off) return 203;
        if (level("game_fps=1\n") != Level::custom || level("hud_pins=ram\n") != Level::custom || level("game_fps=1\nhud_enabled=0\n") != Level::custom) return 204;
        if (level("game_fps=1\nhud_level=off\n") != Level::off || level("hud_level=full\n") != Level::full || level("hud_level=graph\n") != Level::full || level("game_fps=1\nhud_level=giant\n") != Level::custom) return 205;
        const auto strange = parseAppSettings("hud_text_color=blue\nhud_background=140\nhud_corner=middle\nhud_size=160\n");
        if (strange.hud_text_rgb != AppSettings::hud_white || strange.hud_background != 62 || strange.hud_corner != AppSettings::HudCorner::top_left || strange.hud_size != 100) return 206;

        // What each level asks for. The detailed settings count at the custom one alone.
        AppSettings set; set.game_fps = true; set.hud_pins = {"ram"}; set.fps_graph = true; set.hud_layout = 1;
        set.hud_level = Level::off;
        if (hud::look(set).measure || hud::look(set).shown || !hud::look(set).pins.empty()) return 207;
        set.hud_level = Level::fps;
        if (!hud::look(set).measure || hud::look(set).pins != std::vector<std::string>{"fps"} || hud::look(set).graph || hud::sensors(hud::look(set))) return 208;
        set.hud_level = Level::compact;
        if (hud::look(set).pins != std::vector<std::string>{"fps", "cpu", "gpu"} || !hud::look(set).low || !hud::look(set).strip || hud::look(set).loads || !hud::sensors(hud::look(set))) return 209;
        set.hud_level = Level::full;
        if (hud::look(set).pins.size() != 5 || !hud::look(set).graph || !hud::look(set).frametime || !hud::look(set).spike || !hud::look(set).loads || hud::look(set).strip) return 211;
        set.hud_level = Level::custom;
        if (hud::look(set).pins != set.hud_pins || !hud::look(set).strip || !hud::look(set).graph || hud::look(set).frametime || !hud::look(set).measure) return 212;
        set.game_fps = false;
        if (hud::look(set).measure || !hud::look(set).shown) return 213;
    }
    // Every on/off setting the file stores reads back flipped (the parser's flag table, user_config.cpp).
    {
        const auto file = std::filesystem::temp_directory_path() / L"launchme-flag-round-trip.ini";
        const auto text = [&](const AppSettings& settings) {
            if (!saveAppSettings(settings, file)) return std::string{};
            std::ifstream input(file, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(input)), {});
        };
        const auto saved = text(AppSettings{});
        if (saved.empty()) return 108;
        size_t flags = 0, at = 0, failed = 0;
        while (at < saved.size()) {
            const auto end = std::min(saved.find('\n', at), saved.size());
            const std::string line = saved.substr(at, end - at);
            at = end + 1;
            const auto equal = line.find('=');
            if (equal == std::string::npos || equal + 2 != line.size() || (line.back() != '0' && line.back() != '1')) continue;
            const std::string key = line.substr(0, equal);
            if (key == "desktop_view" || key == "hud_layout" || key == "cpu_temp_source" || key == "fps_limit_mode" ||
                key == "desktop_sort" || key == "desktop_theme" || key == "video_volume" || key == "crt_mask" || key == "music_theme" ||
                key == "studio_min_games" || key == "video_delay" || key == "start_done" || key == "desktop_pane" ||
                key == "screensaver_minutes" || key == "ui_sound" || key == "toast_sound" || key == "boot_sound" || key == "fps_limit" || key == "ui_volume" ||
                key == "stage_dim" || key == "suspended_ram_gb" || key == "phone_live_port" || key == "boot_logo_offered") continue; // Numbers and a mark, not switches.
            const std::string flipped = key + '=' + (line.back() == '1' ? '0' : '1');
            const auto again = text(parseAppSettings(saved + flipped + '\n'));
            if (again.find('\n' + flipped + '\n') == std::string::npos && !again.starts_with(flipped + '\n')) {
                std::cerr << "On/off setting not read back: " << key << '\n';
                ++failed; continue;
            }
            ++flags;
        }
        if (failed) return 109;
        if (flags < 90) return 110;
        std::error_code ec; std::filesystem::remove(file, ec);
    }
    // API keys: saved encrypted for this user; a plain key file is read once and then encrypted in place.
    {
        const auto folder = std::filesystem::temp_directory_path() / L"launchme-secret-test";
        std::error_code ec; std::filesystem::remove_all(folder, ec); std::filesystem::create_directories(folder, ec);
        const auto contains = [](const std::filesystem::path& path, std::string_view text) {
            std::ifstream input(path, std::ios::binary);
            const std::string bytes((std::istreambuf_iterator<char>(input)), {});
            return bytes.find(text) != std::string::npos;
        };
        const auto plain = folder / L"plain_api_key.txt";
        { std::ofstream output(plain, std::ios::binary); output << "\xef\xbb\xbf" "synthetic-plain-key  \r\n"; }
        if (userSecretFile(plain) != L"synthetic-plain-key" || contains(plain, "synthetic-plain-key")) return 101;
        if (userSecretFile(plain) != L"synthetic-plain-key") return 102; // Read back from its encrypted form.
        SetEnvironmentVariableW(L"LAUNCHME_CONFIG_DIR", folder.wstring().c_str());
        SetEnvironmentVariableW(L"LAUNCHME_TEST_SECRET", nullptr);
        if (!saveUserSecret(L"saved_api_key.txt", L"  synthetic-saved-key \n") || contains(folder / L"saved_api_key.txt", "synthetic-saved-key") ||
            userSecret(L"LAUNCHME_TEST_SECRET", L"saved_api_key.txt") != L"synthetic-saved-key" || !storedUserSecret(L"saved_api_key.txt")) return 103;
        if (saveUserSecret(L"saved_api_key.txt", L"two\nlines") || userSecret(L"LAUNCHME_TEST_SECRET", L"saved_api_key.txt") != L"synthetic-saved-key") return 104;
        SetEnvironmentVariableW(L"LAUNCHME_TEST_SECRET", L"from-environment");
        if (userSecret(L"LAUNCHME_TEST_SECRET", L"saved_api_key.txt") != L"from-environment") return 105;
        if (!saveUserSecret(L"saved_api_key.txt", L"  ") || storedUserSecret(L"saved_api_key.txt")) return 106;
        { std::ofstream output(folder / L"empty_api_key.txt", std::ios::binary); output << "\r\n"; }
        if (!userSecretFile(folder / L"empty_api_key.txt").empty() || !userSecretFile(folder / L"missing.txt").empty()) return 107;
        SetEnvironmentVariableW(L"LAUNCHME_TEST_SECRET", nullptr);
        SetEnvironmentVariableW(L"LAUNCHME_CONFIG_DIR", nullptr);
        std::filesystem::remove_all(folder, ec);
    }
#ifdef _WIN32
    // Deny replacement while the old file is open: the failed save must preserve it.
    const auto locked = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (locked == INVALID_HANDLE_VALUE) return 5;
    const bool replaced = saveAppSettings(AppSettings{}, file);
    CloseHandle(locked);
    if (replaced || loadAppSettings(file).font_family != config.font_family) return 6;
#endif
}
