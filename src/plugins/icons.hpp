#pragma once
// The icons a plugin may name (SDK 4, docs/plugins/API.md "Icons"): on its badges, its lists and the rows of its pages.
// Each is the code point the launcher's icon set draws (src/ui/phosphor_icons.cpp).
#include <algorithm>
#include <iterator>
#include <string_view>

namespace plugins::icons {
struct Icon { std::string_view name; wchar_t code; };
inline constexpr Icon all[] = {
    {"bookmark", 0xE8A4}, {"check", 0xE930}, {"clock", 0xE823}, {"cross", 0xEA39}, {"download", 0xE896}, {"flag", 0xE7C1}, {"folder", 0xE8B7},
    {"game", 0xE7FC}, {"heart", 0xEB51}, {"list", 0xE8FD}, {"pause", 0xE103}, {"people", 0xE716}, {"play", 0xE102}, {"star", 0xE734}, {"star-full", 0xE735}, {"trash", 0xE74D},
};
// 0: no icon, or one this launchme does not know (a newer plugin's).
inline wchar_t find(std::string_view name) {
    const auto found = std::find_if(std::begin(all), std::end(all), [&](const Icon& icon) { return icon.name == name; });
    return found == std::end(all) ? wchar_t{0} : found->code;
}
}
