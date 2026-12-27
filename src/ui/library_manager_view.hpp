#pragma once
#include "settings_view.hpp"
#include "../library/smart_filter.hpp"
#include "../model/launch_sets.hpp"

namespace library_manager_ui {
// rules: a dynamic collection's or Zaawansowany filtr's rules (each a row, Dodaj regułę, …); rule: one
// rule being made or changed (its value in the text field, Pole, Warunek, suggestions, Gotowe);
// rule_field: the list of fields to choose from.
// merge: Połącz z inną grą… (State::game joins the picked one; "@unmerge" leaves its group).
// pick_set: W co gramy?, before a game with ways of its own starts (rows "@set:<n>", 0 the original); sets: Opcje
// uruchamiania → Wersje, those ways (SetsLayout; src/app/launch_sets.cpp).
enum class Page { collections, collection, games, membership, name, versions, excluded, rules, rule, rule_field, merge, pick_set, sets };
// Whose rules the rules page edits: a dynamic collection's (State::collection), Tryb TV's library or the
// desktop window's games (both for this session).
enum class EpicPick { none, launch, install, extras, saves };
enum class RuleTarget { collection, library, desktop };
struct Row {
    std::wstring title, subtitle;
    std::string key;
    bool toggle = false, checked = false;
    bool radio = false;
    std::wstring tag; // At its right end, e.g. Ostatnio.
};
struct State {
    bool open = false;
    Page page = Page::collections, name_return = Page::collections;
    std::wstring title, input, error;
    std::string collection;
    Game game;
    uint64_t account = 0;
    std::vector<Row> rows;
    int focus = 0, scroll = 0; // -2: text field, -1: back.
    bool selected = false, confirm = false;
    bool steam_collection = true;
    std::vector<Game> versions;
    bool remember = false, launch_version = false;
    // Desktop mode: a new collection made from several games (`game` and these) or a rename; the
    // dialog closes once it is saved.
    std::vector<Game> more_games;
    bool close_after_save = false;
    bool settings_return = false; // Opened from a collection's page in Settings: Back closes the dialog.
    // Kolekcje dynamiczne and Zaawansowany filtr.
    bool smart_collection = false;     // Nowa kolekcja: the third kind (dynamic), beside steam_collection.
    RuleTarget rule_target = RuleTarget::collection;
    smart_filter::Rules rules;         // A new dynamic collection's first rules (Zapisz jako kolekcję dynamiczną).
    smart_filter::Rule draft;          // Page::rule: the rule being made or changed.
    int rule_index = -1;               // Page::rule: which rule (-1: a new one).
    int matching = -1;                 // Page::rules: games the rules match now (-1: not counted).
    // The Epic account picker uses the same single-choice list as pick_set.
    EpicPick epic_pick = EpicPick::none;
    bool epic_via_steam = false;
    // Page::sets and pick_set.
    launch_sets::Sets sets, saved_sets; // As typed, as kept.
    int set = 0, set_field = 0;         // The way shown (0: the original); its field typed in (0 name, 1 options).
    bool via_steam = false;
    std::wstring set_options;           // The original's options: a new way begins with them.
    bool set_no_options = false;        // Aurelia starts it: options need a program of the way's own.
    int setRows() const { return 1 + static_cast<int>(sets.sets.size()) + (sets.sets.size() < launch_sets::most ? 1 : 0); }
    std::wstring setName(int index) const {
        const auto& name = index <= 0 ? sets.original : sets.sets[static_cast<size_t>(index - 1)].name;
        return !name.empty() ? name : index <= 0 ? std::wstring(tr(L"Oryginał")) : std::wstring(tr(L"Bez nazwy"));
    }
    std::wstring setText(int index) const {
        if (index <= 0) return tr(L"Tak jak we właściwościach gry");
        const auto& one = sets.sets[static_cast<size_t>(index - 1)];
        std::wstring text = one.program.empty() ? std::wstring{} : one.program.substr(one.program.find_last_of(L"\\/") + 1);
        if (!one.options.empty()) text += (text.empty() ? L"" : L"  ·  ") + one.options;
        return text.empty() ? std::wstring(tr(L"Bez dodatkowych opcji")) : text;
    }
    std::wstring* setText() { // The field typed in.
        if (set <= 0) return set_field == 0 ? &sets.original : nullptr;
        auto& one = sets.sets[static_cast<size_t>(set - 1)];
        return set_field == 0 ? &one.name : &one.options;
    }
    bool ruleText() const { return page == Page::rule && !smart_filter::choiceField(draft.field); }
    bool textField() const { return page == Page::name || page == Page::games || page == Page::excluded || page == Page::merge || page == Page::sets || ruleText(); }
    const wchar_t* placeholder() const {
        using smart_filter::Field;
        if (page == Page::name) return tr(L"Nazwa");
        if (page == Page::merge) return tr(L"Szukaj gry do połączenia");
        if (page != Page::rule) return tr(L"Szukaj");
        switch (draft.field) {
        case Field::title: return tr(L"Słowa z tytułu, np. tekken (przecinek: kilka)");
        case Field::studio: return tr(L"Np. capcom, bandai namco");
        case Field::label: return tr(L"Np. rpg, roguelike, przygodowe");
        case Field::rating: return tr(L"Procent, np. 80");
        case Field::length: return tr(L"Godziny, np. 10");
        default: return tr(L"Rok, np. 2015");
        }
    }
};
// Page::sets: the ways at the left, the chosen one's fields at the right.
inline constexpr int focus_name = 100, focus_options = 101, focus_program = 102, focus_clear = 103, focus_save = 104, focus_delete = 105;
struct SetsLayout {
    float width, height;
    settings_ui::Rect panel() const {
        const float w = std::min(1160.0f, width - 64), h = std::min(620.0f, height - 64);
        return {(width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2};
    }
    float part(float x) const { const auto p = panel(); return x * (p.right - p.left) / 1160; }
    settings_ui::Rect back() const { const auto p = panel(); return {p.right - 84, p.top + 28, p.right - 40, p.top + 72}; }
    settings_ui::Rect row(int index) const {
        const auto p = panel(); const float y = p.top + 136 + static_cast<float>(index) * 72;
        return {p.left + 36, y, p.left + 36 + part(380), y + 64};
    }
    settings_ui::Rect field(int index) const {
        const auto p = panel(); const float y = p.top + 164 + static_cast<float>(index) * 104;
        return {p.left + part(470), y, p.right - 40, y + 58};
    }
    settings_ui::Rect clear() const { const auto r = field(2); return {r.right - 56, r.top + 5, r.right - 8, r.bottom - 5}; }
    settings_ui::Rect button(int focus) const {
        const auto p = panel(); const float left = field(0).left, y = p.bottom - 92;
        return focus == focus_save ? settings_ui::Rect{left, y, left + 170, y + 56} : settings_ui::Rect{left + 184, y, left + 394, y + 56};
    }
    settings_ui::Rect of(int focus) const {
        return focus == -1 ? back() : focus >= focus_save ? button(focus) : focus == focus_clear ? clear() : focus >= focus_name ? field(focus - focus_name) : row(focus);
    }
    int hit(const State& s, float x, float y) const {
        if (back().contains(x, y)) return -1;
        for (int i = 0; i < s.setRows(); ++i) if (row(i).contains(x, y)) return i;
        if (field(0).contains(x, y)) return focus_name;
        if (s.set && field(1).contains(x, y)) return focus_options;
        if (s.set && !s.sets.sets[static_cast<size_t>(s.set - 1)].program.empty() && clear().contains(x, y)) return focus_clear;
        if (s.set && field(2).contains(x, y)) return focus_program;
        if (button(focus_save).contains(x, y)) return focus_save;
        return s.set && button(focus_delete).contains(x, y) ? focus_delete : -3;
    }
};
struct Layout {
    float width, height;
    int versions_count = -1;
    float list_height = 820;
    static constexpr float step = 76, row_height = 68;
    static Layout of(float width, float height, const State& state) {
        const bool fixed = state.textField() && state.page != Page::name;
        const float content = (state.textField() ? 164.0f : 96.0f) + std::max<size_t>(1, state.rows.size()) * step + (state.error.empty() ? 24 : 62);
        return {width, height, state.page == Page::versions ? static_cast<int>(state.versions.size()) : -1,
                fixed ? 820.0f : std::min(820.0f, content)};
    }
    settings_ui::Rect panel() const {
        const float w = std::min(980.0f, width - 80);
        const float wanted = versions_count < 0 ? list_height : std::min(820.0f, 126.0f + ((versions_count + 1) / 2) * 146.0f);
        const float h = std::min(wanted, height - 64);
        return {(width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2};
    }
    settings_ui::Rect back() const { const auto p = panel(); return {p.left + 24, p.top + 24, p.left + 80, p.top + 68}; }
    settings_ui::Rect input() const { const auto p = panel(); return {p.left + 28, p.top + 92, p.right - 28, p.top + 146}; }
    settings_ui::Rect version(int index) const {
        const auto p = panel(); const float w = (p.right - p.left - 76) / 2;
        const float left = p.left + 28 + (index % 2) * (w + 20), top = p.top + 106 + (index / 2) * 146;
        return {left, top, left + w, top + 126};
    }
    float listTop(const State& s) const { return panel().top + (s.textField() ? 164 : 96); }
    int capacity(const State& s) const { return std::max(1, static_cast<int>((panel().bottom - (s.error.empty() ? 23 : 61) - listTop(s)) / step)); }
    settings_ui::Rect row(const State& s, int i) const {
        const auto p = panel(); const float y = listTop(s) + (i - s.scroll) * step;
        return {p.left + 28, y, p.right - 28, y + row_height};
    }
    int hit(const State& s, float x, float y) const {
        if (s.page == Page::sets) return SetsLayout{width, height}.hit(s, x, y);
        if (back().contains(x, y)) return -1;
        if (s.page == Page::versions) {
            for (int i = s.scroll; i < std::min(static_cast<int>(s.versions.size()), s.scroll + versionCapacity()); ++i)
                if (version(i - s.scroll).contains(x, y)) return i;
            return -3;
        }
        if (s.textField() && input().contains(x, y)) return -2;
        for (int i = s.scroll; i < std::min(static_cast<int>(s.rows.size()), s.scroll + capacity(s)); ++i)
            if (row(s, i).contains(x, y)) return i;
        return -3;
    }
    int versionCapacity() const { return std::max(2, static_cast<int>((panel().bottom - panel().top - 126) / 146) * 2); }
};
}
