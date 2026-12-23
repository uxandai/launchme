#pragma once
#include "emulator_mods.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>
#include <charconv>
#include <optional>
#include <set>

namespace emulator_mods::detail {
namespace fs = std::filesystem;
using ascii_text::trim;
using text_encoding::wideLenient;
using text_encoding::utf8Lenient;
inline constexpr size_t limit = 8 * 1024 * 1024;
inline constexpr std::string_view bom = "\xef\xbb\xbf";
inline std::string_view withoutBom(std::string_view text) {
    return text.starts_with(bom) ? text.substr(3) : text;
}
inline std::string newline(std::string_view text) { return text.find("\r\n") == text.npos ? "\n" : "\r\n"; }
inline std::vector<std::string_view> lines(std::string_view text) {
    std::vector<std::string_view> result;
    for (text = withoutBom(text); !text.empty();) {
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        if (line.ends_with('\r')) line.remove_suffix(1);
        result.push_back(line);
        if (end == text.npos) break;
        text.remove_prefix(end + 1);
    }
    return result;
}
inline std::optional<uint64_t> number(std::string_view text, int base = 10) {
    text = trim(text);
    uint64_t value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) return {};
    return value;
}
void readSwitch(Profile& profile, const fs::path& base, const std::string& text);
std::optional<std::string> changeSwitch(const Profile& profile, const Option& option, const std::string& text);
void readCemu(Profile& profile, const fs::path& base, const fs::path& rom, const std::string& text);
std::optional<std::string> changeCemu(const Profile& profile, const Option& option, const std::string& text);
// emulator_patches.cpp: where the choice is kept, the list with it, and the changed file.
bool patchFormat(Format format);
void placePatches(Profile& profile, const fs::path& base, const emulator_saves::GameQuery& game, const fs::path& lists);
void readPatches(Profile& profile, const fs::path& base, const std::string& text);
void allowCheats(const Profile& profile); // PPSSPP runs none until its own "Enable cheats" is on.
std::optional<std::string> changePatches(const Profile& profile, const Option& option, const std::string& text);
}
