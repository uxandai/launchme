#pragma once
// A release's notes (changelog/<version>.md, the body of its GitHub release) as sections of items, for Co nowego.
// Also reads the plain text that versions up to 0.9.22 left for the next one: "• " bullets, bare headings.
#include <algorithm>
#include <cwctype>
#include <string>
#include <string_view>
#include <vector>

namespace release_notes {
struct Item {
    std::wstring text;
    size_t lead = 0; // Its first letters which name the change (bold in the source); 0: none.
};
struct Section {
    enum class Kind { other, added, changed, fixed } kind = Kind::other;
    std::wstring title; // As written; empty for words before any heading.
    std::vector<Item> items;
};
struct Notes {
    std::wstring name; // The release's own name: "# launchme 0.9.23 · Panorama".
    std::vector<Section> sections;
    bool empty() const { return sections.empty(); }
};

// Emphasis and code marks go; a link keeps its text. `lead`: the length of an opening **bold**.
inline Item plainItem(std::wstring_view line) {
    Item out;
    const bool bold = line.starts_with(L"**");
    for (size_t i = 0; i < line.size(); ++i) {
        if (bold && !out.lead && i >= 2 && line.substr(i).starts_with(L"**")) out.lead = out.text.size();
        if (line[i] == L'*' || line[i] == L'`') continue;
        if (line[i] == L'[') {
            const auto close = line.find(L"](", i);
            const auto paren = close == std::wstring_view::npos ? close : line.find(L')', close);
            if (paren != std::wstring_view::npos) { out.text += line.substr(i + 1, close - i - 1); i = paren; continue; }
        }
        out.text += line[i];
    }
    return out;
}

inline Section::Kind kindOf(std::wstring_view title) {
    using Kind = Section::Kind;
    if (title == L"New" || title == L"Added") return Kind::added;
    if (title == L"Changed" || title == L"Changes") return Kind::changed;
    return title == L"Fixed" || title == L"Fixes" ? Kind::fixed : Kind::other;
}

// The Install section and the package's SHA-256 line are left out.
inline Notes parse(std::wstring_view text) {
    std::vector<std::wstring_view> lines;
    for (size_t start = 0; start < text.size();) {
        const auto end = std::min(text.find(L'\n', start), text.size());
        auto line = text.substr(start, end - start);
        while (!line.empty() && std::iswspace(line.back())) line.remove_suffix(1);
        while (!line.empty() && std::iswspace(line.front())) line.remove_prefix(1);
        if (!line.empty()) lines.push_back(line);
        start = end + 1;
    }
    const auto bullet = [](std::wstring_view line) { return line.starts_with(L"- ") || line.starts_with(L"* ") || line.starts_with(L"\u2022 "); };
    Notes out;
    bool skipping = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        auto line = lines[i];
        const bool marked = line.starts_with(L'#');
        if (marked) line.remove_prefix(std::min(line.find_first_not_of(L"# "), line.size()));
        if (i == 0 && line.starts_with(L"launchme ")) {
            if (const auto dot = line.find(L" \u00B7 "); dot != std::wstring_view::npos) out.name = line.substr(dot + 3);
            continue;
        }
        if (marked || (!bullet(line) && line.size() < 32 && i + 1 < lines.size() && bullet(lines[i + 1]))) {
            skipping = line == L"Install";
            if (!skipping) out.sections.push_back({kindOf(line), std::wstring(line), {}});
            continue;
        }
        if (skipping || line.starts_with(L"SHA-256")) continue;
        if (bullet(line)) line.remove_prefix(2);
        if (out.sections.empty()) out.sections.emplace_back();
        out.sections.back().items.push_back(plainItem(line));
    }
    std::erase_if(out.sections, [](const Section& section) { return section.items.empty(); });
    return out;
}
} // namespace release_notes
