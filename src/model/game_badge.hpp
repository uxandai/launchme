#pragma once
// A few words about a game on its page: its mods, HDR, Aurelia, anti-cheat, ProtonDB's rating. What it says
// travels with it, so that its colour does not depend on the language of its words.
#include <string>
#include <utility>

struct GameBadge {
    enum class Mark {
        plain, hdr, aurelia,
        allowed, blocked,                                // Anti-cheat with Proton.
        platinum, gold, silver, bronze, borked,          // ProtonDB.
        verified, playable, unsupported,                 // Steam Deck.
        plugin,                                          // A plugin's, with its icon.
    };
    std::wstring text;
    Mark mark = Mark::plain;
    wchar_t icon = 0; // Before the words.

    GameBadge() = default;
    GameBadge(std::wstring words, Mark kind = Mark::plain) : text(std::move(words)), mark(kind) {}
    GameBadge(const wchar_t* words, Mark kind = Mark::plain) : text(words), mark(kind) {}
    bool operator==(const GameBadge&) const = default;
    bool operator==(const wchar_t* words) const { return text == words; }
};
