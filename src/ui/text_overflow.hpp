#pragma once
// UI tests only (LAUNCHME_UI_OVERFLOW=<file>): every text that does not fit its place, once each, and the translations of
// a label that would not fit where its Polish text does. One sweep of the screens tells what is cut in every language.
#ifdef LAUNCHME_UI_TEST
#include "../i18n/i18n.hpp"
#include "../platform/text_encoding.hpp"
#include <dwrite.h>
#ifdef __APPLE__
#include <cxxabi.h>
#include <execinfo.h>
#endif
#include <wrl/client.h>

#include <cstdlib>
#include <fstream>
#include <set>
#include <string>

namespace text_overflow {
inline float allowance = 1; // labelLine makes a long text smaller, fadingLine moves it: they fit more than their width.
struct Allow {
    float before;
    explicit Allow(float more) : before(allowance) { allowance = more; }
    ~Allow() { allowance = before; }
};
// The function that draws it: the first one above the text primitives.
inline std::string drawer() {
    std::string found;
#ifdef __APPLE__
    void* frames[12]{};
    const int count = backtrace(frames, 12);
    char** names = backtrace_symbols(frames, count);
    for (int i = 2; names && i < count && found.empty(); ++i) {
        std::string name(names[i]);
        const auto start = name.find("_Z");
        if (start == name.npos) continue;
        name = name.substr(start, name.find(' ', start) - start);
        int status = 0;
        char* const plain = abi::__cxa_demangle(name.c_str(), nullptr, nullptr, &status);
        if (plain && !status) name = plain;
        std::free(plain);
        name = name.substr(0, name.find('('));
        for (const char* const primitive : {"text", "textLine", "labelLine", "fadingLine", "textGroup"}) if (name == std::string("Renderer::") + primitive) name.clear();
        if (name.find("text_overflow") == name.npos) found = name;
    }
    std::free(names);
#endif
    return found;
}
// `lines`: 0 for a single line, else as many as the place holds.
inline void check(IDWriteFactory* factory, const std::wstring& value, IDWriteTextFormat* format, float width, int lines = 0) {
    static const char* const file = std::getenv("LAUNCHME_UI_OVERFLOW");
    if (!file || value.size() < 2 || width <= 0 || !format) return;
    static std::set<std::wstring> told;
    if (!told.insert(value + L"|" + std::to_wstring(static_cast<int>(width)) + L"|" + std::to_wstring(static_cast<int>(format->GetFontSize() * 4))).second) return;
    using i18n::Language;
    float shown_share = 0; // How tight the text shown is: near 1, the place was made for it and would be for the others.
    for (const auto& [language, name] : {std::pair{Language::pl, "shown"}, {Language::en, "en"}, {Language::de, "de"}, {Language::es, "es"}, {Language::fr, "fr"}, {Language::pt_br, "pt"}}) {
        if (language != Language::pl && i18n::language() != Language::pl) break;
        const std::wstring shown = language == Language::pl ? value : i18n::translate(value.c_str(), language);
        if (language != Language::pl && shown == value) continue;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (FAILED(factory->CreateTextLayout(shown.c_str(), static_cast<UINT32>(shown.size()), format, lines ? width : 100000.0f, 100000.0f, layout.GetAddressOf()))) continue;
        layout->SetWordWrapping(lines ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TEXT_METRICS metrics{};
        if (FAILED(layout->GetMetrics(&metrics))) continue;
        const float share = lines ? static_cast<float>(metrics.lineCount) / static_cast<float>(lines) : metrics.width / width;
        if (language == Language::pl) shown_share = share;
        if (share <= (lines ? 1.0f : allowance + 0.004f)) continue;
        std::ofstream(file, std::ios::app) << name << '\t' << (lines ? "lines" : "width") << '\t' << static_cast<int>(share * 100) << '\t' << static_cast<int>(width) << '\t'
                                           << format->GetFontSize() << '\t' << static_cast<int>(shown_share * 100) << '\t' << text_encoding::utf8Lenient(shown) << '\t' << drawer() << '\n';
    }
}
}
#endif
