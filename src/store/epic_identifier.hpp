#pragma once
#include <algorithm>
#include <cctype>
#include <string_view>

namespace epic {
inline bool identifier(std::string_view s) {
    return !s.empty() && s.size() <= 96 && s != "." && s != ".." && s.front() != '-' &&
        std::all_of(s.begin(), s.end(), [](unsigned char c) { return (c < 128 && std::isalnum(c)) || c == '-' || c == '_' || c == '.'; });
}
}
