// The Blades home's pages at the right of the games (src/app/hub.cpp): who is playing, the player's own week and the
// settings, each a board of places' tiles (src/ui/places.hpp).
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../friends/friend_networks.hpp"
#include "../library/steam_stats.hpp"
#include "../ui/desktop_view.hpp"

#include <algorithm>

using places::Id;
using places::Page;
namespace glyph = desktop_ui::glyph;

std::vector<places::Tile> Launcher::bladePageTiles() {
    std::vector<places::Tile> tiles;
    constexpr size_t most = hub_layout::Layout::board_columns * hub_layout::Layout::board_rows;
    const auto add = [&](Id id, std::wstring title, std::wstring text, wchar_t icon, int columns = 1) -> places::Tile& {
        places::Tile tile;
        tile.id = id; tile.title = std::move(title); tile.text = std::move(text); tile.icon = icon; tile.columns = columns;
        tiles.push_back(std::move(tile));
        return tiles.back();
    };
    if (blade_page_ == Page::friends) {
        // Everyone who plays, then everyone who is there; the rest behind the first tile.
        const auto& all = friends_.friends;
        const auto playing = std::count_if(all.begin(), all.end(), [](const FriendInfo& person) { return !person.game.empty(); });
        const auto online = std::count_if(all.begin(), all.end(), [](const FriendInfo& person) { return person.status > 0; });
        auto& everyone = add(Id::friends, tr(L"Wszyscy znajomi"), playing ? std::wstring(tr(L"Grają teraz: ")) + std::to_wstring(playing) : online ? std::wstring(tr(L"Dostępni: ")) + std::to_wstring(online) :
            friends_loading_ ? std::wstring(tr(L"Wczytywanie…")) :
            !friends_.error.empty() ? friends_.error : std::wstring(tr(L"Nikogo teraz nie ma")), glyph::people);
        if (!playing && !online) everyone.columns = 2;
        for (const bool in_game : {true, false})
            for (const auto& person : all) {
                if (tiles.size() == most || person.game.empty() == in_game || (!in_game && person.status <= 0)) continue;
                auto& tile = add(Id::person, person.name, friend_networks::statusText(person), glyph::people);
                tile.person = person.id; tile.network = person.network;
            }
        return tiles;
    }
    if (blade_page_ == Page::profile) {
        DrawerDashboard week;
        profileTile(week);
        add(Id::profile, week.profile_name, week.profile_value, glyph::profile, 2).key = currentProfile().avatar;
        const bool unlocked = !history_.unlocks.empty();
        if (settings_.blades_achievements) add(Id::achievements, tr(L"Osiągnięcia"), unlocked ? std::wstring(tr(L"Ostatnio: ")) + history_.unlocks.front().name : std::wstring(tr(L"Tu trafią zdobyte osiągnięcia")), glyph::star, 2);
        // The game played the longest, in its picture.
        const Game* longest = nullptr;
        if (settings_.blades_longest) for (const auto& game : public_library_)
            if (isGame(game) && !appEntry(game) && game.visibility == GameVisibility::public_game && game.store_playtime_minutes && (!longest || game.store_playtime_minutes > longest->store_playtime_minutes)) longest = &game;
        if (longest) {
            auto& tile = add(Id::game, longest->name, std::wstring(tr(L"Najdłużej grana: ")) + formatPlaytime(longest->store_playtime_minutes), glyph::game, 2);
            tile.key = gameKey(*longest);
            if (const auto* art = art_.find(tile.key); art && art->hero) tile.pictures = {art->hero};
            else requestArt(*longest, CoverMessage::Kind::hero, true);
        }
        if (settings_.blades_gallery && profileAllows(profiles::Action::screenshots)) {
            const auto& shots = screenshots_.ui.all;
            auto& tile = add(Id::screenshots, tr(L"Zrzuty ekranu"), shots.empty() ? std::wstring(tr(L"Tu trafią Twoje zdjęcia z gier")) : std::wstring(tr(L"Zdjęcia: ")) + std::to_wstring(shots.size()), glyph::picture, 2);
            if (place_shot_) tile.pictures = {place_shot_};
            requestPlaceShot();
        }
        std::wstring names;
        for (const auto& person : profiles_.store.people) names += (names.empty() ? L"" : L", ") + person.name;
        const bool several = profiles_.store.people.size() > 1;
        const bool settings = profileAllows(profiles::Action::settings);
        if (settings && settings_.blades_phone) add(Id::phone, tr(L"Telefon"), tr(L"Biblioteka, pilot i klawiatura w przeglądarce telefonu."), glyph::phone, 2);
        add(Id::profiles, several ? tr(L"Zmień profil") : tr(L"Profile"), several ? names : std::wstring(tr(L"Osobne konto dla domownika albo dziecka")), glyph::people, 2);
        int cells = 0; for (const auto& tile : tiles) cells += tile.columns;
        places::fillRows(tiles, hub_layout::Layout::board_columns, (cells + hub_layout::Layout::board_columns - 1) / hub_layout::Layout::board_columns);
        return tiles;
    }
    // A child finds only what is open to it (Launcher::profileClosedCategories).
    for (size_t i = 0; i < settings_ui::categories.size(); ++i) {
        const int category = static_cast<int>(i);
        if (!settings_ui::categoryOpen(category)) continue;
        add(Id::settings_category, tr(settings_ui::categories[i].title), tr(settings_ui::categories[i].description), glyph::settings).category = category;
    }
    if (tiles.size() + 1 == most) tiles.back().columns = 2; // Windows has one category less: the last row is full all the same.
    return tiles;
}
