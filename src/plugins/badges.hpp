#pragma once
// What a plugin has for the player's games (SDK 3, docs/plugins/API.md "Badges"): a translation, a patch… It answers with a
// few words for each game; the game's page shows them, with a way to the plugin, and new ones are told once.
// With SDK 4 the same answer may carry lists of games, which the library shows as collections ("Collections").
#include "icons.hpp"
#include "json.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace plugins::badges {
inline constexpr size_t max_games = 5000, max_label = 40, max_tip = 120, max_collections = 12;

struct Badge {
    std::wstring label; // On the game's page: "Polskie tłumaczenie".
    std::wstring tip;   // The line that opens the plugin: "Dostępne tłumaczenie: polski"; empty: the label.
    bool installed = false; // The game has it: a badge without the line.
    std::string icon;       // SDK 4: one of icons.hpp; empty: none.
    bool operator==(const Badge&) const = default;
};
using Badges = std::map<std::string, Badge>; // By the game's key.
struct Collection {
    std::string id;                 // The plugin's own: letters, digits, '.', '_', '-'.
    std::wstring title;
    std::vector<std::string> games; // Keys, each once.
    std::string icon;               // One of icons.hpp; empty: a folder.
    bool operator==(const Collection&) const = default;
};
struct Known {
    Badges badges;
    std::vector<Collection> collections;
    std::set<std::string> told; // Games the player has heard of (or had them installed at the time).
    bool asked = false;         // Answered at least once: later news is told game by game.
};

inline std::string iconName(const json::Value& of) { auto name = wire::text(of, "icon"); return icons::find(name) ? name : std::string{}; }

// {"badges":[{"gameKey","label","tip","installed","icon"}]}; nothing when the answer is not that.
inline std::optional<Badges> parse(const json::Value& response) {
    const auto& list = wire::field(response, "badges");
    if (list.type != json::Value::Type::array) return std::nullopt;
    const auto words = [](std::string value, size_t most) { // One line.
        auto out = text_encoding::wideLenient(value).substr(0, most);
        for (auto& c : out) if (c < 32) c = L' ';
        return out;
    };
    Badges out;
    for (const auto& one : list.elements) {
        if (out.size() >= max_games) break;
        const auto key = wire::text(one, "gameKey");
        Badge badge{words(wire::text(one, "label"), max_label), words(wire::text(one, "tip"), max_tip), wire::field(one, "installed").flag, iconName(one)};
        if (!key.empty() && key.size() <= 1000 && !badge.label.empty()) out.emplace(key, std::move(badge));
    }
    return out;
}

// {"collections":[{"id","title","icon","games":["key",…]}]}: none when the answer has none.
inline std::vector<Collection> parseCollections(const json::Value& response) {
    std::vector<Collection> out;
    size_t games = 0;
    for (const auto& one : wire::field(response, "collections").elements) {
        if (out.size() >= max_collections) break;
        Collection list{wire::text(one, "id"), text_encoding::wideLenient(wire::text(one, "title")).substr(0, max_label), {}, iconName(one)};
        for (auto& c : list.title) if (c < 32) c = L' ';
        const bool named = !list.id.empty() && list.id.size() <= 64 && list.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos;
        if (!named || list.title.empty() || std::any_of(out.begin(), out.end(), [&](const auto& other) { return other.id == list.id; })) continue;
        std::set<std::string> seen;
        for (const auto& game : wire::field(one, "games").elements) {
            auto key = game.stringOr();
            if (games >= max_games) break;
            if (key.empty() || key.size() > 1000 || !seen.insert(key).second) continue;
            list.games.push_back(std::move(key)); ++games;
        }
        out.push_back(std::move(list));
    }
    return out;
}

// The file between the runs: a page shows its badge at once, and nothing is told twice.
inline std::string write(const std::map<std::string, Known>& plugins) {
    auto root = json::object();
    for (const auto& [id, known] : plugins) {
        auto one = json::object();
        auto& badges = one.properties["badges"] = json::array();
        for (const auto& [key, badge] : known.badges) {
            auto item = json::object();
            item.properties = {{"gameKey", json::string(key)}, {"label", json::string(text_encoding::utf8Lenient(badge.label))},
                               {"tip", json::string(text_encoding::utf8Lenient(badge.tip))}, {"installed", json::boolean(badge.installed)}};
            if (!badge.icon.empty()) item.properties["icon"] = json::string(badge.icon);
            badges.elements.push_back(std::move(item));
        }
        auto& collections = one.properties["collections"] = json::array();
        for (const auto& list : known.collections) {
            auto item = json::object();
            item.properties = {{"id", json::string(list.id)}, {"title", json::string(text_encoding::utf8Lenient(list.title))}};
            if (!list.icon.empty()) item.properties["icon"] = json::string(list.icon);
            auto& games = item.properties["games"] = json::array();
            for (const auto& key : list.games) games.elements.push_back(json::string(key));
            collections.elements.push_back(std::move(item));
        }
        auto& told = one.properties["told"] = json::array();
        for (const auto& key : known.told) told.elements.push_back(json::string(key));
        one.properties["asked"] = json::boolean(known.asked);
        root.properties[id] = std::move(one);
    }
    return json::serialize(root);
}
inline std::map<std::string, Known> read(std::string_view source) {
    std::map<std::string, Known> out;
    const auto root = json::parse(source, 8 * 1024 * 1024);
    if (!root) return out;
    for (const auto& [id, value] : root->properties) {
        Known known;
        if (auto badges = parse(value)) known.badges = std::move(*badges);
        known.collections = parseCollections(value);
        for (const auto& key : wire::field(value, "told").elements) if (known.told.size() < max_games) known.told.insert(key.stringOr());
        known.asked = wire::field(value, "asked").flag;
        out[id] = std::move(known);
    }
    return out;
}

// A new answer in place of the last: the games to tell about, in the badges' order.
inline std::vector<std::string> receive(Known& known, Badges badges) {
    std::vector<std::string> news;
    for (const auto& [key, badge] : badges)
        if (known.told.insert(key).second && !badge.installed) news.push_back(key);
    known.badges = std::move(badges);
    known.asked = true;
    return news;
}
} // namespace plugins::badges
