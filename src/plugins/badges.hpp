#pragma once
// What a plugin has for the player's games (SDK 3, docs/plugins/API.md "Badges"): a translation, a patch… It answers with a
// few words for each game; the game's page shows them, with a way to the plugin, and new ones are told once.
#include "json.hpp"
#include "../platform/text_encoding.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace plugins::badges {
inline constexpr size_t max_games = 5000, max_label = 40, max_tip = 120;

struct Badge {
    std::wstring label; // On the game's page: "Polskie tłumaczenie".
    std::wstring tip;   // The line that opens the plugin: "Dostępne tłumaczenie: polski"; empty: the label.
    bool installed = false; // The game has it: a badge without the line.
    bool operator==(const Badge&) const = default;
};
using Badges = std::map<std::string, Badge>; // By the game's key.
struct Known {
    Badges badges;
    std::set<std::string> told; // Games the player has heard of (or had them installed at the time).
    bool asked = false;         // Answered at least once: later news is told game by game.
};

// {"badges":[{"gameKey","label","tip","installed"}]}; nothing when the answer is not that.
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
        Badge badge{words(wire::text(one, "label"), max_label), words(wire::text(one, "tip"), max_tip), wire::field(one, "installed").flag};
        if (!key.empty() && key.size() <= 1000 && !badge.label.empty()) out.emplace(key, std::move(badge));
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
            badges.elements.push_back(std::move(item));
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
