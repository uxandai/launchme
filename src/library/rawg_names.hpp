#pragma once
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"
#include <algorithm>
#include <vector>

namespace rawg {
// Game details include these fields. Some search responses only contain the canonical name.
inline std::vector<std::wstring> alternateNames(const json::Value& game, std::wstring_view canonical) {
    std::vector<std::wstring> result;
    const auto add = [&](const json::Value* entry) {
        if (!entry || entry->type != json::Value::Type::string || entry->text.size() > 800) return;
        const auto value = text_encoding::wide(entry->text);
        const auto name = ascii_text::trim(std::wstring_view(value));
        if (name.empty() || name.size() > 200 || name.find_first_of(L"\r\n\t\0", 0, 4) != name.npos ||
            unicode_text::compareIgnoreCase(name, canonical) == 0) return;
        if (std::none_of(result.begin(), result.end(), [&](const auto& other) { return !unicode_text::compareIgnoreCase(name, other); }))
            result.emplace_back(name);
    };
    add(game.get("name_original"));
    if (const auto* list = game.get("alternative_names"); list && list->type == json::Value::Type::array)
        for (const auto& entry : list->elements) {
            add(&entry);
            if (result.size() >= 16) break;
        }
    return result;
}
}
