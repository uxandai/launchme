#pragma once
#include "i18n.hpp"
#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <iterator>
#include <string>

// Sizes as every page writes them: "812 KB", "9,4 MB", "120 MB", "3,4 GB", "812 GB", "1,25 TB" (a comma except in English).
namespace size_text {
inline std::wstring decimal(std::wstring text) {
    if (i18n::language() != i18n::Language::en) std::replace(text.begin(), text.end(), L'.', L',');
    return text;
}
inline std::wstring of(uint64_t bytes) {
    constexpr const wchar_t* units[]{L"B", L"KB", L"MB", L"GB", L"TB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1000 && unit < 4) { value /= 1024; ++unit; } // "1,0 GB" reads better than "1003 MB".
    const int places = unit == 4 ? 2 : (unit == 3 && value < 100) || (unit == 2 && value < 10) ? 1 : 0;
    wchar_t text[48]{};
    std::swprintf(text, std::size(text), L"%.*f %ls", places, value, units[unit]);
    return decimal(text);
}
}
