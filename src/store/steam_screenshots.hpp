#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The Steam store's screenshots of an app, from either of its two public services: appdetails (few
// questions a minute; past them it answers 429 or "null") and the store browse service. Pure parsing.
namespace steam_screenshots {
struct Shot { std::wstring thumbnail, full; }; // https addresses: 600×338 and 1920×1080.

std::wstring detailsUrl(uint32_t app);
std::wstring browseUrl(uint32_t app);
// The first `most` screenshots; an empty list when the app has none. Nullopt when the body is no answer
// about the app (a refusal, an error page, "success": false): not to be kept, to be asked again later.
std::optional<std::vector<Shot>> parseDetails(std::string_view body, uint32_t app, size_t most);
std::optional<std::vector<Shot>> parseBrowse(std::string_view body, uint32_t app, size_t most);
// Either of them (the kept file holds the body of the one that answered).
std::optional<std::vector<Shot>> parse(std::string_view body, uint32_t app, size_t most);
} // namespace steam_screenshots
