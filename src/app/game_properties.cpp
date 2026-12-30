// Unified Game Properties (Właściwości gry, custom_game_view.hpp):
// - Ogólne: metadata editing (title, description, developer, publisher, release, genres, playtime),
//   Zidentyfikuj grę… and 2-press Przywróć automatyczne.
// - Grafika: 4-slot artwork preview hub (Okładka, Plakat, Tło, Logo) that jumps straight into
//   the full artwork browser on the chosen slot, plus Kadruj and Pobierz grafiki ponownie.
// - Zapisy i skróty: Ludusavi backup/restore, Aurelia Cloud, desktop/Start/Steam shortcut toggles,
//   and the NFC cartridge controls below them.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "save_center_internal.hpp"
#include "../model/counts.hpp"
#include "../artwork/box_scans.hpp"
#include "../artwork/cover_cache.hpp"
#include "../library/steam_stats.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cwctype>
#include <fstream>

using custom_game_ui::ExtraRow;
using custom_game_ui::Item;
using custom_game_ui::Tab;

namespace {
std::wstring trimmed(std::wstring text) {
    while (!text.empty() && std::iswspace(text.front())) text.erase(text.begin());
    while (!text.empty() && std::iswspace(text.back())) text.pop_back();
    return text;
}

std::vector<uint8_t> readFileBytes(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto size = in.tellg();
    if (size <= 0 || size > 32 * 1024 * 1024) return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), size)) return {};
    return bytes;
}
} // namespace

void Launcher::propsPanelOpen(const Game& game, Tab initial_tab) {
    props_return_game_.reset();
    auto& ui = custom_editor_;
    if (!ui.open || !ui.flags) return;
    ui.general_offered = true;
    ui.artwork_offered = true;
    propsLoadMetadata(game);
    propsLoadArtwork(game);
    if (runtime_started_) saveCenterLoad(false); // When the last copy was made.
    propsRefreshExtras();
    musicTabOpen();
    changesOpen();
    ui.collections.clear(); // Named on the row that changes them.
    for (const auto& collection : settings_collections_)
        if (collectionContains(library_state_.collections, account_, collection, game, &smart_members_)) ui.collections += (ui.collections.empty() ? L"" : L", ") + collection.name;
    if (initial_tab == Tab::mods && !ui.mods_offered) initial_tab = Tab::general;
    if (initial_tab == Tab::music && !ui.music_offered) initial_tab = Tab::general;
    if (initial_tab == Tab::extras && !ui.nfc_offered && ui.extra_rows.empty() && ui.optionCount(Tab::extras) == 0) initial_tab = Tab::general;
    ui.tab = initial_tab;
    ui.dirty = false;
    ui.confirm_discard = false;
    ui.meta_confirm_restore = false;
    if (ui.tab == Tab::general) {
        ui.focus = Item::meta_title;
        ui.caret = ui.fields[custom_game_ui::meta_title_field].size();
    } else if (ui.tab == Tab::artwork) {
        ui.focus = Item::art_cover;
    } else if (ui.tab == Tab::music) {
        ui.focus = Item::music_query;
    } else if (ui.tab == Tab::extras) {
        ui.focus = !ui.extra_rows.empty() ? Item::extra_row : Item::nfc_bind;
        ui.extra_row = 0;
    } else { // Uruchamianie, Dla zaawansowanych, Mody: the page's first thing.
        ui.focus = ui.tabItemOf(ui.tab);
        const auto spots = custom_game_ui::Layout::of(ui, 1600, 900).spots();
        const auto first = std::find_if(spots.begin(), spots.end(), [](const auto& spot) { return !custom_game_ui::tabItem(spot.item); });
        ui.focus = first->item;
        if (first->item == Item::option) {
            ui.option = first->sub;
            ui.ring = custom_game_ui::ringOf(ui.options[static_cast<size_t>(ui.option)].limit);
        }
        if (const int index = custom_game_ui::field(ui.focus); index >= 0) ui.caret = ui.fields[static_cast<size_t>(index)].size();
    }
}

void Launcher::propsLoadMetadata(const Game& game) {
    auto& ui = custom_editor_;
    bool loading = false;
    const GameDetails details = desktopDetails(game, loading);
    ui.fields[custom_game_ui::meta_title_field] = game.name;
    ui.fields[custom_game_ui::meta_desc_field] = details.description;
    ui.fields[custom_game_ui::meta_dev_field] = details.developer;
    ui.fields[custom_game_ui::meta_pub_field] = details.publisher;
    ui.fields[custom_game_ui::meta_release_field] = details.release_date;
    ui.fields[custom_game_ui::meta_genres_field] = details.genres;
    ui.fields[custom_game_ui::meta_playtime_field].clear();
    const auto automatic = automaticPlaytime(game, desktopSteamPlaytime(game));
    if (const auto shown = gamePlaytime(game, desktopSteamPlaytime(game)); shown && *shown)
        ui.fields[custom_game_ui::meta_playtime_field] = metadata::playtimeText(*shown);
    if (automatic) {
        const auto* origin = steamArtwork(game) ? L"Steam" : game.store_playtime_minutes > localPlaytime(game) ? sourceName(game.source) : L"Launchme";
        ui.meta_playtime_note = tr(L"Automatycznie: ") + formatPlaytime(*automatic) + L" (" + origin + L")";
    } else {
        ui.meta_playtime_note = tr(L"Steam: czas gry jeszcze się wczytuje");
    }
    for (int i = 0; i < 7; ++i)
        ui.meta_shown[static_cast<size_t>(i)] = ui.fields[static_cast<size_t>(custom_game_ui::meta_title_field + i)];
    ui.meta_overridden = metadataOverride(game) != nullptr;
    ui.meta_identify_offered = !steamArtwork(game);
    ui.meta_identified = !unidentifiedGame(game);
    ui.meta_identity = identityLabel(game);
    ui.meta_confirm_restore = false;
}

bool Launcher::propsSaveMetadata() {
    auto& ui = custom_editor_;
    if (!ui.general_offered || ui.flags_key.empty()) return true;
    using namespace custom_game_ui;
    const std::array<std::wstring metadata::Override::*, 6> members{
        &metadata::Override::title, &metadata::Override::description, &metadata::Override::developer,
        &metadata::Override::publisher, &metadata::Override::release_date, &metadata::Override::genres,
    };
    bool any_changed = false;
    for (int i = 0; i < 7; ++i)
        if (ui.fields[static_cast<size_t>(meta_title_field + i)] != ui.meta_shown[static_cast<size_t>(i)]) any_changed = true;
    if (!any_changed) return true;

    metadata::Override value;
    if (const auto* existing = metadata_overrides_.find(ui.flags_key)) value = *existing;
    // For user-added custom games, the title lives in custom-games.json (entry.name) rather than an override,
    // while the other 5 metadata text fields go into metadata_overrides.json.
    const bool custom_game = ui.target == Target::custom && ui.editing();
    for (int i = custom_game ? 1 : 0; i < 6; ++i) {
        const auto& current = ui.fields[static_cast<size_t>(meta_title_field + i)];
        if (current != ui.meta_shown[static_cast<size_t>(i)]) value.*members[static_cast<size_t>(i)] = trimmed(current);
    }
    if (ui.fields[meta_playtime_field] != ui.meta_shown[6]) {
        const auto typed = trimmed(ui.fields[meta_playtime_field]);
        const auto automatic = automaticPlaytime(launch_choices_.game, desktopSteamPlaytime(launch_choices_.game));
        if (typed.empty()) value.playtime.reset();
        else if (const auto minutes = metadata::parsePlaytime(typed); !minutes) {
            ui.tab = Tab::general;
            ui.error = std::wstring(tr(L"Nie rozpoznano czasu gry")) + L" · " + tr(L"Wpisz np. 12, 12,5 albo 12:30.");
            customEditorFocus(Item::meta_playtime);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return false;
        } else if (!automatic) {
            ui.tab = Tab::general;
            ui.error = std::wstring(tr(L"Czas gry ze Steam jeszcze się wczytuje")) + L" · " + tr(L"Spróbuj ponownie za chwilę.");
            customEditorFocus(Item::meta_playtime);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return false;
        } else {
            value.playtime = *minutes;
            value.playtime_base = *automatic;
        }
    }
    const bool retitled = !custom_game && ui.fields[meta_title_field] != ui.meta_shown[0];
    if (retitled) value.looked_up = !value.title.empty();
    metadata_overrides_.set(ui.flags_key, std::move(value));
    if (!metadata_overrides_.save(userConfigDirectory() / L"metadata_overrides.json")) {
        ui.tab = Tab::general;
        ui.error = tr(L"Nie udało się zapisać metadanych");
        InvalidateRect(hwnd_, nullptr, FALSE);
        return false;
    }
    if (retitled) forgetTitleLookups(ui.flags_key);
    desktopMetadataChanged();
    return true;
}

void Launcher::propsRestoreMetadata() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.general_offered || !ui.meta_overridden || ui.flags_key.empty()) return;
    if (!ui.meta_confirm_restore) {
        ui.meta_confirm_restore = true;
        ui.error.clear();
        ui.note = tr(L"Naciśnij ponownie, aby przywrócić automatyczne metadane");
        ui.note_failed = false;
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    ui.meta_confirm_restore = false;
    const auto key = ui.flags_key;
    const auto* own = metadata_overrides_.find(key);
    const bool titled = own && !own->title.empty();
    metadata_overrides_.erase(key);
    if (!metadata_overrides_.save(userConfigDirectory() / L"metadata_overrides.json")) {
        ui.error = tr(L"Nie udało się zapisać metadanych");
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    propsMetadataAgain(titled);
    ui.note = tr(L"Przywrócono automatyczne metadane");
    ui.note_failed = false;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::propsMetadataAgain(bool titled) {
    auto& ui = custom_editor_;
    const auto key = ui.flags_key;
    if (titled) forgetTitleLookups(key);
    desktopMetadataChanged();
    Game refreshed = launch_choices_.game;
    for (const auto* games : {&public_library_, &private_category_.games, &grouped_library_})
        for (const auto& item : *games) if (gameKey(item) == key) { refreshed = item; break; }
    launch_choices_.game = refreshed;
    ui.title = refreshed.name;
    propsLoadMetadata(refreshed);
    changesRefresh();
}

void Launcher::propsIdentify() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.general_offered || !ui.meta_identify_offered) return;
    const auto game = launch_choices_.game;
    if (!customEditorLeave()) return;
    props_return_game_ = game;
    props_return_tab_ = Tab::general;
    openIdentifyFor(game);
}

void Launcher::propsReturnIfPending() {
    if (!props_return_game_) return;
    Game game = std::move(*props_return_game_);
    const auto tab = props_return_tab_;
    props_return_game_.reset();
    const auto key = gameKey(game);
    if (!key.empty()) {
        for (const auto* games : {&grouped_library_, &public_library_, &private_category_.games})
            for (const auto& item : *games)
                if (gameKey(item) == key) { game = item; break; }
    }
    openLaunchEditor(game, tab);
}

void Launcher::propsLoadArtwork(const Game& game) {
    props_art_ = {};
    const auto generation = ++props_art_generation_;
    const auto key = gameKey(game);
    if (key.empty()) return;
    if (const auto* cached = art_.peek(key)) {
        props_art_[0] = cached->cover;
        props_art_[1] = cached->poster;
        props_art_[2] = cached->landscape;
        props_art_[3] = cached->hero;
        props_art_[4] = cached->logo;
        props_art_[5] = cached->disc;
    }
    if (!runtime_started_) return;
    const bool need_disk = std::any_of(props_art_.begin(), props_art_.end(), [](const ImageBytes& img) { return !img; });
    if (!need_disk) return;
    const auto cache = coverCacheDirectory();
    const auto config_root = userConfigDirectory();
    const auto alive = alive_;
    const auto hwnd = hwnd_;
    work_.start([alive, hwnd, generation, game, cache, config_root] {
        constexpr std::array<ArtworkKind, 6> kinds{ArtworkKind::cover, ArtworkKind::poster, ArtworkKind::landscape,
                                                   ArtworkKind::hero, ArtworkKind::logo, ArtworkKind::disc};
        std::array<ImageBytes, 7> loaded{};
        for (size_t i = 0; i < kinds.size(); ++i) {
            auto bytes = readFileBytes(cachedArtworkFile(game, kinds[i], cache));
            if (!bytes.empty()) loaded[i] = shareImage(std::move(bytes));
        }
        auto scan = box_scans::cached(game, config_root);
        auto preview = !scan.front.empty() ? std::move(scan.front) :
                       !scan.back.empty() ? std::move(scan.back) :
                       !scan.spine.empty() ? std::move(scan.spine) : std::move(scan.medium);
        if (!preview.empty()) loaded[6] = shareImage(std::move(preview));
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, loaded = std::move(loaded)](Launcher& app) mutable {
            if (!app.custom_editor_.open || generation != app.props_art_generation_) return;
            for (size_t i = 0; i < loaded.size(); ++i)
                if (!app.props_art_[i] && loaded[i]) app.props_art_[i] = std::move(loaded[i]);
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

void Launcher::propsArtAction(Item item) {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.artwork_offered) return;
    auto game = launch_choices_.game;
    // The platform picker can still be dirty when switching straight to the artwork tab.
    const auto choice = static_cast<size_t>(launch_choices_.display_platform);
    if (choice < launch_choices_.display_platforms.size() && !launch_choices_.display_platforms[choice].divider)
        game.display_platform = launch_choices_.display_platforms[choice].value;
    const auto openReturning = [&](auto&& fn) {
        if (!customEditorLeave()) return;
        props_return_game_ = game;
        props_return_tab_ = Tab::artwork;
        fn();
    };
    switch (item) {
    case Item::art_cover: openReturning([&] { openArtworkBrowser(game, ArtworkKind::cover); }); return;
    case Item::art_poster: openReturning([&] { openArtworkBrowser(game, ArtworkKind::poster); }); return;
    case Item::art_landscape: openReturning([&] { openArtworkBrowser(game, ArtworkKind::landscape); }); return;
    case Item::art_hero: openReturning([&] { openArtworkBrowser(game, ArtworkKind::hero); }); return;
    case Item::art_logo: openReturning([&] { openArtworkBrowser(game, ArtworkKind::logo); }); return;
    case Item::art_disc: openReturning([&] { openArtworkBrowser(game, ArtworkKind::disc); }); return;
    case Item::art_scan: openReturning([&] { openArtworkBrowser(game, ArtworkKind::scan); }); return;
    case Item::art_crop_cover: openReturning([&] { openCropEditor(game, false); }); return;
    case Item::art_crop_hero: openReturning([&] { openCropEditor(game, true); }); return;
    case Item::art_retry:
        retryGameArtwork(game, true);
        if (settings_.box_scans || hasDisplayPlatform(game)) fetchGameBoxScan(game, false);
        ui.error.clear();
        ui.note = tr(L"Pobieranie grafik…");
        ui.note_failed = false;
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    default: return;
    }
}

void Launcher::propsRefreshExtras() {
    auto& ui = custom_editor_;
    ui.extra_rows.clear();
    if (!ui.open || !ui.flags) return;
    const auto& game = launch_choices_.game;
    // The saves: one card with its buttons. Emulated games: Launchme copies the emulator's save files itself; PC games: Ludusavi.
    const bool ready = ownSaves(game) || !ludusaviProgram().empty();
    const auto saved = saveStatus(game);
    const int copies = saved.own + saved.ludusavi;
    ui.saves_title = tr(L"Kopie zapisów");
    ui.saves_status = saved.last ? tr(L"Ostatnia kopia: ") + save_center::whenLabel(saved.last) + L" · " + counts::backups(static_cast<size_t>(copies)) :
                      !ready ? std::wstring(tr(L"Kopie robi Ludusavi, a nie ma go jeszcze na tym komputerze.")) :
                      saves_.loading ? std::wstring(tr(L"Sprawdzanie kopii…")) : std::wstring(tr(L"Tej gry nie ma jeszcze w kopiach."));
    ui.extra_rows.push_back({ExtraRow::Kind::save_backup, tr(L"Kopia zapisów"), {}, ready ? tr(L"Utwórz kopię") : tr(L"Pobierz Ludusavi")});
    if (ready) ui.extra_rows.push_back({ExtraRow::Kind::save_restore, tr(L"Przywróć zapisy"), {}, tr(L"Przywróć…"), false, false,
                                        sessionState(game) == SessionState::none && (copies || !saves_.loaded)});
    ui.extra_rows.push_back({ExtraRow::Kind::save_center, tr(L"Wszystkie kopie zapisów"), {}, tr(L"Wszystkie kopie")});
    if (aureliaCloudFor(game)) ui.extra_rows.push_back({ExtraRow::Kind::aurelia_cloud, tr(L"Zapisy w chmurze · Aurelia"), {}, tr(L"Chmura")});
    const struct { ShortcutPlace place; ExtraRow::Kind kind; } places[] = {
        {ShortcutPlace::desktop, ExtraRow::Kind::shortcut_desktop},
        {ShortcutPlace::menu, ExtraRow::Kind::shortcut_menu},
        {ShortcutPlace::steam, ExtraRow::Kind::shortcut_steam},
    };
    for (const auto& entry : places) {
        if (!shortcutAvailable(game, entry.place)) continue;
        const bool on = hasShortcut(game, entry.place);
        ui.extra_rows.push_back({
            entry.kind,
            shortcutLabel(entry.place),
            on ? tr(L"Uruchamia tę grę przez Launchme.") : tr(L"Utwórz skrót uruchamiający grę przez Launchme."),
            {},
            true, on, true
        });
    }
    if (settings_.sunshine_enabled && game.installed) {
        const auto key = gameKey(game);
        const bool on = settings_.sunshine_games.contains(key);
        ui.extra_rows.push_back({
            ExtraRow::Kind::shortcut_sunshine,
            tr(L"Skrót: Sunshine / Apollo"),
            on ? tr(L"Gra jest dodana do listy aplikacji w Sunshine / Apollo.")
               : tr(L"Dodaj tę grę jako osobny skrót na hoście Sunshine / Apollo."),
            {},
            true, on, true
        });
    }
    if (ui.extra_row >= static_cast<int>(ui.extra_rows.size()))
        ui.extra_row = std::max(0, static_cast<int>(ui.extra_rows.size()) - 1);
}

void Launcher::propsExtraAccept(int row) {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.extras() || row < 0 || row >= static_cast<int>(ui.extra_rows.size())) return;
    const auto item = ui.extra_rows[static_cast<size_t>(row)];
    if (!item.enabled) return;
    const auto game = launch_choices_.game;
    ui.error.clear();
    switch (item.kind) {
    case ExtraRow::Kind::save_center:
        closeCustomEditor();
        openSaveCenter(&game);
        return;
    case ExtraRow::Kind::save_backup:
        if (ludusaviProgram().empty() && !ownSaves(game)) {
            openLudusavi();
            ui.note = tr(L"Pobieranie Ludusavi…");
        } else {
            gameSaves(game, false, false);
            ui.note = tr(L"Kopia zapisów…");
        }
        ui.note_failed = false;
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    case ExtraRow::Kind::save_restore:
        closeCustomEditor();
        askRestoreSaves(game);
        return;
    case ExtraRow::Kind::save_ludusavi:
        openLudusavi();
        return;
    case ExtraRow::Kind::aurelia_cloud:
        closeCustomEditor();
        openAurelia(&game);
        aureliaPage(aurelia_ui::Page::cloud);
        return;
    case ExtraRow::Kind::shortcut_desktop:
    case ExtraRow::Kind::shortcut_menu:
    case ExtraRow::Kind::shortcut_steam: {
        const auto place = item.kind == ExtraRow::Kind::shortcut_desktop ? ShortcutPlace::desktop :
                           item.kind == ExtraRow::Kind::shortcut_menu ? ShortcutPlace::menu : ShortcutPlace::steam;
        setShortcut(game, place, !item.on);
        propsRefreshExtras();
        ui.note = tr(L"Zapisano");
        ui.note_failed = false;
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    case ExtraRow::Kind::shortcut_sunshine: {
        const auto key = gameKey(game);
        const bool add = !item.on;
        if (add) settings_.sunshine_games.insert(key);
        else settings_.sunshine_games.erase(key);
        settingsChanged();
        propsRefreshExtras();
        ui.note = add ? tr(L"Dodawanie do Sunshine / Apollo…") : tr(L"Usuwanie z Sunshine / Apollo…");
        ui.note_failed = false;
        sunshineSyncGameShortcut(game, add);
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    }
}

// Esc, B, the close button: from a page of its own to its tab, else out, with what was typed saved. A new game asks
// again before what was typed goes.
void Launcher::customEditorCancel() {
    auto& ui = custom_editor_;
    if (!ui.open) return;
    if (ui.flags) {
        if (ui.subpage()) customEditorPageBack();
        else customEditorLeave();
        return;
    }
    if (ui.dirty && !ui.confirm_discard) {
        ui.confirm_discard = true;
        ui.error.clear();
        ui.note = tr(L"Niezapisane zmiany - naciśnij ponownie, aby odrzucić");
        ui.note_failed = true;
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    closeCustomEditor();
}
