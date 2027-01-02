#pragma once
#include <string>
#include <string_view>

namespace identification {
// Expand only whole, unambiguous series names. Keep the user's text for editing and ID checks.
inline std::wstring searchTitle(std::wstring_view input) {
    if (input.size() > 64) return std::wstring(input);
    std::wstring key;
    for (auto c : input) {
        if (c == L' ' || c == L'.' || c == L'-') continue;
        key += c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
    }
    std::wstring_view suffix(key);
    if (suffix.starts_with(L"gta")) suffix.remove_prefix(3);
    else if (suffix.starts_with(L"grandtheftauto")) suffix.remove_prefix(14);
    else return std::wstring(input);
    if (suffix.empty()) return L"Grand Theft Auto";
    if (suffix == L"2" || suffix == L"ii") return L"Grand Theft Auto 2";
    if (suffix == L"3" || suffix == L"iii") return L"Grand Theft Auto III";
    if (suffix == L"4" || suffix == L"iv") return L"Grand Theft Auto IV";
    if (suffix == L"5" || suffix == L"v") return L"Grand Theft Auto V";
    if (suffix == L"6" || suffix == L"vi") return L"Grand Theft Auto VI";
    if (suffix == L"sa" || suffix == L"sanandreas") return L"Grand Theft Auto: San Andreas";
    if (suffix == L"vc" || suffix == L"vicecity") return L"Grand Theft Auto: Vice City";
    return std::wstring(input);
}
}
