#include "library_state.hpp"
#include "atomic_file.hpp"
#include "nfc_reader.hpp"
#include "text_encoding.hpp"
#include "../library/smart_filter.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <charconv>
#include <cmath>
#include <iterator>
#include <optional>
#include <type_traits>

namespace {
std::string encoded(std::string_view value) { return key_codec::encode(value); }
bool validField(std::string_view value) {
    return value.size() <= 1024 && value.find_first_of("\r\n\0", 0, 3) == std::string_view::npos;
}
// Wyklucz grę: any store's game, a scanned DRM-free one, an emulated game or a Steam shortcut (gameKey).
bool exclusionKey(std::string_view key) {
    for (const std::string_view prefix : {"steam:", "gog:", "epic:", "battlenet:", "ea:", "ubisoft:", "amazon:", "xbox:", "multimc:", "drmfree:", "shortcut:"})
        if (key.starts_with(prefix) && key.size() > prefix.size()) return true;
    return false;
}
bool endOfRow(std::istream& row) { row >> std::ws; return row.eof() && !row.bad(); }
bool field(std::istream& input, std::string& value) {
    std::string token;
    if (!(input >> std::quoted(token)) || token.size() > 2048) return false;
    const auto decoded = key_codec::decode(token);
    if (!decoded || decoded->find_first_of("\r\n\0", 0, 3) != std::string::npos) return false;
    value = *decoded; return true;
}
}
namespace {
// A library's view options: `key=value` pairs, every one optional (its default when absent); keys this
// build does not know are skipped, so a newer build's row still loads here.
constexpr const char* grid_arts[] = {"squares", "posters", "landscape"};
constexpr const char* cinematic_scrolls[] = {"down", "sideways", "column"};
bool readViewOptions(std::istream& row, library_view::Options& options) {
    std::string pair;
    while (row >> pair) {
        const auto equals = pair.find('=');
        if (equals == std::string::npos || !equals) return false;
        const std::string_view key = std::string_view(pair).substr(0, equals), value = std::string_view(pair).substr(equals + 1);
        const auto number = [&](long long low, long long high) -> std::optional<long long> {
            long long parsed = 0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (error != std::errc{} || end != value.data() + value.size() || parsed < low || parsed > high) return {};
            return parsed;
        };
        const auto flag = [&](bool& target) { const auto bit = number(0, 1); if (bit) target = *bit != 0; return bit.has_value(); };
        const auto name = [&](const auto& names, auto& target) {
            for (size_t i = 0; i < std::size(names); ++i)
                if (value == names[i]) { target = static_cast<std::remove_reference_t<decltype(target)>>(i); return true; }
            return false;
        };
        bool ok = true;
        if (key == "order") { const auto order = number(0, library_view::persisted_order_count - 1); ok = order.has_value(); if (ok) options.order = library_view::orderFromPersisted(static_cast<int>(*order)); }
        else if (key == "view") { const auto view = number(0, library_view::persisted_view_count - 1); ok = view.has_value(); if (ok) options.view = library_view::viewFromPersisted(static_cast<int>(*view)); }
        else if (key == "installed") ok = flag(options.installed_only);
        else if (key == "filters") { const auto bits = number(0, (1ll << library_view::filter_count) - 1); ok = bits.has_value(); if (ok) options.filters = static_cast<uint32_t>(*bits); }
        else if (key == "grid-art") ok = name(grid_arts, options.grid_art);
        else if (key == "grid-columns") { const auto columns = number(0, 10); ok = columns && *columns != 1; if (ok) options.grid_columns = static_cast<int>(*columns); }
        else if (key == "grid-collections") ok = flag(options.grid_collections);
        else if (key == "list-year") ok = flag(options.list_year);
        else if (key == "list-playtime") ok = flag(options.list_playtime);
        else if (key == "list-rating") ok = flag(options.list_rating);
        else if (key == "list-plus-steelbook") ok = flag(options.list_plus_steelbook);
        else if (key == "cinematic-scroll") ok = name(cinematic_scrolls, options.cinematic_scroll);
        else if (key == "cinematic-platform") ok = flag(options.cinematic_platform);
        else if (key == "cinematic-played") ok = flag(options.cinematic_played);
        else if (key == "cinematic-playtime") ok = flag(options.cinematic_playtime);
        else if (key == "overview-columns") { const auto columns = number(2, 5); ok = columns.has_value(); if (ok) options.overview_columns = static_cast<int>(*columns); }
        else if (key == "coverflow-cd") ok = flag(options.coverflow_cd);
        else if (key == "bookshelf-gray") ok = flag(options.bookshelf_gray);
        else if (key == "bookshelf-platform") ok = flag(options.bookshelf_platform);
        else if (key == "box") { const auto box = number(1, library_view::box_count - 1); ok = box.has_value(); if (ok) options.box = static_cast<library_view::Box>(*box); }
        else if (key == "poster-box") { const auto box = number(0, library_view::box_count - 1); ok = box.has_value(); if (ok) options.poster_box = static_cast<library_view::Box>(*box); }
        else if (key == "stage-summary") ok = flag(options.stage_summary);
        if (!ok) return false;
    }
    return row.eof() && !row.bad();
}
void writeViewOptions(std::ostream& output, const library_view::Options& o) {
    output << "order=" << library_view::persistedOrder(o.order) << " view=" << static_cast<int>(o.view) << " installed=" << o.installed_only
           << " filters=" << o.filters << " grid-art=" << grid_arts[static_cast<int>(o.grid_art)] << " grid-columns=" << o.grid_columns
           << " grid-collections=" << o.grid_collections << " list-year=" << o.list_year << " list-playtime=" << o.list_playtime
           << " list-rating=" << o.list_rating << " list-plus-steelbook=" << o.list_plus_steelbook
           << " cinematic-scroll=" << cinematic_scrolls[static_cast<int>(o.cinematic_scroll)] << " cinematic-platform=" << o.cinematic_platform
           << " cinematic-played=" << o.cinematic_played << " cinematic-playtime=" << o.cinematic_playtime
           << " overview-columns=" << o.overview_columns << " coverflow-cd=" << o.coverflow_cd << " bookshelf-gray=" << o.bookshelf_gray
           << " bookshelf-platform=" << o.bookshelf_platform << " stage-summary=" << o.stage_summary
           << " box=" << static_cast<int>(o.box) << " poster-box=" << static_cast<int>(o.poster_box);
}
// One row into `result`; false when it is malformed or of an unknown kind.
bool parseRow(const std::string& line, LibraryState& result) {
        std::istringstream row(line); row.imbue(std::locale::classic());
        std::string kind; if (!(row >> kind)) return true;
        if (kind == "bookmark") {
            LibraryBookmark bookmark; int place = 0; std::string platform;
            if (!(row >> bookmark.account >> place && place >= 0 && place <= 2 && field(row, bookmark.category) &&
                field(row, bookmark.selection) && field(row, bookmark.source) && field(row, platform) && row >> bookmark.scroll &&
                std::isfinite(bookmark.scroll) && bookmark.scroll >= 0)) return {};
            bookmark.place = static_cast<LibraryPlace>(place); bookmark.platform = text_encoding::wide(platform);
            if (!platform.empty() && bookmark.platform.empty()) return {};
            if (!endOfRow(row) && !field(row, bookmark.gog_account)) return {};
            if (!endOfRow(row) && !field(row, bookmark.epic_account)) return {};
            result.bookmark = std::move(bookmark);
        } else if (kind == "view-options") {
            std::string scope;
            if (!field(row, scope)) return {};
            library_view::Options options;
            if (!readViewOptions(row, options)) return {};
            result.options[scope] = options;
            return true;
        } else if (kind == "option") { // Older files: the same as positional columns, each one appended at the end.
            std::string scope; int order = 0, installed = 0, view = 0;
            if (!(field(row, scope) && row >> order >> installed && order >= 0 && order < library_view::persisted_order_count && (installed == 0 || installed == 1))) return {};
            // The view column was added later; older files have none (grid). Removed views read as their nearest one.
            if (!endOfRow(row) && (!(row >> view) || view < 0 || view >= library_view::persisted_view_count)) return {};
            result.options[scope] = {library_view::orderFromPersisted(order), installed != 0, library_view::viewFromPersisted(view)};
            if (!endOfRow(row)) {
                int poster = 0, year = 0, time = 0, rating = 0, horizontal = 0, columns = 0, cd = 0;
                const auto bit = [](int value) { return value == 0 || value == 1; };
                if (!(row >> poster >> year >> time >> rating >> horizontal >> columns >> cd) || !bit(poster) || !bit(year) ||
                    !bit(time) || !bit(rating) || !bit(horizontal) || columns < 2 || columns > 5 || !bit(cd)) return {};
                auto& options = result.options[scope];
                if (poster) options.grid_art = library_view::GridArt::posters;
                options.list_year = year != 0; options.list_playtime = time != 0; options.list_rating = rating != 0;
                if (horizontal) options.cinematic_scroll = library_view::CinematicScroll::sideways;
                options.overview_columns = columns; options.coverflow_cd = cd != 0;
                // Lista+'s steelbook, appended later: older rows end before it (off).
                if (!endOfRow(row)) {
                    int steelbook = 0;
                    if (!(row >> steelbook) || !bit(steelbook)) return {};
                    options.list_plus_steelbook = steelbook != 0;
                }
                // Siatka's landscape tiles and Kinowy's column and facts, appended after that (off).
                if (!endOfRow(row)) {
                    int landscape = 0, column = 0, platform = 0, played = 0, playtime = 0;
                    if (!(row >> landscape >> column >> platform >> played >> playtime) || !bit(landscape) || !bit(column) ||
                        !bit(platform) || !bit(played) || !bit(playtime)) return {};
                    if (landscape && !poster) options.grid_art = library_view::GridArt::landscape;
                    if (column && !horizontal) options.cinematic_scroll = library_view::CinematicScroll::column;
                    options.cinematic_platform = platform != 0; options.cinematic_played = played != 0; options.cinematic_playtime = playtime != 0;
                }
                // Półka's grey side cases and platform band, appended after that (on when absent).
                if (!endOfRow(row)) {
                    int gray = 1, platform = 1;
                    if (!(row >> gray >> platform) || !bit(gray) || !bit(platform)) return {};
                    options.bookshelf_gray = gray != 0; options.bookshelf_platform = platform != 0;
                }
                // Scena's short summary, appended after that (on when absent).
                if (!endOfRow(row)) {
                    int summary = 1;
                    if (!(row >> summary) || !bit(summary)) return {};
                    options.stage_summary = summary != 0;
                }
                // Filtry and Siatka's columns, appended after that (none; automatic).
                if (!endOfRow(row)) {
                    unsigned long long filters = 0; int grid_columns = 0;
                    if (!(row >> filters >> grid_columns) || filters >= (1ull << library_view::filter_count) || (grid_columns != 0 && (grid_columns < 2 || grid_columns > 10))) return {};
                    options.filters = static_cast<uint32_t>(filters); options.grid_columns = grid_columns;
                }
                // Siatka's collection tiles, appended after that (off when absent).
                if (!endOfRow(row)) {
                    int tiles = 0;
                    if (!(row >> tiles) || !bit(tiles)) return {};
                    options.grid_collections = tiles != 0;
                }
            }
        } else if (kind == "collection-name") {
            std::string scope, name;
            if (!field(row, scope) || !field(row, name) || scope.empty() || name.empty()) return {};
            auto wide = text_encoding::wide(name);
            if (wide.empty() || wide.size() > 200) return {};
            result.collections.names[scope] = std::move(wide);
        } else if (kind == "collection-member") {
            std::string scope, key; int member = 0;
            if (!field(row, scope) || !field(row, key) || !(row >> member) || scope.empty() || key.empty() || (member != 0 && member != 1)) return {};
            result.collections.members[scope][key] = member != 0;
        } else if (kind == "collection-rules") {
            std::string id, rules;
            if (!field(row, id) || !field(row, rules) || !id.starts_with("local:") || !smart_filter::decode(rules)) return {};
            result.collections.rules[std::move(id)] = std::move(rules);
        } else if (kind == "collection-create") {
            std::string scope;
            if (!field(row, scope) || scope.find(":user-collections.uc-launchme-") == scope.npos) return {};
            result.collections.creates.insert(std::move(scope));
        } else if (kind == "preferred-version") {
            std::string group, key;
            if (!field(row, group) || !field(row, key) || group.empty() || key.empty()) return {};
            result.preferred_versions[group] = key;
        } else if (kind == "merged-game") {
            std::string key, other;
            if (!field(row, key) || !field(row, other) || key.empty() || other.empty() || key == other) return {};
            result.merged_games[std::move(key)] = std::move(other);
        } else if (kind == "hidden" || kind == "mod-tip") {
            std::string key;
            if (!field(row, key) || key.empty()) return {};
            (kind == "hidden" ? result.hidden : result.dismissed_mod_tips).insert(std::move(key));
        } else if (kind == "steam-hidden-pending") {
            std::string key; int hidden = 0;
            if (!field(row, key) || !key.starts_with("steam-user:") || key.find("/steam:") == key.npos ||
                !(row >> hidden) || (hidden != 0 && hidden != 1)) return {};
            result.steam_hidden_pending[key] = hidden != 0;
        } else if (kind == "steam-private-pending") {
            std::string key; int priv = 0;
            if (!field(row, key) || !key.starts_with("steam-user:") || key.find("/steam:") == key.npos ||
                !(row >> priv) || (priv != 0 && priv != 1)) return {};
            result.steam_private_pending[key] = priv != 0;
        } else if (kind == "steam-unsynced") {
            std::string key; int value = 0;
            if (!field(row, key) || key.empty() || !(row >> value) || (value != 0 && value != 1)) return {};
            result.steam_unsynced[key] = value != 0;
        } else if (kind == "excluded-game") {
            std::string key, name;
            if (!field(row, key) || !exclusionKey(key) || !field(row, name)) return {};
            auto title = text_encoding::wide(name);
            if ((!name.empty() && title.empty()) || title.size() > 200) return {};
            result.excluded_games[std::move(key)] = std::move(title);
        } else if (kind == "game-emulator") {
            std::string key, id, program;
            if (!field(row, key) || !field(row, id) || !field(row, program) || key.empty() || (id.empty() == program.empty()) || id.size() > 32) return {};
            auto path = text_encoding::wide(program);
            if (!program.empty() && path.empty()) return {};
            result.game_emulators[std::move(key)] = {std::move(id), std::move(path)};
        } else if (kind == "launch-arguments") {
            std::string key, options;
            if (!field(row, key) || !field(row, options) || key.empty() || options.empty()) return {};
            auto text = text_encoding::wide(options);
            if (text.empty()) return {};
            result.launch_arguments[std::move(key)] = std::move(text);
        } else if (kind == "launch-program") {
            std::string key, program;
            if (!field(row, key) || !field(row, program) || key.empty() || program.empty()) return {};
            auto text = text_encoding::wide(program);
            if (text.empty()) return {};
            result.launch_programs[std::move(key)] = std::move(text);
        } else if (kind == "launch-flags") {
            std::string key; unsigned bits = 0;
            if (!field(row, key) || key.empty() || !(row >> bits) || !bits || (bits & ~launch_flag::all)) return {};
            result.launch_flags[std::move(key)] = bits;
        } else if (kind == "launch-sets") {
            std::string key, original; int last = 0;
            if (!field(row, key) || !field(row, original) || !(row >> last) || key.empty() || last < 0 || last > static_cast<int>(launch_sets::most)) return {};
            auto& sets = result.game_sets[std::move(key)];
            sets.original = text_encoding::wide(original); sets.last = last;
        } else if (kind == "launch-set") {
            std::string key, name, options, program;
            if (!field(row, key) || !field(row, name) || !field(row, options) || !field(row, program) || key.empty() || name.empty()) return {};
            launch_sets::Set set{text_encoding::wide(name), text_encoding::wide(options), text_encoding::wide(program)};
            auto& sets = result.game_sets[std::move(key)].sets;
            if (set.name.empty() || (!options.empty() && set.options.empty()) || (!program.empty() && set.program.empty()) || sets.size() >= launch_sets::most) return {};
            sets.push_back(std::move(set));
        } else if (kind == "launch-scripts") {
            std::string key, before, started, exited;
            if (!field(row, key) || !field(row, before) || !field(row, started) || !field(row, exited) || key.empty()) return {};
            LibraryState::LaunchScripts scripts{text_encoding::wide(before), text_encoding::wide(started), text_encoding::wide(exited)};
            if ((!before.empty() && scripts.before.empty()) || (!started.empty() && scripts.started.empty()) ||
                (!exited.empty() && scripts.exited.empty()) || scripts.empty()) return {};
            result.launch_scripts[std::move(key)] = std::move(scripts);
        } else if (kind == "gpu-profile") {
            std::string key; LibraryState::GpuProfile profile;
            if (!field(row, key) || !field(row, profile.during) || !field(row, profile.after) || key.empty() || profile.during.empty()) return {};
            result.gpu_profiles[std::move(key)] = std::move(profile);
        } else if (kind == "game-power") {
            std::string key; LibraryState::GamePower power;
            if (!field(row, key) || !field(row, power.mode) || !(row >> power.watts) || key.empty() || power.empty() || power.watts > 500) return {};
            auto& target = result.game_power[key];
            target.mode = std::move(power.mode); target.watts = power.watts;
        } else if (kind == "game-fan") {
            std::string key;
            cooling::Choice fan;
            if (!field(row, key) || !field(row, fan.provider) || !field(row, fan.during) || !field(row, fan.after) ||
                key.empty() || fan.during.empty() || (fan.provider != "fancontrol" && fan.provider != "hhd")) return {};
            result.game_power[key].fan = std::move(fan);
        } else if (kind == "mod-folder") {
            std::string key, folder;
            if (!field(row, key) || !field(row, folder) || key.empty() || folder.empty()) return {};
            auto wide = text_encoding::wide(folder);
            if (wide.empty()) return {};
            result.mod_folders[std::move(key)] = std::move(wide);
        } else if (kind == "nfc-tag") {
            std::string uid, key;
            if (!field(row, uid) || !field(row, key) || !nfc::validUid(uid) || key.empty()) return {};
            result.nfc_tags[std::move(uid)] = std::move(key);
        } else if (kind == "recent-hidden") {
            std::string key; uint64_t time = 0;
            if (!(field(row, key) && row >> time && !key.empty())) return {};
            result.recent_hidden[std::move(key)] = time;
        } else if (kind == "display-platform") {
            std::string key, platform;
            if (!field(row, key) || !field(row, platform) || key.empty() || platform.empty()) return {};
            auto wide = text_encoding::wide(platform);
            if (wide.empty()) return {};
            result.display_platform[std::move(key)] = std::move(wide);
        } else if (kind == "seen" || kind == "played" || kind == "playtime-ms") {
            std::string key; uint64_t time = 0;
            if (!(field(row, key) && row >> time && !key.empty())) return {};
            (kind == "seen" ? result.first_seen : kind == "played" ? result.last_played : result.playtime_ms).emplace(std::move(key), time);
        } else return {};
        return endOfRow(row);
}
enum class Read { ok, missing, unreadable, malformed };
Read readState(const std::filesystem::path& file, bool lenient, LibraryState& result, size_t& skipped) {
    std::error_code error;
    if (!std::filesystem::exists(file, error)) return error ? Read::unreadable : Read::missing;
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() < 0) return Read::unreadable;
    if (input.tellg() > static_cast<std::streamoff>(max_library_state_bytes)) return Read::malformed;
    input.seekg(0); input.imbue(std::locale::classic());
    std::string line;
    if (!std::getline(input, line)) return Read::malformed;
    std::istringstream first(line); first.imbue(std::locale::classic());
    std::string header; int version = 0;
    // A newer version may add rows: salvage keeps the ones this build understands.
    if (!(first >> header >> version) || header != "launchme-library" || version < 1 || (version != 1 && !lenient) || !endOfRow(first)) return Read::malformed;
    while (std::getline(input, line)) {
        // Salvage: a bad row is skipped (one that failed only at its end may still have applied).
        if (parseRow(line, result)) continue;
        if (!lenient) return Read::malformed;
        ++skipped;
    }
    if (input.bad() || !input.eof()) return lenient ? Read::ok : Read::malformed;
    return Read::ok;
}
}
std::optional<LibraryState> loadLibraryState(const std::filesystem::path& file) {
    LibraryState result; size_t skipped = 0;
    const auto read = readState(file, false, result, skipped);
    if (read == Read::missing) return LibraryState{};
    if (read != Read::ok) return {};
    return result;
}
std::optional<SalvagedLibraryState> salvageLibraryState(const std::filesystem::path& file) {
    SalvagedLibraryState salvaged;
    const auto read = readState(file, true, salvaged.state, salvaged.skipped_rows);
    if (read == Read::unreadable) return {};
    if (read == Read::malformed) salvaged.skipped_rows = std::max<size_t>(salvaged.skipped_rows, 1);
    return salvaged;
}
bool saveLibraryState(const LibraryState& state, const std::filesystem::path& file) {
    std::ostringstream output; output.imbue(std::locale::classic()); output.precision(9);
    output << "launchme-library 1\n";
    if (state.bookmark) {
        const auto& b = *state.bookmark;
        const auto platform = text_encoding::utf8(b.platform);
        if (static_cast<int>(b.place) < 0 || static_cast<int>(b.place) > 2 || !std::isfinite(b.scroll) || b.scroll < 0 ||
            !validField(b.category) || !validField(b.selection) || !validField(b.source) || !validField(platform) ||
            (!b.platform.empty() && platform.empty()) || !validField(b.gog_account) || !validField(b.epic_account)) return false;
        output << "bookmark " << b.account << ' ' << static_cast<int>(b.place) << ' ' << std::quoted(encoded(b.category)) << ' '
            << std::quoted(encoded(b.selection)) << ' ' << std::quoted(encoded(b.source)) << ' ' << std::quoted(encoded(platform)) << ' ' << b.scroll << ' ' << std::quoted(encoded(b.gog_account)) << ' ' << std::quoted(encoded(b.epic_account)) << '\n';
    }
    const auto bounded = [&] { return output.good() && output.tellp() <= static_cast<std::streamoff>(max_library_state_bytes); };
    for (const auto& [scope, options] : state.options) {
        if (!validField(scope) || static_cast<int>(options.order) < 0 || static_cast<int>(options.order) >= library_view::order_count ||
            static_cast<int>(options.view) < 0 || static_cast<int>(options.view) >= library_view::persisted_view_count ||
            library_view::viewFromPersisted(static_cast<int>(options.view)) != options.view ||
            options.overview_columns < 2 || options.overview_columns > 5 || options.filters >= (1u << library_view::filter_count) ||
            (options.grid_columns != 0 && (options.grid_columns < 2 || options.grid_columns > 10)) ||
            static_cast<int>(options.grid_art) > 2 || static_cast<int>(options.cinematic_scroll) > 2) return false;
        output << "view-options " << std::quoted(encoded(scope)) << ' ';
        writeViewOptions(output, options);
        output << '\n';
        if (!bounded()) return false;
    }
    for (const auto* history : {&state.first_seen, &state.last_played, &state.playtime_ms}) for (const auto& [key, time] : *history) {
        if (key.empty() || !validField(key)) return false;
        output << (history == &state.first_seen ? "seen " : history == &state.last_played ? "played " : "playtime-ms ") << std::quoted(encoded(key)) << ' ' << time << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [scope, name] : state.collections.names) {
        const auto text = text_encoding::utf8(name);
        if (scope.empty() || !validField(scope) || name.empty() || name.size() > 200 || text.empty() || !validField(text)) return false;
        output << "collection-name " << std::quoted(encoded(scope)) << ' ' << std::quoted(encoded(text)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [scope, members] : state.collections.members) for (const auto& [key, value] : members) {
        if (scope.empty() || key.empty() || !validField(scope) || !validField(key)) return false;
        output << "collection-member " << std::quoted(encoded(scope)) << ' ' << std::quoted(encoded(key)) << ' ' << value << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [id, rules] : state.collections.rules) {
        if (!id.starts_with("local:") || !validField(id) || !validField(rules) || !smart_filter::decode(rules)) return false;
        output << "collection-rules " << std::quoted(encoded(id)) << ' ' << std::quoted(encoded(rules)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& scope : state.collections.creates) {
        if (!validField(scope) || scope.find(":user-collections.uc-launchme-") == scope.npos) return false;
        output << "collection-create " << std::quoted(encoded(scope)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [group, key] : state.preferred_versions) {
        if (group.empty() || key.empty() || !validField(group) || !validField(key)) return false;
        output << "preferred-version " << std::quoted(encoded(group)) << ' ' << std::quoted(encoded(key)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, other] : state.merged_games) {
        if (key.empty() || other.empty() || key == other || !validField(key) || !validField(other)) return false;
        output << "merged-game " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(other)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& key : state.hidden) {
        if (key.empty() || !validField(key)) return false;
        output << "hidden " << std::quoted(encoded(key)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& key : state.dismissed_mod_tips) {
        if (key.empty() || !validField(key)) return false;
        output << "mod-tip " << std::quoted(encoded(key)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, name] : state.excluded_games) {
        const auto text = text_encoding::utf8(name);
        if (!exclusionKey(key) || !validField(key) || name.size() > 200 || !validField(text) || (!name.empty() && text.empty())) return false;
        output << "excluded-game " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(text)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, emulator] : state.game_emulators) {
        const auto program = text_encoding::utf8(emulator.program);
        if (key.empty() || !validField(key) || emulator.id.empty() == program.empty() || !validField(emulator.id) || !validField(program)) return false;
        output << "game-emulator " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(emulator.id)) << ' ' << std::quoted(encoded(program)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, options] : state.launch_arguments) {
        const auto text = text_encoding::utf8(options);
        if (key.empty() || !validField(key) || text.empty() || !validField(text)) return false;
        output << "launch-arguments " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(text)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, program] : state.launch_programs) {
        const auto text = text_encoding::utf8(program);
        if (key.empty() || !validField(key) || text.empty() || !validField(text)) return false;
        output << "launch-program " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(text)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, sets] : state.game_sets) {
        const auto original = text_encoding::utf8(sets.original);
        if (key.empty() || !validField(key) || !validField(original) || sets.sets.empty() || sets.sets.size() > launch_sets::most || sets.last < 0 ||
            sets.last > static_cast<int>(sets.sets.size())) return false;
        output << "launch-sets " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(original)) << ' ' << sets.last << '\n';
        for (const auto& set : sets.sets) {
            const auto name = text_encoding::utf8(set.name), options = text_encoding::utf8(set.options), program = text_encoding::utf8(set.program);
            if (name.empty() || !validField(name) || !validField(options) || !validField(program) || (!set.options.empty() && options.empty()) ||
                (!set.program.empty() && program.empty())) return false;
            output << "launch-set " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(name)) << ' ' << std::quoted(encoded(options)) << ' '
                   << std::quoted(encoded(program)) << '\n';
        }
        if (!bounded()) return false;
    }
    for (const auto& [key, bits] : state.launch_flags) {
        if (key.empty() || !validField(key) || !bits || (bits & ~launch_flag::all)) return false;
        output << "launch-flags " << std::quoted(encoded(key)) << ' ' << bits << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, scripts] : state.launch_scripts) {
        const auto before = text_encoding::utf8(scripts.before), started = text_encoding::utf8(scripts.started), exited = text_encoding::utf8(scripts.exited);
        if (key.empty() || !validField(key) || scripts.empty() || !validField(before) || !validField(started) || !validField(exited) ||
            (!scripts.before.empty() && before.empty()) || (!scripts.started.empty() && started.empty()) || (!scripts.exited.empty() && exited.empty())) return false;
        output << "launch-scripts " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(before)) << ' ' << std::quoted(encoded(started)) << ' '
               << std::quoted(encoded(exited)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, profile] : state.gpu_profiles) {
        if (key.empty() || !validField(key) || profile.during.empty() || !validField(profile.during) || !validField(profile.after)) return false;
        output << "gpu-profile " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(profile.during)) << ' ' << std::quoted(encoded(profile.after)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, power] : state.game_power) {
        if (key.empty() || !validField(key) || !validField(power.mode) || power.empty()) return false;
        if (!power.fan.during.empty()) {
            const auto& fan = power.fan;
            if (!validField(fan.during) || !validField(fan.after) || (fan.provider != "fancontrol" && fan.provider != "hhd")) return false;
            output << "game-fan " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(fan.provider)) << ' '
                   << std::quoted(encoded(fan.during)) << ' ' << std::quoted(encoded(fan.after)) << '\n';
        }
        if (!power.mode.empty() || power.watts >= 0) output << "game-power " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(power.mode)) << ' ' << power.watts << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, folder] : state.mod_folders) {
        const auto text = text_encoding::utf8(folder);
        if (key.empty() || !validField(key) || text.empty() || !validField(text)) return false;
        output << "mod-folder " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(text)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [uid, key] : state.nfc_tags) {
        if (!nfc::validUid(uid) || key.empty() || !validField(uid) || !validField(key)) return false;
        output << "nfc-tag " << std::quoted(encoded(uid)) << ' ' << std::quoted(encoded(key)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, time] : state.recent_hidden) {
        if (key.empty() || !validField(key)) return false;
        output << "recent-hidden " << std::quoted(encoded(key)) << ' ' << time << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, platform] : state.display_platform) {
        const auto text = text_encoding::utf8(platform);
        if (key.empty() || !validField(key) || text.empty() || !validField(text)) return false;
        output << "display-platform " << std::quoted(encoded(key)) << ' ' << std::quoted(encoded(text)) << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, hidden] : state.steam_hidden_pending) {
        if (!validField(key) || !key.starts_with("steam-user:") || key.find("/steam:") == key.npos) return false;
        output << "steam-hidden-pending " << std::quoted(encoded(key)) << ' ' << hidden << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, priv] : state.steam_private_pending) {
        if (!validField(key) || !key.starts_with("steam-user:") || key.find("/steam:") == key.npos) return false;
        output << "steam-private-pending " << std::quoted(encoded(key)) << ' ' << priv << '\n';
        if (!bounded()) return false;
    }
    for (const auto& [key, value] : state.steam_unsynced) {
        if (key.empty() || !validField(key)) return false;
        output << "steam-unsynced " << std::quoted(encoded(key)) << ' ' << value << '\n';
        if (!bounded()) return false;
    }
    return bounded() && atomic_file::writeDurable(file, std::move(output).str());
}

LibraryStateWriter::LibraryStateWriter(std::filesystem::path file) : file_(std::move(file)), worker_([this] {
    for (;;) {
        std::optional<LibraryState> state;
        {
            std::unique_lock lock(mutex_);
            busy_ = false;
            idle_.notify_all();
            wake_.wait(lock, [&] { return stopping_ || pending_.has_value(); });
            if (!pending_) return;
            state = std::move(pending_); pending_.reset();
            busy_ = true;
        }
        try { result_.store(saveLibraryState(*state, file_) ? 1 : -1); }
        catch (...) { result_.store(-1); } // Preserve the previous file and report the failure to UI.
    }
}) {}
bool LibraryStateWriter::flush(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    return idle_.wait_for(lock, timeout, [&] { return !busy_ && !pending_.has_value(); });
}
LibraryStateWriter::~LibraryStateWriter() {
    { std::lock_guard lock(mutex_); stopping_ = true; }
    wake_.notify_one();
    if (worker_.joinable()) worker_.join();
}
void LibraryStateWriter::save(const LibraryState& state) {
    { std::lock_guard lock(mutex_); pending_ = state; }
    wake_.notify_one();
}
std::optional<bool> LibraryStateWriter::takeResult() {
    const int value = result_.exchange(0);
    return value ? std::optional<bool>(value > 0) : std::nullopt;
}
