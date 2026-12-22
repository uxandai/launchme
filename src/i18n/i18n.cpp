#include "i18n.hpp"
#include "wording.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifdef _WIN32
#include <Windows.h>
#endif
#else
#include <cstdlib>
#include <string_view>
#endif
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

#include <atomic>
#include <unordered_map>

namespace i18n {
namespace {
std::atomic<Language> current{Language::pl};

using Table = std::unordered_map<std::wstring_view, const wchar_t*>;
Table build(std::span<const Entry> entries) {
    Table result;
    result.reserve(entries.size());
    for (const auto& entry : entries) result.emplace(entry.polish, entry.english);
    return result;
}
const Table& table(Language language) {
    static const Table english = build(englishEntries()), portuguese = build(portugueseEntries()),
                       spanish = build(spanishEntries()), german = build(germanEntries()), french = build(frenchEntries());
    switch (language) {
    case Language::pt_br: return portuguese;
    case Language::es: return spanish;
    case Language::de: return german;
    case Language::fr: return french;
    default: return english;
    }
}
// The language's text, then English's, then nothing.
const wchar_t* lookup(std::wstring_view polish, Language language) {
    if (language != Language::en) {
        const auto& own = table(language);
        if (const auto found = own.find(polish); found != own.end()) return found->second;
    }
    const auto& english = table(Language::en);
    const auto found = english.find(polish);
    return found == english.end() ? nullptr : found->second;
}
// The key as this system says it (wording.hpp).
const wchar_t* worded(std::wstring_view polish) {
#ifdef _WIN32
    (void)polish;
    return nullptr;
#else
    static const auto words = [] {
        Table result;
        for (const auto& entry : wordings)
#ifdef __APPLE__
            if (entry.on_mac) result.emplace(entry.polish, entry.on_mac);
#else
            if (entry.on_linux) result.emplace(entry.polish, entry.on_linux);
#endif
        return result;
    }();
    const auto found = words.find(polish);
    return found == words.end() ? nullptr : found->second;
#endif
}
#ifndef _WIN32
Language languageOf(std::string_view code) {
    if (code.starts_with("pl")) return Language::pl;
    if (code.starts_with("pt")) return Language::pt_br;
    if (code.starts_with("es")) return Language::es;
    if (code.starts_with("de")) return Language::de;
    if (code.starts_with("fr")) return Language::fr;
    return Language::en;
}
#endif
} // namespace

Language systemLanguage() {
#ifdef _WIN32
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_POLISH: return Language::pl;
    case LANG_PORTUGUESE: return Language::pt_br;
    case LANG_SPANISH: return Language::es;
    case LANG_GERMAN: return Language::de;
    case LANG_FRENCH: return Language::fr;
    default: return Language::en;
    }
#else
#ifdef __APPLE__
    // An app opened from Finder has no LANG; the first language of System Settings answers.
    if (const char* chosen = std::getenv("LANGUAGE"); !chosen || !*chosen) {
        Language result = Language::en;
        bool known = false;
        if (CFArrayRef preferred = CFLocaleCopyPreferredLanguages()) {
            char code[32]{};
            if (CFArrayGetCount(preferred) > 0 &&
                CFStringGetCString(static_cast<CFStringRef>(CFArrayGetValueAtIndex(preferred, 0)), code, sizeof(code), kCFStringEncodingUTF8)) {
                result = languageOf(code); known = true;
            }
            CFRelease(preferred);
        }
        if (known) return result;
    }
#endif
    // The first of LANGUAGE (a colon list), LC_ALL, LC_MESSAGES and LANG that is set (gettext's order).
    for (const char* name : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(name);
        if (!value || !*value) continue;
        return languageOf(value);
    }
    return Language::en;
#endif
}

void setLanguage(Language language) { current.store(language, std::memory_order_relaxed); }
Language language() { return current.load(std::memory_order_relaxed); }
const wchar_t* localeName() {
    switch (language()) {
    case Language::en: return L"en-US";
    case Language::pt_br: return L"pt-BR";
    case Language::es: return L"es-ES";
    case Language::de: return L"de-DE";
    case Language::fr: return L"fr-FR";
    default: return L"pl-PL";
    }
}
const wchar_t* steamLanguage() {
    switch (language()) {
    case Language::en: return L"english";
    case Language::pt_br: return L"brazilian";
    case Language::es: return L"spanish";
    case Language::de: return L"german";
    case Language::fr: return L"french";
    default: return L"polish";
    }
}

const wchar_t* translate(const wchar_t* polish, Language language) {
    if (!polish || language == Language::pl) return polish;
    const auto* found = lookup(polish, language);
    return found ? found : polish;
}

bool matches(std::wstring_view text, const wchar_t* polish) {
    if (text == polish) return true;
    for (const auto language : {Language::en, Language::pt_br, Language::es, Language::de, Language::fr})
        if (text == translate(polish, language)) return true;
    return false;
}
} // namespace i18n

const wchar_t* tr(const wchar_t* polish) {
    if (!polish) return polish;
    const auto* here = i18n::worded(polish);
    return i18n::translate(here ? here : polish, i18n::language());
}

std::wstring tr(std::wstring_view polish) {
    const auto language = i18n::language();
    if (const auto* here = i18n::worded(polish)) polish = here;
    if (language == i18n::Language::pl || polish.empty()) return std::wstring(polish);
    const auto* found = i18n::lookup(polish, language);
    return found ? std::wstring(found) : std::wstring(polish);
}
