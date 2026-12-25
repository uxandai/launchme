#include "../src/library/search.hpp"
#include "../src/library/title_finder.hpp"

#include <iostream>

int main() {
    const std::vector<Game> public_games{
        Game{1, L"Inna ŻÓŁWIA gra"}, Game{2, L"Żółwia przygoda"}, Game{3, L"Niepasująca"}
    };
    const auto matches = searchPublicGames(public_games, L"żÓł");
    if (matches.size() != 2 || matches[0].app_id != 2 || matches[1].app_id != 1 ||
        !searchPublicGames(public_games, L"").empty()) {
        std::cerr << "Live search did not match UTF-16 titles or prioritize prefixes\n";
        return 1;
    }
    // Prefix matches first, each group by folded title (case-insensitive); private games never.
    Game hidden{14, L"Portal Ukryty"};
    hidden.visibility = GameVisibility::private_game;
    const std::vector<Game> portals{Game{10, L"The portal"}, Game{11, L"portal 2"}, Game{12, L"A Portal story"},
                                    Game{13, L"Portal"}, hidden};
    const auto ordered = searchPublicGames(portals, L"PORTAL");
    if (ordered.size() != 4 || ordered[0].app_id != 13 || ordered[1].app_id != 11 ||
        ordered[2].app_id != 12 || ordered[3].app_id != 10) {
        std::cerr << "Live search order or privacy changed\n";
        return 2;
    }
    // Folding: accents, punctuation, ™, Roman numerals, word order and words typed together.
    const std::vector<Game> folded{Game{20, L"Baldur's Gate 3"}, Game{21, L"DARK SOULS™ III"}, Game{22, L"Marvel's Spider-Man"},
                                   Game{23, L"Pokémon Legends"}, Game{24, L"Wiedźmin 3"}};
    const auto one = [&](const wchar_t* query, uint32_t id) {
        const auto found = searchPublicGames(folded, query);
        return found.size() == 1 && found[0].app_id == id;
    };
    if (!one(L"baldurs gate", 20) || !one(L"gate baldur", 20) || !one(L"dark souls 3", 21) || !one(L"dark souls iii", 21) ||
        !one(L"spiderman", 22) || !one(L"spider-man", 22) || !one(L"pokemon", 23) || !one(L"wiedzmin", 24)) {
        std::cerr << "Folded search missed a title\n";
        return 3;
    }
    if (!searchPublicGames(folded, L"zelda").empty()) return 4;
    // Order as people read titles: numbers by value, Polish letters in place.
    if (compareTitles(L"Game 2", L"Game 10") >= 0 || compareTitles(L"Łódź", L"Zelda") >= 0 || compareTitles(L"Lara", L"Łódź") >= 0 ||
        compareTitles(L"alpha", L"Beta") >= 0 || compareTitles(L"DOOM™", L"doom") != 0) {
        std::cerr << "Title order changed\n";
        return 5;
    }
    // Titles typed with mistakes: a word or two off, letters swapped, words together; never another number.
    using namespace title_finder;
    const auto alike = [](const wchar_t* title, const wchar_t* typed) {
        const auto folded = foldGameTitle(title);
        const auto text = query(typed);
        return match(folded, letters(folded), text) ? -1 : similar(folded, letters(folded), text);
    };
    if (alike(L"Wiedźmin 3: Dziki Gon", L"wiedzmn") <= 0 || alike(L"The Elder Scrolls V: Skyrim", L"skyirm") <= 0 || alike(L"ELDEN RING", L"eldenrng") <= 0 ||
        alike(L"DARK SOULS III", L"dak souls") <= 0 || alike(L"Assassin's Creed Valhalla", L"asasins creed") <= 0 || alike(L"Pokémon Legends", L"pokmon") <= 0 ||
        alike(L"Stardew Valley", L"stardw vally") <= 0) {
        std::cerr << "A mistyped title was missed\n";
        return 6;
    }
    if (alike(L"FIFA 23", L"fifa 22") != 0 || alike(L"Portal", L"qqqq") != 0 || alike(L"Hades", L"doom") != 0 || alike(L"MadWorld", L"palworld") != 0 || alike(L"Ico", L"icp") != 0 ||
        alike(L"Hades", L"hades") != -1) {
        std::cerr << "An unrelated title passed for a mistyped one\n";
        return 7;
    }
    // One mistake is nearer than two, a whole word than the beginning of one.
    if (alike(L"Hades", L"hadse") >= alike(L"Hansen Golf", L"hadse") && alike(L"Hansen Golf", L"hadse")) return 8;
    if (mistakesIn(alike(L"Celeste", L"celste")) != 1 || mistakesIn(alike(L"Stardew Valley", L"stardw vally")) != 2) return 9;
    // Folded once for each place in a list; another title there is folded again.
    Titles titles;
    if (titles.at(1, L"Żółw").text != foldGameTitle(L"Żółw") || titles.at(0, L"DOOM™").text != L"doom" || titles.at(1, L"Żółw").text != foldGameTitle(L"Żółw") ||
        titles.at(1, L"Quake III").text != foldGameTitle(L"Quake III") || titles.size() < 2) return 10;
    titles.clear();
    return titles.size() ? 11 : 0;
}
