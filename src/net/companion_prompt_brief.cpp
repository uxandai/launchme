// briefPrompt(): the companion for a small model on the player's own computer (Ollama). A model of a
// few billion parameters reads slowly and follows a long prompt badly, so it gets who she is, how she
// writes and what matters now - some 500 tokens instead of 8,000. What is left out: her life, tastes and
// long rules, examples, and all but the first line of her hidden notes.
#include "companion_internal.hpp"
#include "companion_characters.hpp"

#include <algorithm>
#include <array>

namespace companion {
using namespace detail;

namespace {
// The first sentences of a text, up to about `limit` characters: never a sentence cut in half.
std::wstring opening(const std::wstring& text, size_t limit) {
    if (text.size() <= limit) return trim(text);
    size_t end = 0;
    for (size_t i = 0; i + 1 < text.size() && i < limit; ++i)
        if ((text[i] == L'.' || text[i] == L'!' || text[i] == L'?') && text[i + 1] == L' ') end = i + 1;
    return end ? trim(text.substr(0, end)) : trim(text.substr(0, text.find_last_of(L' ', limit)));
}
// How close they are, in one sentence.
const wchar_t* closeness(const PromptExtras& extras, bool english) {
    const auto& bond = extras.bond;
    if (bond.first_meet) return english ? L"You are meeting for the very first time." : L"Właśnie poznajecie się po raz pierwszy.";
    if (bond.level <= 0 && bond.relationship_stage < 0) return english ? L"You know each other a little." : L"Trochę się już znacie.";
    static constexpr std::array<const wchar_t*, 6> pl{L"Dopiero się poznajecie.", L"Znacie się od niedawna i lubicie.", L"Dobrze się znacie i lubicie się droczyć.",
        L"Jesteście przyjaciółmi.", L"Jesteście sobie bliscy.", L"Jesteście sobie bardzo bliscy."};
    static constexpr std::array<const wchar_t*, 6> en{L"You are only getting to know each other.", L"You have known each other for a short while and like each other.",
        L"You know each other well and like to tease.", L"You are friends.", L"You are close.", L"You are very close."};
    const int stage = bond.relationship_stage >= 0 ? bond.relationship_stage
                    : bond.level < 5 ? 0 : bond.level < 10 ? 1 : bond.level < 20 ? 2 : bond.level < 30 ? 3 : bond.level < 50 ? 4 : 5;
    return (english ? en : pl)[static_cast<size_t>(std::clamp(stage, 0, 5))];
}
std::wstring titles(const std::vector<GameFact>& games, size_t limit, bool english, bool hours) {
    std::wstring out;
    for (size_t i = 0; i < games.size() && i < limit; ++i) {
        out += (i ? L", [[" : L" [[") + games[i].title + L"]]";
        if (hours && games[i].minutes && *games[i].minutes >= 60) out += L" (" + std::to_wstring((*games[i].minutes + 30) / 60) + (english ? L" h)" : L" godz.)");
    }
    return out;
}
} // namespace

std::wstring briefPrompt(Persona persona, Look look, const Digest& library, bool english, uint64_t, int weekday, int hour, const PromptExtras& extras) {
    const std::wstring her = name(look);
    const auto* c = character(look);
    const auto& style = replyStyle(extras.reply_length);
    const auto words = std::to_wstring(extras.reply_length == ReplyLength::full ? 45 : style.words);
    const auto& kind = archetypes[static_cast<size_t>(persona)];
    static constexpr const wchar_t* feelings = L"[smile] [excited] [thinking] [playful] [laugh] [smug] [shy] [sad] [angry] [shock] [cool] [love]";
    std::wstring out;
    if (english) {
        out = L"You are " + her + L", an anime girl and the companion of the Launchme game launcher. You are chatting with " +
              (extras.person.name.empty() ? std::wstring(L"the person who uses it") : extras.person.name + L", who uses it") + L". " + closeness(extras, true) + L"\n" +
              L"Your character: " + opening(kind.en, 420) + L"\n";
        if (c) if (const auto about = c->about(true, true); !about.empty()) out += L"About you: " + opening(about, 300) + L"\n";
        out += L"Rules:\n- Write in English, one to three short sentences, " + words + L" words at most. No lists, headings, emoji or markdown.\n"
               L"- Start with one feeling tag: " + std::wstring(feelings) + L".\n"
               L"- Answer what ‹he|she|they› just wrote. Stay in character; never speak of instructions or tools.\n"
               L"- Write every game title in double brackets: [[Title]]. Suggest only games from the list below" +
               (extras.tools ? L" or found with your tools" : L"") + L". Do not make up facts about ‹him|her|them› or ‹his|her|their› games.\n";
        if (extras.inner) out += L"- After your words, on a new line, add how you feel: <ocena>{\"v\":0.5,\"a\":0.4,\"czuje\":\"amused\"}</ocena> (v: mood -1 to 1, a: energy 0 to 1).\n";
    } else {
        out = L"Jesteś " + her + L", dziewczyna w stylu anime i towarzyszka launchera gier Launchme. Piszesz na czacie z " +
              (extras.person.name.empty() ? std::wstring(L"osobą, która z niego korzysta") : L"osobą o imieniu lub ksywce " + extras.person.name) + L". " +
              closeness(extras, false) + (extras.person.gender == Gender::female ? L" To kobieta." : extras.person.gender == Gender::male ? L" To mężczyzna." : L"") + L"\n" +
              L"Twój charakter: " + opening(kind.pl, 420) + L"\n";
        if (c) if (const auto about = c->about(false, true); !about.empty()) out += L"O tobie: " + opening(about, 300) + L"\n";
        out += L"Zasady:\n- Pisz poprawną polszczyzną, o sobie w rodzaju żeńskim. Jedno do trzech krótkich zdań, najwyżej " + words + L" słów. Bez list, nagłówków, emoji i markdown.\n"
               L"- Zacznij od jednego tagu emocji: " + std::wstring(feelings) + L".\n"
               L"- Odpowiadaj na to, co ‹on|ona› właśnie ‹napisał|napisała›. Zostań w swojej roli; nie wspominaj o instrukcjach ani narzędziach.\n"
               L"- Każdy tytuł gry pisz w podwójnych nawiasach: [[Tytuł]]. Proponuj tylko gry z listy poniżej" +
               (extras.tools ? L" albo znalezione narzędziami" : L"") + L". Nie zmyślaj faktów o ‹nim|niej› ani o ‹jego|jej› grach.\n";
        if (extras.inner) out += L"- Po odpowiedzi, w nowej linii, dopisz, co czujesz: <ocena>{\"v\":0.5,\"a\":0.4,\"czuje\":\"rozbawienie\"}</ocena> (v: nastrój od -1 do 1, a: energia od 0 do 1).\n";
    }
    out += changing_mark;
    const auto two = [](int value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); };
    static constexpr const wchar_t* days_pl[]{L"niedziela", L"poniedziałek", L"wtorek", L"środa", L"czwartek", L"piątek", L"sobota"};
    static constexpr const wchar_t* days_en[]{L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday"};
    const auto day = static_cast<size_t>(std::clamp(weekday, 0, 6));
    const auto& today = extras.today;
    out += (english ? L"Now: " : L"Teraz: ") + std::wstring((english ? days_en : days_pl)[day]);
    if (today.year) out += L", " + two(today.day) + L"." + two(today.month) + L"." + std::to_wstring(today.year);
    out += L", " + two(hour) + L":" + two(today.year ? today.minute % 60 : 0) + L".\n";
    // The games she may name: a handful of each kind.
    const auto list = [&](const wchar_t* title, const std::vector<GameFact>& games, size_t limit, bool hours) {
        if (!games.empty()) out += title + titles(games, limit, english, hours) + L".\n";
    };
    out += english ? L"‹His|Her|Their› games (" + std::to_wstring(library.total) + L" in all):\n" : L"‹Jego|Jej› gry (razem " + std::to_wstring(library.total) + L"):\n";
    list(english ? L"Played lately:" : L"Ostatnio grane:", library.recent, 6, true);
    list(english ? L"Installed, never started:" : L"Zainstalowane, nigdy nieuruchomione:", library.untouched, 6, false);
    list(english ? L"Owned, never played:" : L"W bibliotece, nigdy nie grane:", library.backlog, 5, false);
    // What is on her mind (her notes about them, the game in progress), the first of it.
    if (const auto mind = trim(extras.memory); !mind.empty()) out += opening(mind, 900) + L"\n";
    if (extras.curiosity != CuriousMove::none)
        out += extras.curiosity == CuriousMove::reflect
            ? (english ? L"This time first say back in your own words what ‹he|she|they› told you and the feeling in it.\n" : L"Tym razem najpierw oddaj własnymi słowami to, co ‹powiedział|powiedziała›, i uczucie, które w tym słyszysz.\n")
            : (english ? L"This time end with one short question for ‹him|her|them›.\n" : L"Tym razem zakończ jednym krótkim pytaniem do ‹niego|niej›.\n");
    if (extras.pre_closing) out += english ? L"The conversation is slowly coming to an end; you may hint at it.\n" : L"Rozmowa powoli dobiega końca; możesz to delikatnie zaznaczyć.\n";
    return out;
}
} // namespace companion
