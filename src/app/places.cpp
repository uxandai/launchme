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
    std::vector<places::Tile> tiles;
    const auto add = [&](Id id, std::wstring title, std::wstring text, wchar_t icon, int columns = 1) -> places::Tile& {
        places::Tile tile; tile.id = id; tile.title = std::move(title); tile.text = std::move(text); tile.icon = icon; tile.columns = columns;
        tiles.push_back(std::move(tile));
        return tiles.back();
    };
    const auto category = [&](std::string_view id) -> const Category* {
        const auto found = std::find_if(categories_.begin(), categories_.end(), [&](const Category& one) { return one.id == id; });
        return found == categories_.end() ? nullptr : &*found;
    };
    const auto names = [](const Category& one) { // What is behind the tile: the first ones by name.
        std::wstring text;
        for (const auto& game : one.games) if (game.kind != GameKind::back && !game.name.empty()) { text += (text.empty() ? L"" : L", ") + game.name; if (text.size() > 60) break; }
        return text;
    };
    if (!public_library_.empty()) {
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
    if (storeTabCount() > 0 && profileAllows(profiles::Action::stores)) {
        const auto free = store_hub_.feed.free_now.size();
        add(Id::stores, tr(L"Sklepy"), free ? std::wstring(tr(L"Darmowe gry: ")) + std::to_wstring(free) : std::wstring(tr(L"Gry, promocje, pluginy")), glyph::shop);
    }
    if (profileAllows(profiles::Action::install)) {
        std::vector<downloads_ui::Row> rows;
        const auto games = collectDownloads(rows);
        auto& tile = add(Id::downloads, tr(L"Pobierania"), tr(L"Nic się nie pobiera"), glyph::download);
        const auto moving = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row.moving; });
        if (moving != rows.end()) {
            const auto at = static_cast<size_t>(moving - rows.begin());
            tile.text = at < games.size() ? games[at].name : std::wstring{};
            if (moving->fraction) { tile.progress = *moving->fraction; tile.text += (tile.text.empty() ? L"" : L", ") + std::to_wstring(static_cast<int>(*moving->fraction * 100)) + L"%"; }
        } else if (!rows.empty()) tile.text = std::wstring(tr(L"W kolejce: ")) + std::to_wstring(rows.size());
    }
    if (profileAllows(profiles::Action::screenshots)) {
        const auto& all = screenshots_.ui.all;
        auto& tile = add(Id::screenshots, tr(L"Zrzuty ekranu"), all.empty() ? std::wstring(tr(L"Tu trafią Twoje zdjęcia z gier")) : std::wstring(tr(L"Zdjęcia: ")) + std::to_wstring(all.size()), glyph::picture, 2);
        if (place_shot_) tile.pictures = {place_shot_};
        requestPlaceShot();
    }
    if (settings_.glance) add(Id::glance, L"Glance", tr(L"Newsy i premiery"), 0xE787);
    if (profileAllows(profiles::Action::friends)) {
        const auto playing = std::count_if(friends_.friends.begin(), friends_.friends.end(), [](const FriendInfo& person) { return !person.game.empty(); });
        const auto online = std::count_if(friends_.friends.begin(), friends_.friends.end(), [](const FriendInfo& person) { return person.status > 0; });
        add(Id::friends, tr(L"Znajomi"), playing ? std::wstring(tr(L"Grają teraz: ")) + std::to_wstring(playing) : online ? std::wstring(tr(L"Dostępni: ")) + std::to_wstring(online) : std::wstring(tr(L"Kto gra i w co")), glyph::people);
    }
    if (settings_.companion) add(Id::assistant, companion::name(companionLook()), tr(L"Zapytaj ją o grę"), 0xE8F2);
    if (const auto* consoles = category("emulation")) add(Id::emulation, consoles->title, names(*consoles), glyph::tv);
    if (const auto* stores = category("pc-platforms")) add(Id::platforms, stores->title, names(*stores), glyph::monitor);
    if (const auto* own = category("collections")) add(Id::collections, own->title, names(*own), glyph::folder);
    const auto taken = [&] { int cells = 0; for (const auto& tile : tiles) cells += tile.columns; return cells; };
    constexpr int room = hub_layout::Layout::place_columns * hub_layout::Layout::place_rows;
    const bool settings = profileAllows(profiles::Action::settings);
    if (taken() + (settings ? 1 : 0) > room) for (auto& tile : tiles) if (tile.id == Id::screenshots) tile.columns = 1;
    if (taken() + (settings ? 1 : 0) < room) add(Id::music, tr(L"Muzyka"), music_.active ? music_.playing_album.title : std::wstring(tr(L"Ścieżki dźwiękowe")), glyph::music);
    if (settings) add(Id::settings, tr(L"Ustawienia"), tr(L"Wygląd, dźwięk, konta"), glyph::settings);
    // Two full rows: what is missing here makes the last tiles wider.
    for (int guard = 0; taken() < room && guard < 4 && !tiles.empty(); ++guard) {
        const auto narrow = std::find_if(tiles.rbegin(), tiles.rend(), [](const auto& tile) { return tile.columns == 1; });
        if (narrow == tiles.rend()) break;
        narrow->columns = 2;
    }
    const auto same = [](const places::Tile& a, const places::Tile& b) {
        return a.id == b.id && a.title == b.title && a.text == b.text && a.columns == b.columns && a.progress == b.progress && a.badge == b.badge && a.pictures == b.pictures;
    };
    if (tiles.size() == places_.size() && std::equal(tiles.begin(), tiles.end(), places_.begin(), same)) return false;
    const auto focused = place_focus_ >= 0 && place_focus_ < static_cast<int>(places_.size()) ? std::optional(places_[static_cast<size_t>(place_focus_)].id) : std::nullopt;
    const bool same_places = tiles.size() == places_.size() && std::equal(tiles.begin(), tiles.end(), places_.begin(), [](const auto& a, const auto& b) { return a.id == b.id; });
    places_ = std::move(tiles);
    if (focused) {
        const auto kept = std::find_if(places_.begin(), places_.end(), [&](const auto& tile) { return tile.id == *focused; });
        place_focus_ = kept == places_.end() ? -1 : static_cast<int>(kept - places_.begin());
    }
    if (!same_places) place_last_ = -1; // Not while only a download's percent goes on.
    return true;
}

// The newest screenshot, read once for each one that becomes the newest; the folders are looked through once a run
// here, and afresh whenever the gallery opens.
void Launcher::requestPlaceShot() {
    if (!screenshots_.scanned_once) {
        if (!screenshots_.scan_busy && !public_library_.empty() && place_scan_) refreshScreenshots();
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

void Launcher::placeRun(places::Id id) {
    const auto blade = [&](std::string_view category) {
        for (size_t i = 0; i < categories_.size(); ++i) if (categories_[i].id == category) { place_focus_ = -1; audio_.drawer(); showCategory(i); return; }
        navigationBoundary();
    };
    switch (id) {
    case Id::search: openSearch(); break;
    case Id::library: openLibrary(); break;
    case Id::stores: openStores(); break;
    case Id::downloads: openDownloads(); break;
    case Id::screenshots: openScreenshots(); break;
    case Id::glance: openGlance(); break;
    case Id::friends: openFriendsList(); break;
    case Id::emulation: blade("emulation"); break;
    case Id::platforms: blade("pc-platforms"); break;
    case Id::collections: blade("collections"); break;
    case Id::music: openMusicPlayer(); break;
    case Id::profile: openProfile(); break;
    case Id::assistant: openCompanion(); break;
    case Id::settings: openSettings(); break;
    case Id::power: openPowerMenu(); break;
    default: break;
    }
}

// Accept on a focused tile; false: the focus is elsewhere.
bool Launcher::placeAccept() {
    if (!placesFocused() || quick_open_ || friends_open_ || menu_open_ || category_menu_open_ || pending_launch_) return false;
    placeRun(places_[static_cast<size_t>(place_focus_)].id);
    return true;
}
