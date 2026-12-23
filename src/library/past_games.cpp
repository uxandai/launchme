#include "past_games.hpp"
#include "../net/json.hpp"
#include "../platform/text_encoding.hpp"
#include "game_index.hpp"

#include <algorithm>
#include <array>

namespace past_games {
namespace {
constexpr size_t max_file = 8 * 1024 * 1024;
constexpr std::array sources{GameSource::steam, GameSource::gog, GameSource::battlenet, GameSource::ea, GameSource::ubisoft, GameSource::epic, GameSource::custom,
                             GameSource::xbox, GameSource::drmfree, GameSource::multimc, GameSource::amazon, GameSource::itch, GameSource::gacha};
constexpr std::pair<GameKind, const char*> kinds[]{{GameKind::steam, "steam"}, {GameKind::nonsteam, "shortcut"}, {GameKind::store, "store"}};

json::Value text(std::string value) { json::Value v; v.type = json::Value::Type::string; v.text = std::move(value); return v; }
std::string field(const json::Value& object, std::string_view key) { const auto* found = object.get(key); return found && found->type == json::Value::Type::string ? found->text : std::string{}; }
// Written as text: a shortcut's 64-bit ID does not fit a JSON number.
uint64_t number(const json::Value& object, std::string_view key) {
    const auto value = field(object, key);
    if (value.empty() || value.size() > 20 || value.find_first_not_of("0123456789") != value.npos) return 0;
    try { return std::stoull(value); } catch (...) { return 0; }
}
}

std::wstring foldName(std::wstring_view name) { return game_index::fold(name); }

Game game(const Record& record) {
    Game game;
    game.name = record.name; game.platform = record.platform;
    game.kind = record.kind; game.source = record.source; game.source_id = record.source_id;
    game.app_id = record.app_id; game.shortcut_id = record.shortcut_id;
    game.last_played = record.last_played; game.store_playtime_minutes = record.minutes;
    game.installed = false; game.past = true;
    return game;
}

std::optional<Record> record(const Game& source, uint32_t minutes) {
    if (!isGame(source) || source.kind == GameKind::catalog || appEntry(source) || launcherTile(source) || source.name.empty() || (!source.last_played && !minutes)) return {};
    Record record{source.name.substr(0, 200), source.platform.substr(0, 100), source.kind, source.source, source.source_id, source.app_id, source.shortcut_id, source.last_played, minutes};
    const auto key = gameKey(source);
    if (key.empty() || gameKey(game(record)) != key) return {};
    return record;
}

std::vector<Game> gone(const Records& records, const std::set<std::string>& present, const std::set<std::wstring>& names) {
    std::vector<Game> result;
    for (const auto& [key, record] : records)
        if (!present.contains(key) && !names.contains(foldName(record.name))) result.push_back(game(record));
    std::stable_sort(result.begin(), result.end(), [](const Game& a, const Game& b) { return a.last_played > b.last_played; });
    return result;
}

std::string format(const Records& records) {
    json::Value root; root.type = json::Value::Type::object;
    json::Value games; games.type = json::Value::Type::object;
    for (const auto& [key, record] : records) {
        json::Value item; item.type = json::Value::Type::object;
        item.properties["name"] = text(text_encoding::utf8(record.name));
        if (!record.platform.empty()) item.properties["platform"] = text(text_encoding::utf8(record.platform));
        for (const auto& [kind, name] : kinds) if (kind == record.kind) item.properties["kind"] = text(name);
        item.properties["source"] = text(sourceSlug(record.source));
        if (!record.source_id.empty()) item.properties["id"] = text(record.source_id);
        if (record.app_id) item.properties["app"] = text(std::to_string(record.app_id));
        if (record.shortcut_id) item.properties["shortcut"] = text(std::to_string(record.shortcut_id));
        if (record.last_played) item.properties["played"] = text(std::to_string(record.last_played));
        if (record.minutes) item.properties["minutes"] = text(std::to_string(record.minutes));
        games.properties[key] = std::move(item);
    }
    root.properties["games"] = std::move(games);
    return json::serialize(root);
}

Records parse(std::string_view bytes) {
    Records result;
    const auto root = json::parse(bytes, max_file);
    const auto* games = root ? root->get("games") : nullptr;
    if (!games || games->type != json::Value::Type::object) return result;
    for (const auto& [key, item] : games->properties) {
        if (result.size() >= max_records) break;
        Record record;
        record.name = text_encoding::wideLenient(field(item, "name")).substr(0, 200);
        record.platform = text_encoding::wideLenient(field(item, "platform")).substr(0, 100);
        const auto kind = field(item, "kind"), source = field(item, "source");
        const auto known_kind = std::find_if(std::begin(kinds), std::end(kinds), [&](const auto& one) { return kind == one.second; });
        const auto known_source = std::find_if(sources.begin(), sources.end(), [&](GameSource one) { return source == sourceSlug(one); });
        if (record.name.empty() || known_kind == std::end(kinds) || known_source == sources.end()) continue;
        record.kind = known_kind->first; record.source = *known_source;
        record.source_id = field(item, "id");
        record.app_id = static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, number(item, "app")));
        record.shortcut_id = number(item, "shortcut");
        record.last_played = number(item, "played");
        record.minutes = static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, number(item, "minutes")));
        if (gameKey(game(record)) == key) result.emplace(key, std::move(record));
    }
    return result;
}
}
