#pragma once
// The install dialog of GOG, Epic, Amazon, Xbox, itch.io, Battle.net and Steam games as the same card
// Recompy uses (recomps_view.hpp): the game's disc at the left, its choices, then the work under way.
// `row` is gog_install_ui::State::row; what a click or a key reaches comes back as one.
#include "downloads_view.hpp"
#include "gog_install_view.hpp"
#include "recomps_view.hpp"

#include <algorithm>
#include <string>

namespace install_card {
inline constexpr int play = 5, action = 3, close = 4; // Beyond 0…2: the version, the game's folder, the download folder.
inline constexpr int extras = 8, picked = 6, pick_all = 7, extra0 = 100; // The optional parts, Gotowe, all or none, the parts themselves.

// Each store's own colour: the light behind the disc.
inline uint32_t tone(GameSource source) {
    switch (source) {
    case GameSource::steam: return 0x2A6CA8;
    case GameSource::gog: return 0x8A3FC4;
    case GameSource::epic: return 0x5B6472;
    case GameSource::amazon: return 0x2C88B8;
    case GameSource::itch: return 0xC8404E;
    case GameSource::xbox: return 0x1C8A1C;
    case GameSource::battlenet: return 0x1E74D0;
    default: return 0x3A5BA0;
    }
}
// The four steps of every store's installation; `now`: the running one, 4 when all are done.
inline std::vector<recomps_ui::Step> steps(int now) {
    std::vector<recomps_ui::Step> out;
    constexpr wchar_t glyphs[]{0xE9D5, 0xE896, 0xEA18, 0xE7B8}; // A list, an arrow down, a shield, a box.
    for (const auto* label : {tr(L"Przygotowanie"), tr(L"Pobieranie"), tr(L"Sprawdzanie plików"), tr(L"Instalowanie")}) {
        const int at = static_cast<int>(out.size());
        out.push_back({label, at < now ? 2 : at == now ? 1 : 0, glyphs[at]});
    }
    return out;
}
inline int step(gog::InstallState state) {
    switch (state) {
    case gog::InstallState::loading: return 0;
    case gog::InstallState::downloading: return 1;
    case gog::InstallState::verifying: return 2;
    case gog::InstallState::installing: return 3;
    case gog::InstallState::completed: return 4;
    default: return -1;
    }
}
inline int step(InstallPhase phase) {
    switch (phase) {
    case InstallPhase::allocating: return 0;
    case InstallPhase::downloading: return 1;
    case InstallPhase::verifying: return 2;
    case InstallPhase::staging: return 3;
    default: return -1;
    }
}

// "17,0" of "38,0 GB": the unit once when both have the same.
inline void figures(recomps_ui::State& card, uint64_t done, uint64_t total) {
    card.figure = size_text::of(done);
    const auto whole = size_text::of(total);
    const auto unit = [](const std::wstring& text) { return text.substr(std::min(text.size(), text.rfind(L' '))); };
    if (unit(card.figure) == unit(whole)) card.figure.resize(card.figure.size() - unit(whole).size());
    card.figure_of = tr(L"z ") + whole;
}

inline recomps_ui::State of(const gog_install_ui::State& ui) {
    using recomps_ui::Act;
    using recomps_ui::Stage;
    const auto state = ui.steam ? gog_install_ui::steamSnapshot(ui) : ui.snapshot;
    const bool finished = (state.state == gog::InstallState::completed || state.error == gog::InstallError::cleanup);
    // Choosing the version while GOG lists them is not an installation yet.
    const bool listing = !ui.steam && state.state == gog::InstallState::loading && state.choices.empty();
    const bool working = state.busy() && (ui.steam || !listing);
    recomps_ui::State card;
    card.open = ui.open;
    card.id = gameKey(ui.game);
    card.title = ui.game.name;
    card.eyebrow = std::wstring(ui.extras_only ? tr(L"Dodatki") : ui.update ? tr(L"Aktualizacja") : tr(L"Instalacja")) + L"  ·  " + (ui.aurelia ? L"Aurelia" : ui.steam ? L"Steam" : sourceName(ui.game.source));
    card.tone = tone(ui.steam ? GameSource::steam : ui.game.source);
    card.loaded = true;
    card.stage = finished ? Stage::done : working ? Stage::running : Stage::files;
    card.failed = state.state == gog::InstallState::error;
    const auto button = [&](int index, std::wstring label, bool primary, bool enabled = true) {
        card.buttons.push_back({Act::start, std::move(label), primary, false, enabled, index});
    };
    const auto facts = [&] { // Under the steps.
        if (const auto what = ui.steam ? std::wstring{} : gog_install_ui::sourceValue(ui); !what.empty()) card.facts.emplace_back(gog_install_ui::sourceLabel(ui), what);
        if (!ui.request.install_directory.empty()) card.facts.emplace_back(tr(L"Folder gry"), gog_install_ui::shortPath(ui.request.install_directory));
    };
    // OpenBNet: playable before its last files are in.
    const bool early = ui.game.source == GameSource::battlenet && state.playable && !state.waiting_for_game;
    if (finished) {
        if (state.error == gog::InstallError::cleanup) card.status = gog_install_ui::statusText(ui);
        card.steps = steps(4);
        facts();
        if (ui.can_play) button(play, tr(L"Graj"), true);
        button(action, tr(L"Gotowe"), !ui.can_play);
    } else if (working) {
        card.subtitle = tr(L"Możesz schować to okno i grać dalej. Postęp zobaczysz w zakładce Pobieranie i instalacja.");
        card.steps = steps(step(state.state));
        facts();
        // Steam also tells how much of the download it has put in place.
        const bool share = (state.state == gog::InstallState::downloading || (ui.steam && state.state == gog::InstallState::installing)) && state.total;
        card.progress = share ? static_cast<float>(static_cast<double>(std::min(state.done, state.total)) / static_cast<double>(state.total)) : -2;
        card.status = gog_install_ui::statusText(ui);
        // Epic's helper may have told only a percent, which the ring says already.
        if (share && (ui.game.source != GameSource::epic || state.total > 10000)) {
            card.status += L"  ·  " + gog_install_ui::progressText(ui);
            figures(card, std::min(state.done, state.total), state.total);
            if (ui.speed_bps > 1024) {
                card.pace = downloads_ui::formatSpeed(ui.speed_bps, i18n::language() != i18n::Language::en);
                if (const auto left = static_cast<uint64_t>(static_cast<double>(state.total - std::min(state.done, state.total)) / ui.speed_bps); left) card.pace += L"  ·  " + downloads_ui::formatLeft(left);
            }
        }
        if (early) button(0, tr(L"Graj"), true);
        button(close, tr(L"Ukryj, instaluj w tle"), !early);
        if (ui.steam && !ui.aurelia && !ui.steam_busy) card.caption = tr(L"Steam pobiera także po zamknięciu launchera");
        if (ui.steam) button(action, gog_install_ui::action(ui), false, !ui.steam_busy); // Paused and stopped in Steam itself.
        else button(action, gog_install_ui::action(ui), false, state.state != gog::InstallState::installing);
    } else {
        card.subtitle = card.failed ? std::wstring(tr(L"Nie udało się")) : std::wstring{};
        card.status = gog_install_ui::statusText(ui);
        card.notice = !card.failed;
        const auto row = [&](int index, std::wstring title, std::wstring note, bool choice, std::vector<std::wstring> chips = {}) {
            card.rows.push_back({choice ? Act::input : Act::none, index, std::move(title), std::move(note), std::move(chips), recomps_ui::Mark::none, false});
        };
        const auto of_count = [](int at, size_t count) { return count > 1 ? std::vector<std::wstring>{std::to_wstring(at + 1) + L" / " + std::to_wstring(count) + L"  ◀ ▶"} : std::vector<std::wstring>{}; };
        if (ui.picking) {
            // Every part with its size and a switch; the line below counts them together.
            if (!card.failed && !ui.extras_only) card.subtitle = tr(L"Wybierz, co pobrać razem z grą.");
            for (size_t i = 0; i < ui.extras.items.size(); ++i) {
                const auto& item = ui.extras.items[i];
                std::vector<std::wstring> size;
                if (item.disk || item.download) size.push_back(size_text::of(item.disk ? item.disk : item.download));
                card.rows.push_back({Act::option, extra0 + static_cast<int>(i), item.name, item.note, std::move(size), item.on ? recomps_ui::Mark::on : recomps_ui::Mark::off, false});
            }
            card.first = ui.first;
            card.brief = !card.failed;
            if (ui.extras_only) {
                button(action, gog_install_ui::action(ui), true, card.failed || gog_install_ui::extrasChanged(ui));
                button(close, tr(L"Powrót"), false);
            } else button(picked, tr(L"Gotowe"), true);
            if (ui.extras.items.size() > 2)
                button(pick_all, std::all_of(ui.extras.items.begin(), ui.extras.items.end(), [](const auto& item) { return item.on; }) ? tr(L"Odznacz wszystko") : tr(L"Zaznacz wszystko"), false);
        } else if (ui.steam) {
            row(0, tr(L"Biblioteka Steam"), gog_install_ui::steamLibraryText(ui), ui.libraries.size() > 1, of_count(ui.library, ui.libraries.size()));
            if (ui.aurelia) row(1, tr(L"Inny folder…"), {}, true, {tr(L"Wybierz")});
            else row(1, tr(L"Okno instalacji Steam"), tr(L"Wybór biblioteki i instalacja w samym Steamie"), true, {tr(L"Otwórz")});
        } else {
            if (early) button(0, tr(L"Graj"), true);
            row(0, gog_install_ui::sourceLabel(ui), listing ? std::wstring(tr(L"Sprawdzam dostępne wersje…")) : gog_install_ui::sourceValue(ui), state.choices.size() > 1, of_count(ui.variant, state.choices.size()));
            row(1, tr(L"Folder gry"), gog_install_ui::shortPath(ui.request.install_directory), !(ui.game.source == GameSource::battlenet && ui.update), {tr(L"Zmień")});
            if (const bool some = !ui.extras.items.empty(); some || ui.asked == gog_install_ui::State::Asked::waiting || gog_install_ui::dlcOnSite(ui)) {
                std::vector<std::wstring> chips; // How much they are, before the list is opened.
                if (some) { if (auto size = gog_install_ui::extrasSize(ui); !size.empty()) chips.push_back(std::move(size)); chips.push_back(tr(L"Zmień")); }
                row(extras, tr(L"Dodatki"), gog_install_ui::extrasText(ui), some, std::move(chips));
            }
            if (!gog_install_ui::helperInstall(ui.game.source)) row(2, tr(L"Folder pobierania (tymczasowo)"), gog_install_ui::shortPath(ui.request.download_root), true, {tr(L"Zmień")});
        }
        if (!ui.picking) {
            button(action, gog_install_ui::action(ui), !early, !ui.aurelia || !ui.libraries.empty());
            button(close, tr(L"Powrót"), false);
        }
    }
    // The dialog's row, among this card's rows and buttons.
    const auto place = [&](int wanted) {
        for (size_t i = 0; i < card.buttons.size(); ++i) if (card.buttons[i].index == wanted) return static_cast<int>(i);
        for (size_t i = 0; i < card.rows.size(); ++i) if (card.rows[i].index == wanted) return recomps_ui::focus_rows + static_cast<int>(i);
        return -2;
    };
    card.focus = place(ui.row);
    if (card.focus == -2) card.focus = 0; // Its row went away with the stage: the way forward.
    card.hover = ui.hover < 0 ? -2 : place(ui.hover);
    return card;
}

// The dialog's row behind a place on the card; -1: nothing to press there.
inline int rowAt(const recomps_ui::State& card, int place) {
    if (place == recomps_ui::focus_back) return close;
    if (place >= recomps_ui::focus_rows) {
        const auto at = static_cast<size_t>(place - recomps_ui::focus_rows);
        return at < card.rows.size() ? card.rows[at].index : -1;
    }
    return place >= 0 && static_cast<size_t>(place) < card.buttons.size() && card.buttons[static_cast<size_t>(place)].enabled ? card.buttons[static_cast<size_t>(place)].index : -1;
}
inline int hit(const gog_install_ui::State& ui, float width, float height, float x, float y) {
    const auto card = of(ui);
    return rowAt(card, recomps_ui::Layout{width, height}.hit(card, x, y));
}
// The dialog's row that Enter presses: the way forward once the chosen one went away with its stage.
inline int current(const gog_install_ui::State& ui) {
    const auto card = of(ui);
    const auto here = [&](const auto& list) { return std::any_of(list.begin(), list.end(), [&](const auto& item) { return item.index == ui.row; }); };
    if (here(card.buttons) || here(card.rows)) return ui.row;
    const int row = rowAt(card, card.focus);
    return row < 0 ? ui.row : row;
}
// The list's first row once the chosen one is on the screen.
inline int first(const gog_install_ui::State& ui, float width, float height) {
    auto card = of(ui);
    recomps_ui::Layout{width, height}.reveal(card);
    return card.first;
}
// The dialog's row an arrow leads to.
inline int move(const gog_install_ui::State& ui, float width, float height, int dx, int dy) {
    const auto card = of(ui);
    const int next = recomps_ui::Layout{width, height}.step(card, dx, dy);
    if (next >= 0 && next < recomps_ui::focus_rows && static_cast<size_t>(next) < card.buttons.size()) return card.buttons[static_cast<size_t>(next)].index;
    const int row = rowAt(card, next);
    return row < 0 ? ui.row : row;
}
}
