#pragma once
// Szukaj: titles against what was typed, over a whole library on every letter. Folded once (Titles), skipped by
// their letters alone when they cannot match, and compared with room for typing mistakes when nothing matches as
// typed ("wiedzmn", "asasins creed", "skyirm"). Pure: src/app/smart_search.cpp and the tests use it.
#include "search.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace title_finder {
// Which letters and digits a folded text has, a bit each; other alphabets share the upper bits.
inline uint64_t letters(std::wstring_view folded) {
    uint64_t bits = 0;
    for (const wchar_t c : folded) {
        if (c >= L'a' && c <= L'z') bits |= uint64_t{1} << (c - L'a');
        else if (c >= L'0' && c <= L'9') bits |= uint64_t{1} << (26 + c - L'0');
        else if (c != L' ') bits |= uint64_t{1} << (36 + static_cast<uint32_t>(c) % 28);
    }
    return bits;
}

struct Query {
    std::wstring text, compact;          // Folded; without spaces.
    std::vector<std::wstring> words;
    uint64_t bits = 0;
    bool empty() const { return text.empty(); }
};
inline Query query(std::wstring_view typed) {
    Query out;
    out.text = foldGameTitle(typed);
    out.bits = letters(out.text);
    for (size_t at = 0; at < out.text.size();) {
        const auto end = std::min(out.text.find(L' ', at), out.text.size());
        if (end > at) { out.words.push_back(out.text.substr(at, end - at)); out.compact += out.words.back(); }
        at = end + 1;
    }
    return out;
}

// titleMatch (4 best, 0 none) for a title whose letters are known.
inline int match(std::wstring_view title, uint64_t bits, const Query& query) {
    return query.bits & ~bits ? 0 : titleMatch(title, std::wstring_view(query.text));
}

// The folded titles of the list searched last, in one block of text. A title is recognised by its hash, so the list
// may change or be another one: only what differs is folded again.
class Titles {
public:
    struct Title { std::wstring_view text; uint64_t bits = 0; }; // The text stays valid until the next call.
    Title at(size_t index, std::wstring_view title) {
        const auto hash = std::hash<std::wstring_view>{}(title);
        if (index >= entries_.size()) entries_.resize(index + 1);
        auto& entry = entries_[index];
        if (!entry.known || entry.hash != hash) {
            if (unused_ > 65536 && unused_ > text_.size() / 2) { clear(); entries_.resize(index + 1); return at(index, title); }
            const auto folded = foldGameTitle(title);
            if (entry.known) unused_ += entry.length;
            entry = {hash, letters(folded), static_cast<uint32_t>(text_.size()), static_cast<uint32_t>(folded.size()), true};
            text_ += folded;
        }
        return {std::wstring_view(text_).substr(entry.start, entry.length), entry.bits};
    }
    void clear() { entries_ = {}; text_ = {}; unused_ = 0; }
    size_t size() const { return entries_.size(); }
private:
    struct Entry { size_t hash = 0; uint64_t bits = 0; uint32_t start = 0, length = 0; bool known = false; };
    std::vector<Entry> entries_;
    std::wstring text_;
    size_t unused_ = 0;
};

// The mistakes between a typed word and the beginning of `text` (all of it with `whole`): a letter missing, added,
// changed or swapped with the next is one. More than `most`: most + 1.
inline int distance(std::wstring_view typed, std::wstring_view text, int most, bool whole = false) {
    constexpr size_t longest = 40;
    if (typed.size() > longest) return most + 1;
    if (typed.size() > text.size() + static_cast<size_t>(most)) return most + 1;
    if (whole && text.size() > typed.size() + static_cast<size_t>(most)) return most + 1;
    text = text.substr(0, std::min(text.size(), typed.size() + static_cast<size_t>(most)));
    std::array<int, longest + 8> older{}, last{}, row{};
    for (size_t j = 0; j <= text.size(); ++j) last[j] = static_cast<int>(j);
    for (size_t i = 1; i <= typed.size(); ++i) {
        row[0] = static_cast<int>(i);
        int least = row[0];
        for (size_t j = 1; j <= text.size(); ++j) {
            const bool same = typed[i - 1] == text[j - 1];
            row[j] = std::min({last[j] + 1, row[j - 1] + 1, last[j - 1] + (same ? 0 : 1)});
            if (i > 1 && j > 1 && typed[i - 1] == text[j - 2] && typed[i - 2] == text[j - 1]) row[j] = std::min(row[j], older[j - 2] + 1);
            least = std::min(least, row[j]);
        }
        if (least > most) return most + 1;
        older = last; last = row;
    }
    if (whole) return std::min(last[text.size()], most + 1);
    return std::min(*std::min_element(last.begin(), last.begin() + static_cast<std::ptrdiff_t>(text.size()) + 1), most + 1);
}

inline bool digits(std::wstring_view word) { return std::any_of(word.begin(), word.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }); }
// Mistakes a word of that length may have: a short one has too many neighbours.
inline int allowed(size_t length) { return length < 4 ? 0 : length < 9 ? 1 : 2; }

// How near a title is to a query typed with mistakes, 1 the nearest; 0: too many, or none (match() finds those).
// One mistake is always nearer than two; then whole words (1), the beginning of a word (2), words typed together or
// apart (3). Numbers must be right: "fifa 22" is not FIFA 23.
inline constexpr int kinds = 3;
inline int nearness(int mistakes, int kind) { return (mistakes - 1) * kinds + kind; }
inline int mistakesIn(int closeness) { return closeness ? (closeness - 1) / kinds + 1 : 0; }
inline int similar(std::wstring_view title, uint64_t bits, const Query& query, int most = 2) {
    if (query.compact.size() < 4 || title.empty() || most < 1) return 0;
    // Each mistake brings at most one letter that the title does not have.
    if (std::popcount(query.bits & ~bits) > most) return 0;
    std::array<std::wstring_view, 24> words;
    size_t count = 0;
    for (size_t at = 0; at < title.size() && count < words.size();) {
        const auto end = std::min(title.find(L' ', at), title.size());
        if (end > at) words[count++] = title.substr(at, end - at);
        at = end + 1;
    }
    // Word by word, in any order.
    int total = 0;
    bool begun = false; // Only the beginning of a word is alike.
    for (size_t i = 0; i < query.words.size() && total <= most; ++i) {
        const std::wstring_view word = query.words[i];
        const bool last = i + 1 == query.words.size();
        const int may = digits(word) ? 0 : std::min(allowed(word.size()), most - total);
        int best = most + 1;
        bool part = false;
        for (size_t w = 0; w < count && best; ++w) {
            if (words[w] == word || (!digits(word) && words[w].starts_with(word)) || (last && words[w].starts_with(word))) { best = 0; break; }
            if (!may || digits(words[w])) continue;
            // A short word keeps its first letter, or has the first two swapped: else "bark" finds Dark Souls.
            if (word.size() < 6 && words[w][0] != word[0] && !(words[w].size() > 1 && words[w][0] == word[1] && words[w][1] == word[0])) continue;
            // The word being typed may be unfinished; the ones before it are whole.
            const int whole = distance(word, words[w], may, true);
            const int found = last && whole > may ? distance(word, words[w], may) : whole;
            if (found <= may && (found < best || (found == best && part && whole <= may))) { best = found; part = whole > may; }
        }
        total += best;
        begun = begun || part;
    }
    if (total >= 1 && total <= most) return nearness(total, begun ? 2 : 1);
    // Typed together or apart: "eldenrng", "dak souls", "asasins creed".
    if (digits(query.compact) || query.compact.size() < 6) return 0;
    const int may = std::min(allowed(query.compact.size()), most);
    int best = most + 1;
    for (size_t w = 0; w < count; ++w) {
        if (words[w][0] != query.compact[0]) continue;
        std::wstring rest;
        for (size_t next = w; next < count && rest.size() < query.compact.size() + 2; ++next) rest += words[next];
        // The whole words up to where the typed text ends: the middle of a later word is another title.
        const int found = distance(query.compact, rest, may);
        if (found <= may) best = std::min(best, found);
    }
    return best >= 1 && best <= most ? nearness(best, 3) : 0;
}
}
