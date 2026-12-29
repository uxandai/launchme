#pragma once
#include "../model/game.hpp"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <iterator>
#include <map>
#include <unordered_map>
#include <vector>

namespace library_view {
// Indexed like the filter menu rows. Recently played first: it is the default. release: newest
// release first, by the game index's dates (undated games last).
// installed: Ostatnio zainstalowane (when the game's folder was made); playtime: Najdłużej grane.
// rating: Najwyżej oceniane (game_index::ratingScore); shortest / longest: HowLongToBeat's main story.
// Games the index has no value for come last, by title.
enum class Order { last_played, alphabetical, added, release, installed, playtime, rating, shortest, longest, largest };
constexpr int order_count = 10;
// library-state.ini keeps the numbers of the original four orders (0 was "Domyślnie", the
// unsorted source order, now read as Recently played) so older files load unchanged; 4 is release,
// 5 installed, 6 playtime, 7 rating, 8 shortest, 9 longest, 10 largest.
inline int persistedOrder(Order order) {
    return order == Order::alphabetical ? 1 : order == Order::added ? 3 : order == Order::release ? 4 :
           order == Order::installed ? 5 : order == Order::playtime ? 6 : order == Order::rating ? 7 :
           order == Order::shortest ? 8 : order == Order::longest ? 9 : order == Order::largest ? 10 : 2;
}
inline Order orderFromPersisted(int value) {
    return value == 1 ? Order::alphabetical : value == 3 ? Order::added : value == 4 ? Order::release :
           value == 5 ? Order::installed : value == 6 ? Order::playtime : value == 7 ? Order::rating :
           value == 8 ? Order::shortest : value == 9 ? Order::longest : value == 10 ? Order::largest : Order::last_played;
}
constexpr int persisted_order_count = 11;
// Orders sorted by a value the launcher computes per game (arrange's `values`), largest first.
inline bool valueOrder(Order order) {
    return order == Order::installed || order == Order::playtime || order == Order::rating || order == Order::shortest ||
           order == Order::longest || order == Order::largest;
}
// Filtry (beside the orders in the same menu): how a game is played, read from its tags in the game index
// (Steam's store tags and features, RAWG's tags), and whether it was ever played. A game must match
// every one checked; one the index knows nothing about matches none. game_pass: played through the
// Xbox Game Pass subscription only; owned (Kupione): every other game. Both are the game's own facts.
enum class Filter { single_player, multiplayer, coop, local, online, controller, vr, unplayed, game_pass, owned,
    mac_native }; // macOS: installed as an Apple silicon build. The last one: other systems do not have it.
#ifdef __APPLE__
constexpr int filter_count = 11;
#else
constexpr int filter_count = 10;
#endif
constexpr uint32_t filterBit(Filter filter) { return 1u << static_cast<int>(filter); }
// Whether these tags say the game is played that way (Filter::unplayed: never; the caller knows).
bool tagged(Filter filter, const std::vector<std::wstring>& tags);
// The numbers are what library-state.ini keeps: new views are appended, removed ones leave their
// number unused (4 was Plakat, 6 Dyskietka, 7 Kartridż Switch, 8 Kartridż NES; viewFromPersisted reads
// them as their nearest view: Plakat as Lista+, the media carousels as Półka).
// overview (Przegląd): the focused game in a panel on the left (poster, facts, description) beside a
// grid of landscape tiles; with cinematic it has the category tab strip (LB/RB) at the top.
// bookshelf (Półka): Cover Flow in perspective, the focused game case facing front in the middle above
// a floor reflection, the others turned on both sides.
// stage (Scena): the titles alone in a narrow column on the left; the focused game over the rest of the
// screen as on PSfive's home: its background, logo, Graj / Instaluj with "…", and badges (playtime,
// achievements, platform).
// wall (Ściana): posters in rows; the focused one unfolds over four columns and two rows into a wide card with the
// game's picture, logo, facts and summary (wall_layout). album (Album): the titles on the picture's
// own colour, the picture behind a slanted edge, the poster leaning on the seam (album_layout).
// catalog (Katalog): the collections, stores and consoles as a compact list on the left, the chosen one's games as
// Siatka beside it (src/ui/catalog_layout.hpp); no category strip at the top.
// big_box (Big Box): the titles in a narrow column; the focused game's box in 3D beside them, turned by hand, with
// what the game came on, then its logo, facts, buttons and description (src/ui/big_box_view.hpp).
enum class View { grid = 0, list = 1, cinematic = 2, detailed = 3, coverflow = 5, overview = 9, bookshelf = 10, list_plus = 11, stage = 12, big_box = 13, wall = 14, album = 15, catalog = 16 };
constexpr int persisted_view_count = 17; // Saved numbers 0..16, including the removed ones.
inline View viewFromPersisted(int value) {
    return value == 4 ? View::list_plus : value >= 6 && value <= 8 ? View::bookshelf : static_cast<View>(value);
}
// The view drawer has one row per family. A family of several views (and view options) shows them
// in its Wariant option (`variants`, after Options): Lista / Lista+; Kinowy's scrolling and Przegląd;
// Coverflow's Półka / Steelbook / Piracka płyta.
enum class Family { grid, catalog, wall, list, cinematic, detailed, stage, album, coverflow, big_box };
constexpr int drawer_rows = 10;
// What each view is, in one place: the Launcher's libraryX() predicates and the layouts read it.
struct Traits {
    Family family = Family::grid;
    bool rows = false;       // A list of titles (list_layout): Lista, Lista+, Szczegółowy, Scena, Big Box.
    bool landscape = false;  // 920:430 capsules with the category tab strip (LB/RB): Kinowy, Przegląd.
    bool carousel = false;   // One row of cases around the focused one: Półka, Coverflow.
    bool actions = false;    // Graj / Instaluj and "…" beside the list: Szczegółowy, Scena, Big Box.
    bool poster_art = false; // 2:3 posters (Siatka's and Coverflow's own options decide theirs).
    bool metadata = false;   // The focused game's year, genres and description, fetched after a pause.
};
constexpr Traits traits(View view) {
    switch (view) {
    case View::catalog: return {Family::catalog, false, false, false, false, false, false};
    case View::wall: return {Family::wall, false, false, false, false, true, true};
    case View::list: return {Family::list, true, false, false, false, false, true};
    case View::list_plus: return {Family::list, true, false, false, false, true, true};
    case View::cinematic: return {Family::cinematic, false, true, false, false, false, false};
    case View::overview: return {Family::cinematic, false, true, false, false, false, true};
    case View::detailed: return {Family::detailed, true, false, false, true, false, true};
    case View::stage: return {Family::stage, true, false, false, true, false, true};
    case View::album: return {Family::album, true, false, false, true, true, true};
    case View::big_box: return {Family::big_box, true, false, false, true, true, true};
    case View::coverflow:
    case View::bookshelf: return {Family::coverflow, false, false, true, false, true, true}; // Year, developer, playtime under the cover.
    default: return {};
    }
}
inline Family family(View view) { return traits(view).family; }
inline bool coverflowFamily(View view) { return family(view) == Family::coverflow; }
inline bool carousel(View view) { return traits(view).carousel; }
inline bool posterArt(View view) { return traits(view).poster_art; }
inline bool metadata(View view) { return traits(view).metadata; }
inline bool rows(View view) { return traits(view).rows; }
inline bool landscape(View view) { return traits(view).landscape; }
inline bool tabs(View view) { return traits(view).landscape; }
inline bool actions(View view) { return traits(view).actions; }
// Every view but Siatka and Katalog shows the focused game beside or over the others, under a top bar that stays
// pinned while the games move.
inline bool preview(View view) { return view != View::grid && view != View::catalog; }
inline bool pinnedHeader(View view) { return view != View::grid; }
// The drawer's rows; a family's row opens its first view (Kinowy keeps its scrolling).
inline int drawerRow(View view) { return static_cast<int>(family(view)); }
inline View drawerView(int row) {
    constexpr View first[drawer_rows] = {View::grid, View::catalog, View::wall, View::list, View::cinematic, View::detailed, View::stage, View::album,
                                         View::bookshelf, View::big_box};
    return first[std::clamp(row, 0, drawer_rows - 1)];
}
// The views Ustawienia offers as a library's default view, each by itself.
inline constexpr View default_views[] = {View::grid, View::catalog, View::wall, View::list, View::list_plus, View::cinematic, View::overview, View::detailed,
                                         View::stage, View::album, View::bookshelf, View::big_box};
constexpr int default_view_count = static_cast<int>(std::size(default_views));
inline int defaultViewChoice(View view) {
    if (view == View::coverflow) view = View::bookshelf;
    for (int i = 0; i < default_view_count; ++i) if (default_views[i] == view) return i;
    return 0;
}
inline View defaultView(int choice) { return default_views[std::clamp(choice, 0, default_view_count - 1)]; }
// Siatka's artwork; Kinowy's scrolling: down the grid, sideways in one row, or one column on the right
// beside the game's logo, description and facts.
enum class GridArt : uint8_t { squares, posters, landscape };
enum class CinematicScroll : uint8_t { down, sideways, column };
// Pudełko: what a game's case is shown as. Auto: its console's own, a PC game's as the view has it; the others put every game
// in that one. `none` only where the view shows a flat poster otherwise (Lista+, Album).
enum class Box : uint8_t { none, automatic, big_box, dvd, blu_ray, jewel };
constexpr int box_count = 6;
struct Options {
    Order order = Order::last_played;
    bool installed_only = false;
    View view = View::grid;
    GridArt grid_art = GridArt::squares;
    bool list_year = true, list_playtime = true, list_rating = true;
    CinematicScroll cinematic_scroll = CinematicScroll::down;
    // Kinowy (sideways and column): the platform, last played and playtime beside year and genres.
    bool cinematic_platform = false, cinematic_played = false, cinematic_playtime = false;
    int overview_columns = 5;
    bool coverflow_cd = false;        // Coverflow: the CD case (Piracka płyta) instead of the steelbook.
    bool list_plus_steelbook = false; // Lista+: the poster turns into Coverflow's steelbook (no disc).
    bool bookshelf_gray = true;       // Półka: the cases beside the middle one lose their colour.
    bool bookshelf_platform = true;   // Półka: the platform's logo on a band of its colour atop the spine.
    bool stage_summary = true;        // Scena: the game's short summary under its logo (Krótki opis).
    Box box = Box::automatic;         // Półka, Big Box: Pudełko.
    Box poster_box = Box::none;       // Lista+, Album: the poster as a box in 3D.
    uint32_t filters = 0;             // Filtry: Filter bits, all of them required.
    int grid_columns = 0;             // Siatka: its columns, 0 automatic (by the screen's width).
    bool grid_collections = false;    // Siatka: the collections as tiles above the games (Kolekcje jako kafle).
    bool search_room = false;         // Never saved: Katalog with its search field open (Launcher::libraryPresentation).
    bool operator==(const Options&) const = default;
};
// The shown view's Pudełko.
inline bool posterBox(View view) { return view == View::list_plus || view == View::album; }
inline Box& boxOf(Options& options) { return posterBox(options.view) ? options.poster_box : options.box; }
inline Box boxOf(const Options& options) { return posterBox(options.view) ? options.poster_box : options.box; }
inline bool gridPosters(const Options& options) { return options.grid_art == GridArt::posters; }
inline bool gridLandscape(const Options& options) { return options.grid_art == GridArt::landscape; }
inline bool cinematicSideways(const Options& options) { return options.cinematic_scroll == CinematicScroll::sideways; }
inline bool cinematicColumn(const Options& options) { return options.cinematic_scroll == CinematicScroll::column; }
inline bool metadata(const Options& options) {
    return metadata(options.view) || (options.view == View::cinematic && options.cinematic_scroll != CinematicScroll::down);
}
inline bool posterArt(const Options& options) {
    return options.view == View::grid || options.view == View::catalog ? gridPosters(options) : options.view == View::coverflow ? !options.coverflow_cd : posterArt(options.view);
}
// A family's variants in its Wariant option, in order. detail: Kinowy's CinematicScroll, Coverflow's
// case (0 steelbook, 1 coverflow_cd); -1 when the view alone is the variant.
struct Variant { Family family; View view; int detail = -1; };
inline constexpr Variant variants[] = {
    {Family::grid, View::grid},
    {Family::catalog, View::catalog},
    {Family::wall, View::wall},
    {Family::list, View::list}, {Family::list, View::list_plus},
    {Family::cinematic, View::cinematic, 0}, {Family::cinematic, View::cinematic, 1}, {Family::cinematic, View::cinematic, 2},
    {Family::cinematic, View::overview},
    {Family::detailed, View::detailed}, {Family::stage, View::stage}, {Family::album, View::album},
    {Family::coverflow, View::bookshelf}, {Family::coverflow, View::coverflow, 0}, {Family::coverflow, View::coverflow, 1},
    {Family::big_box, View::big_box},
};
inline int variantCount(Family family) {
    int count = 0;
    for (const auto& variant : variants) count += variant.family == family;
    return count;
}
inline const Variant& variantAt(Family family, int index) {
    const Variant* last = &variants[0];
    for (const auto& variant : variants) if (variant.family == family) { last = &variant; if (index-- <= 0) break; }
    return *last;
}
// The shown variant's place in its family.
inline int variantIndex(const Options& options) {
    const int detail = options.view == View::cinematic ? static_cast<int>(options.cinematic_scroll) :
                       options.view == View::coverflow ? (options.coverflow_cd ? 1 : 0) : -1;
    int index = 0;
    for (const auto& variant : variants) {
        if (variant.family != family(options.view)) continue;
        if (variant.view == options.view && variant.detail == detail) return index;
        ++index;
    }
    return 0;
}
// Shows the variant at `index` of the shown view's family (clamped).
inline void setVariant(Options& options, int index) {
    const auto family = library_view::family(options.view);
    const auto& variant = variantAt(family, std::clamp(index, 0, variantCount(family) - 1));
    options.view = variant.view;
    if (variant.view == View::cinematic) options.cinematic_scroll = static_cast<CinematicScroll>(variant.detail);
    if (variant.view == View::coverflow) options.coverflow_cd = variant.detail == 1;
}
// Siatka's artwork as a choice: 0 square covers, 1 posters, 2 landscape tiles (wrapping).
inline int gridArt(const Options& options) { return static_cast<int>(options.grid_art); }
inline void setGridArt(Options& options, int art) { options.grid_art = static_cast<GridArt>(((art % 3) + 3) % 3); }
// The filters in force, Tylko zainstalowane included (the number on the order's button).
inline int activeFilters(const Options& options) { return (options.installed_only ? 1 : 0) + std::popcount(options.filters); }
// Siatka's columns as its option steps through them: 0 automatic, then min..max for its artwork
// (landscape tiles are wider). A number saved for the other artwork is clamped where it is used.
inline int gridColumnsMin(const Options& options) { return gridLandscape(options) ? 2 : 3; }
inline int gridColumnsMax(const Options& options) { return gridLandscape(options) ? 6 : 10; }
inline int gridColumnChoices(const Options& options) { return gridColumnsMax(options) - gridColumnsMin(options) + 2; }
inline int gridColumnsChoice(const Options& options) {
    return options.grid_columns ? std::clamp(options.grid_columns, gridColumnsMin(options), gridColumnsMax(options)) - gridColumnsMin(options) + 1 : 0;
}
inline void setGridColumnsChoice(Options& options, int choice) { options.grid_columns = choice > 0 ? gridColumnsMin(options) + choice - 1 : 0; }
inline const wchar_t* label(Filter filter) {
    switch (filter) {
    case Filter::single_player: return tr(L"Dla jednego gracza");
    case Filter::multiplayer: return tr(L"Wieloosobowe");
    case Filter::coop: return tr(L"Kooperacja");
    case Filter::local: return tr(L"2+ graczy na jednym ekranie");
    case Filter::online: return tr(L"Gra przez sieć");
    case Filter::controller: return tr(L"Obsługa pada");
    case Filter::vr: return L"VR";
    case Filter::game_pass: return L"Game Pass";
    case Filter::owned: return tr(L"Kupione");
    case Filter::mac_native: return tr(L"Natywne na Apple Silicon");
    default: return tr(L"Nigdy nie grane");
    }
}
inline const wchar_t* label(Order order) {
    switch (order) {
    case Order::alphabetical: return tr(L"Alfabetycznie");
    case Order::added: return tr(L"Ostatnio dodane");
    case Order::release: return tr(L"Data wydania");
    case Order::installed: return tr(L"Ostatnio zainstalowane");
    case Order::playtime: return tr(L"Najdłużej grane");
    case Order::rating: return tr(L"Najwyżej oceniane");
    case Order::shortest: return tr(L"Najkrótsze do przejścia");
    case Order::longest: return tr(L"Najdłuższe do przejścia");
    case Order::largest: return tr(L"Zajmuje najwięcej");
    default: return tr(L"Ostatnio grane");
    }
}
inline const wchar_t* label(View view) {
    switch (view) {
    case View::list: return tr(L"Lista");
    case View::list_plus: return tr(L"Lista+");
    case View::cinematic: return tr(L"Kinowy");
    case View::detailed: return tr(L"Szczegółowy");
    case View::stage: return tr(L"Scena");
    case View::album: return tr(L"Album");
    case View::wall: return tr(L"Ściana");
    case View::catalog: return tr(L"Katalog");
    case View::coverflow: return tr(L"Coverflow");
    case View::overview: return tr(L"Przegląd");
    case View::big_box: return L"Big Box";
    case View::bookshelf: return tr(L"Coverflow"); // Its Półka variant: one drawer row.
    default: return tr(L"Siatka");
    }
}
// A drawer row.
inline const wchar_t* label(Family family) {
    switch (family) {
    case Family::catalog: return tr(L"Katalog");
    case Family::wall: return tr(L"Ściana");
    case Family::list: return tr(L"Lista");
    case Family::cinematic: return tr(L"Kinowy");
    case Family::detailed: return tr(L"Szczegółowy");
    case Family::stage: return tr(L"Scena");
    case Family::album: return tr(L"Album");
    case Family::coverflow: return tr(L"Coverflow");
    case Family::big_box: return L"Big Box";
    default: return tr(L"Siatka");
    }
}
// A value of the Wariant option.
inline const wchar_t* label(const Variant& variant) {
    switch (variant.view) {
    case View::list_plus: return tr(L"Lista+");
    case View::cinematic: return variant.detail == 2 ? tr(L"Jedna kolumna") : variant.detail == 1 ? tr(L"W bok") : tr(L"W dół");
    case View::overview: return tr(L"Przegląd");
    case View::detailed: return tr(L"Karta");
    case View::stage: return tr(L"Scena");
    case View::album: return tr(L"Album");
    case View::wall: return tr(L"Ściana");
    case View::catalog: return tr(L"Katalog");
    case View::bookshelf: return tr(L"Półka");
    case View::big_box: return L"Big Box";
    case View::coverflow: return variant.detail == 1 ? tr(L"Piracka płyta") : L"Steelbook";
    default: return tr(L"Lista");
    }
}
// Prefer the store's acquisition date, otherwise the durable first detection in Launchme.
inline uint64_t addedTime(const Game& game, const std::map<std::string, uint64_t>& first_seen) {
    if (game.added_at) return game.added_at;
    const auto found = first_seen.find(gameKey(game));
    return found == first_seen.end() ? 0 : found->second;
}
// Hidden and private games are dropped unless `include_private` (Ctrl+H for this session).
// `released`: yyyymmdd by gameKey for Order::release (game_index::Date::sortKey; missing = undated).
// `values`: by gameKey for the valueOrder() orders (install time, minutes played, rating, length),
// largest first; missing = 0, last.
std::vector<Game> arrange(const std::vector<Game>& games, Options options, const std::map<std::string, uint64_t>& first_seen,
                          bool include_private = false, const std::unordered_map<std::string, int>* released = nullptr,
                          const std::unordered_map<std::string, uint64_t>* values = nullptr);
inline std::string selectionKey(const Game& game) {
    if (!game.version_group.empty()) return "versions:" + game.version_group;
    if (game.kind == GameKind::all) return "tile:all";
    if (game.kind == GameKind::back) return "tile:back";
    if (game.kind == GameKind::settings) return "tile:settings";
    if (game.kind == GameKind::glance) return "tile:glance";
    if (game.kind == GameKind::companion) return "tile:companion";
    if (game.kind == GameKind::add) return "tile:add";
    if (game.kind == GameKind::stores) return "tile:stores";
    if (game.kind == GameKind::category) return "tile:category:" + std::to_string(game.app_id);
    return gameKey(game);
}
}
