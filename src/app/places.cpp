// The places' tiles of the Blades home (src/ui/places.hpp): what each says now, and where it leads.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../ui/desktop_view.hpp"

#include <algorithm>

using places::Id;
namespace glyph = desktop_ui::glyph;

// Looked at once a second while the tiles show; `now`: at once, the library has changed. True: something else to draw.
bool Launcher::refreshPlaces(bool now) {
    if (!bladesActive() || category_ != 0) return false;
    const auto ms = GetTickCount64();
    if (!now && !places_.empty() && ms - places_at_ < 1000) return false;
    places_at_ = ms;
    if (bladePageOpen()) return setPlaces(bladePageTiles());
    std::vector<places::Tile> tiles;
    const auto add = [&](Id id, std::wstring title, std::wstring text, wchar_t icon, int columns = 1) -> places::Tile& {
        places::Tile tile; tile.id = id; tile.title = std::move(title); tile.text = std::move(text); tile.icon = icon; tile.columns = columns;
        tiles.push_back(std::move(tile));
        return tiles.back();
    };
    if (!public_library_.empty() && settings_.blades_library) {
        auto& tile = add(Id::library, tr(L"Wszystkie gry"), gamesLabel(static_cast<size_t>(std::count_if(public_library_.begin(), public_library_.end(), [](const Game& game) { return isGame(game) && !appEntry(game); }))), glyph::library, 2);
        // Four covers which are not in the row above: the longest played ones.
        std::vector<const Game*> pick;
        for (const auto& game : grouped_library_) if (isGame(game) && !appEntry(game) && game.visibility == GameVisibility::public_game) pick.push_back(&game);
        const auto minutes = [](const Game& game) { return game.store_playtime_minutes; };
        const size_t most = std::min<size_t>(pick.size(), 4);
        std::partial_sort(pick.begin(), pick.begin() + static_cast<std::ptrdiff_t>(most), pick.end(), [&](const Game* a, const Game* b) { return minutes(*a) > minutes(*b); });
        for (size_t i = 0; i < most; ++i) {
            const auto* art = art_.find(gameKey(*pick[i]));
            if (art && art->poster) tile.pictures.push_back(art->poster);
            else requestArt(*pick[i], CoverMessage::Kind::poster, true);
        }
        if (tile.pictures.size() == 1) tile.pictures.clear(); // One alone would fill the tile.
    }
    if (settings_.blades_stores && storeTabCount() > 0 && profileAllows(profiles::Action::stores)) {
        const auto free = std::max(store_hub_.feed.free_now.size(), giveaways_.offers.size());
        add(Id::stores, tr(L"Sklepy"), free ? std::wstring(tr(L"Darmowe gry: ")) + std::to_wstring(free) : std::wstring(tr(L"Gry, promocje, pluginy")), glyph::shop);
    }
    if (settings_.blades_downloads && profileAllows(profiles::Action::install)) {
        std::vector<downloads_ui::Row> rows;
        const auto games = collectDownloads(rows);
        auto& tile = add(Id::downloads, tr(L"Pobierania"), tr(L"Nic się nie pobiera"), glyph::download);
        const auto moving = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row.moving; });
        if (moving != rows.end()) {
            const auto at = static_cast<size_t>(moving - rows.begin());
            tile.text = at < games.size() ? games[at].name.get() : std::wstring{};
            if (moving->fraction) { tile.progress = *moving->fraction; tile.text += (tile.text.empty() ? L"" : L", ") + std::to_wstring(static_cast<int>(*moving->fraction * 100)) + L"%"; }
        } else if (!rows.empty()) tile.text = std::wstring(tr(L"W kolejce: ")) + std::to_wstring(rows.size());
    }
    if (settings_.blades_shots && profileAllows(profiles::Action::screenshots)) {
        const auto& all = screenshots_.ui.all;
        auto& tile = add(Id::screenshots, tr(L"Zrzuty ekranu"), all.empty() ? std::wstring(tr(L"Tu trafią Twoje zdjęcia z gier")) : std::wstring(tr(L"Zdjęcia: ")) + std::to_wstring(all.size()), glyph::picture, 2);
        if (place_shot_) tile.pictures = {place_shot_};
        requestPlaceShot();
    }
    if (settings_.blades_glance && !settings_.handheld_mode && settings_.glance) {
        const auto note = giveawayNote();
        add(Id::glance, L"Glance", note.empty() ? std::wstring(tr(L"Newsy i premiery")) : note, 0xE787);
    }
    if (settings_.blades_assistant && settings_.companion) add(Id::assistant, companion::name(companionLook()), tr(L"Zapytaj ją o grę"), 0xE8F2);
    const auto taken = [&] { int cells = 0; for (const auto& tile : tiles) cells += tile.columns; return cells; };
    const int room = hubLayout().placeColumns() * hub_layout::Layout::place_rows;
    if (taken() > room) for (auto& tile : tiles) if (tile.id == Id::screenshots) tile.columns = 1;
    if (settings_.blades_music && taken() < room) add(Id::music, tr(L"Muzyka"), music_.active ? music_.playing_album.title : std::wstring(tr(L"Ścieżki dźwiękowe")), glyph::music);
    places::fillRows(tiles, hubLayout().placeColumns(), hub_layout::Layout::place_rows);
    return setPlaces(std::move(tiles));
}

// True: not the tiles that stand there already. The focus stays on its tile.
bool Launcher::setPlaces(std::vector<places::Tile> tiles) {
    const auto same = [](const places::Tile& a, const places::Tile& b) {
        return a.sameAs(b) && a.title == b.title && a.text == b.text && a.columns == b.columns && a.progress == b.progress && a.badge == b.badge && a.pictures == b.pictures;
    };
    if (tiles.size() == places_.size() && std::equal(tiles.begin(), tiles.end(), places_.begin(), same)) return false;
    const auto focused = place_focus_ >= 0 && place_focus_ < static_cast<int>(places_.size()) ? std::optional(places_[static_cast<size_t>(place_focus_)]) : std::nullopt;
    const bool same_places = tiles.size() == places_.size() && std::equal(tiles.begin(), tiles.end(), places_.begin(), [](const auto& a, const auto& b) { return a.sameAs(b); });
    places_ = std::move(tiles);
    if (focused) {
        const auto kept = std::find_if(places_.begin(), places_.end(), [&](const auto& tile) { return tile.sameAs(*focused); });
        place_focus_ = kept == places_.end() ? (bladePageOpen() && !places_.empty() ? std::min(place_focus_, static_cast<int>(places_.size()) - 1) : -1) : static_cast<int>(kept - places_.begin());
    }
    if (!same_places) place_last_ = -1; // Not while only a download's percent goes on.
    return true;
}

// The newest screenshot, read once for each one that becomes the newest; the folders are looked through once a run
// here, and afresh whenever the gallery opens.
void Launcher::requestPlaceShot(bool scan) {
    if (!screenshots_.scanned_once) {
        if (!screenshots_.scan_busy && !public_library_.empty() && (scan || place_scan_)) refreshScreenshots();
        return;
    }
    const auto& all = screenshots_.ui.all;
    const auto newest = std::max_element(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.captured_at < b.captured_at; });
    const auto id = newest == all.end() ? std::string{} : newest->id;
    if (id == place_shot_id_) return;
    place_shot_id_ = id;
    place_shot_.reset();
    if (id.empty()) return;
    runOnWorker([file = newest->path, spare = newest->thumbnail] { return readScreenshotFile(file, spare); }, [id](Launcher& app, std::optional<ImageBytes> picture) {
        if (app.place_shot_id_ != id) return;
        app.place_shot_ = picture ? std::move(*picture) : ImageBytes{};
        if (app.refreshPlaces(true)) InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

void Launcher::placeRun(const places::Tile& tile) {
    switch (tile.id) {
    case Id::search: openSearch(); break;
    case Id::library: openLibrary(); break;
    case Id::stores: openStores(); break;
    case Id::downloads: openDownloads(); break;
    case Id::screenshots: openScreenshots(); break;
    case Id::glance: openGlance(); break;
    case Id::friends: openFriendsList(); break;
    case Id::person: friendsPersonOpen(tile.person); break;
    case Id::game:
        for (const auto& game : public_library_) if (isGame(game) && gameKey(game) == tile.key) { openDetails(Game(game)); return; }
        navigationBoundary();
        break;
    case Id::phone:
        settings_state_.category = static_cast<int>(settings_ui::Category::companion);
        openSettings();
        if (!settingsOpen()) break;
        settings_state_.options = true;
        openSettingsPage(settings_ui::Page::phone);
        settings_page_exits_ = true; // Back: the tile again.
        break;
    case Id::settings_category: settings_state_.category = tile.category; openSettings(); break;
    case Id::profiles:
        if (profiles_.store.people.size() > 1) openSignIn();
        else { settings_state_.category = static_cast<int>(settings_ui::Category::profiles); openSettings(); }
        break;
    case Id::music: openMusicPlayer(); break;
    case Id::profile: openProfile(); break;
    case Id::achievements: openProfile(profile_ui::Section::recent); break;
    case Id::assistant: openCompanion(); break;
    case Id::settings: openSettings(); break;
    case Id::power: openPowerMenu(); break;
    default: break;
    }
}

// Accept on a focused tile; false: the focus is elsewhere.
bool Launcher::placeAccept() {
    if (!placesFocused() || quick_open_ || friends_open_ || menu_open_ || category_menu_open_ || pending_launch_) return false;
    const auto tile = places_[static_cast<size_t>(place_focus_)]; // Its page may be built again meanwhile.
    placeRun(tile);
    return true;
}
