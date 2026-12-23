#pragma once
// The marks and colours of well-known apps (Aplikacje in the library): a tile of its own for an app without a
// cover. Pure data, found by the app's id in the catalogue (apps.hpp) or by the name the player gave it.
#include <cstdint>
#include <string>
#include <string_view>

namespace app_marks {
struct Mark {
    std::string_view id;
    std::wstring_view name;
    const char* path = nullptr;   // SVG path data, 24x24 (brand_paths.hpp); null: the program's own icon.
    uint32_t tone = 0;            // The tile, 0xRRGGBB.
    uint32_t ink = 0xffffff;      // The mark on it.
};
const Mark* find(std::string_view id);
const Mark* named(std::wstring_view name); // Letters and digits only, any case: "VLC Media Player" is VLC.
// The name as Simple Icons writes it in its addresses ("Yandex Music" → "yandexmusic"); empty when it has none.
std::string slug(std::wstring_view name);
// Four squares, the mark of an app nothing else is known of.
extern const char* const generic;
} // namespace app_marks
