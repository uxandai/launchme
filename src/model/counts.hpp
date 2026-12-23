#pragma once

#include "../i18n/i18n.hpp"
#include <cstddef>
#include <string>

// Numbers with their words: "1 gra", "3 gry", "12 gier", "22 gry". The other languages have one form for the last two.
namespace counts {
// Which of the three Polish forms: 0 one, 1 a few, 2 many.
constexpr int form(size_t n) { return n == 1 ? 0 : n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 12 || n % 100 > 14) ? 1 : 2; }
inline std::wstring of(size_t n, const wchar_t* one, const wchar_t* few, const wchar_t* many) {
    const wchar_t* const words[] = {one, few, many};
    return std::to_wstring(n) + L" " + tr(words[form(n)]);
}
inline std::wstring games(size_t n) { return of(n, trKey(L"gra"), trKey(L"gry"), trKey(L"gier")); }
inline std::wstring achievements(size_t n) { return of(n, trKey(L"osiągnięcie"), trKey(L"osiągnięcia"), trKey(L"osiągnięć")); }
inline std::wstring tracks(size_t n) { return of(n, trKey(L"utwór"), trKey(L"utwory"), trKey(L"utworów")); }
inline std::wstring files(size_t n) { return of(n, trKey(L"plik"), trKey(L"pliki"), trKey(L"plików")); }
inline std::wstring folders(size_t n) { return of(n, trKey(L"folder"), trKey(L"foldery"), trKey(L"folderów")); }
inline std::wstring emulators(size_t n) { return of(n, trKey(L"emulator"), trKey(L"emulatory"), trKey(L"emulatorów")); }
inline std::wstring backups(size_t n) { return of(n, trKey(L"kopia"), trKey(L"kopie"), trKey(L"kopii")); }
inline std::wstring ports(size_t n) { return of(n, trKey(L"port"), trKey(L"porty"), trKey(L"portów")); }
inline std::wstring fresh(size_t n) { return of(n, trKey(L"nowe"), trKey(L"nowe"), trKey(L"nowych")); } // Notifications.
} // namespace counts
