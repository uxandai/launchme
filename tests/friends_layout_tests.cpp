#include "../src/ui/friends_layout.hpp"
#ifdef _WIN32
#include "../src/ui/drawer_clock.hpp"
#endif

#include <iostream>

int main() {
    const std::vector<FriendInfo> people{
        FriendInfo{1, L"Gra", L"W grze", {}, 1},
        FriendInfo{2, L"Online", {}, {}, 1},
        FriendInfo{3, L"Offline", {}, {}, 0}
    };
    if (friends_layout::rowTop(people, 0) != 159 || friends_layout::rowTop(people, 1) != 283 ||
        friends_layout::rowTop(people, 2) != 407 || friends_layout::bottom(people) != 487 ||
        friends_layout::hit(people, 185) != 0 || friends_layout::hit(people, 310) != 1 ||
        friends_layout::hit(people, 433) != 2 || friends_layout::hit(people, 252)) {
        std::cerr << "Friend highlight / chat click offsets do not match grouped rows\n";
        return 1;
    }

    // More networks: the tabs push the rows down, and a friend without a status comes last.
    {
        auto more = people;
        more.push_back(FriendInfo{4, L"Bez statusu", {}, {}, -1});
        const float push = friends_layout::tabs_push;
        if (friends_layout::rowTop(more, 0, true) != 159 + push || friends_layout::rowTop(more, 3, true) != 531 + push ||
            friends_layout::hit(more, 185 + push, true) != 0 || friends_layout::group(more.back()) != 3) return 17;
        for (int i = 0; i < 4; ++i) {
            const auto tab = friends_layout::tab(1000, i, 4);
            if (friends_layout::tabHit(1000, 4, (tab.left + tab.right) / 2, 100) != i || tab.bottom > friends_layout::listTop(true) || tab.right > 1000 + friends_layout::drawer_width) return 18;
        }
        if (friends_layout::tabHit(1000, 4, 1100, 70) != -1) return 19;
    }

    // Dashboard grid: 2 columns, 2D moves stop at the edges (the profile alone in the last row), hits match the drawn tiles.
    namespace dashboard = friends_layout::dashboard;
    constexpr int five = 5; // The fixed grid of the first five tiles.
    if (dashboard::move(0, 1, 0, five) != 1 || dashboard::move(1, 1, 0, five) != 1 || dashboard::move(0, 0, 1, five) != 2 ||
        dashboard::move(3, 0, 1, five) != 4 || dashboard::move(4, 1, 1, five) != 4 || dashboard::move(3, -1, 0, five) != 2 ||
        dashboard::move(2, 0, -1, five) != 0 || dashboard::move(1, -1, 1, five) != 2 || dashboard::move(0, -1, -1, five) != 0) {
        std::cerr << "Dashboard tile navigation is wrong\n";
        return 2;
    }
    const float left = 1600 - friends_layout::drawer_width;
    for (int i = 0; i < five; ++i) {
        const auto tile = dashboard::tile(left, i);
        if (dashboard::hit(left, (tile.left + tile.right) / 2, (tile.top + tile.bottom) / 2, five) != i ||
            tile.left < left || tile.right > 1600 || tile.bottom > 900) {
            std::cerr << "Dashboard tile " << i << " is misplaced\n";
            return 3;
        }
    }
    if (dashboard::hit(left, left + 5, dashboard::grid_top + 5, five) != -1 ||
        dashboard::hit(left, left + 200, dashboard::grid_top - 2, five) != -1 ||
        !friends_layout::listBack(left).contains(left + 40, 56)) return 4;

#ifdef _WIN32 // Elsewhere the calendar is in the interface's own layer.
    // Clock header in the UI language, at a fixed moment: Tuesday, 29 September 2026, 14:05.
    const SYSTEMTIME moment{2026, 9, 2, 29, 14, 5, 42, 250};
    const auto time_pl = drawer_clock::time(moment, L"pl-PL"), time_en = drawer_clock::time(moment, L"en-US");
    const auto date_pl = drawer_clock::date(moment, L"pl-PL"), date_en = drawer_clock::date(moment, L"en-US");
    if (time_pl.find(L"14:05") == std::wstring::npos || time_en.find(L"2:05") == std::wstring::npos ||
        date_pl != L"wtorek, 29 wrze\u015Bnia" || date_en != L"Tuesday, September 29") {
        std::cerr << "Clock text is not formatted for the UI language\n";
        return 5;
    }
    SYSTEMTIME next = moment;
    next.wMinute = 6;
    if (drawer_clock::minute(next) == drawer_clock::minute(moment) ||
        drawer_clock::millisecondsToNextMinute(moment) != 17750) return 6;
    next = moment;
    next.wSecond = 59;
    if (drawer_clock::minute(next) != drawer_clock::minute(moment)) return 7;
#endif
    // Mixed sizes, stable IDs, no collisions, scroll-aware hit tests and header access.
    const std::vector<std::string> ids{"steam", "discord", "cpu", "gpu", "plugin/widget", "fps"};
    using Size = widgets::Size;
    const dashboard::Layout defaults{ids, {}};
    for (int i = 0; i < 6; ++i) {
        const auto a = defaults.tile(i), b = dashboard::tile(0, i);
        if (a.left != b.left || a.top != b.top || a.right != b.right || a.bottom != b.bottom) return 8;
    }
    for (int combination = 0; combination < 729; ++combination) { // Every combination for six widgets.
        std::vector<widgets::Preference> saved;
        int value = combination;
        for (const auto& id : ids) { saved.push_back({id, static_cast<Size>(value % 3)}); value /= 3; }
        const dashboard::Layout layout{ids, saved};
        for (const auto& a : layout.items) {
            if (a.box.left < dashboard::margin || a.box.right > friends_layout::drawer_width - dashboard::margin) return 9;
            if (a.size == Size::wide && a.box.right - a.box.left != 2 * dashboard::tile_width + dashboard::gap) return 10;
            const float scroll = a.box.top - dashboard::grid_top;
            if (layout.hit(left, left + (a.box.left + a.box.right) / 2, dashboard::grid_top + (a.box.bottom - a.box.top) / 2, scroll, 900) != a.source) return 11;
            for (const auto& b : layout.items) if (a.source != b.source &&
                a.box.left < b.box.right && a.box.right > b.box.left && a.box.top < b.box.bottom && a.box.bottom > b.box.top) return 12;
        }
    }
    const std::vector<widgets::Preference> saved{{"plugin/widget", Size::wide}, {"cpu", Size::icon}, {"steam", Size::square}};
    const dashboard::Layout mixed{ids, saved}, disabled{{"steam", "discord", "cpu", "gpu"}, saved};
    // The toolbar, left to right: Zasilanie, Ustawienia, Powiadomienia, Organizuj (over a game: Zasilanie, Organizuj).
    const auto centre = [&](const dashboard::Layout& l, int source) {
        const auto r = l.tile(source, left);
        return l.hit(left, (r.left + r.right) / 2, (r.top + r.bottom) / 2, 0, 5000);
    };
    if (mixed.items.front().source != 4 || disabled.items.front().source != 2 || disabled.items.front().size != Size::icon ||
        !dashboard::toolbar(mixed.move(4, 0, -1)) || mixed.move(dashboard::reorganize, 0, 1) != 4 ||
        mixed.move(dashboard::power, 0, 1) != 4 || mixed.move(dashboard::power, 1, 0) != dashboard::settings ||
        mixed.move(dashboard::settings, 1, 0) != dashboard::notifications ||
        mixed.move(dashboard::notifications, 1, 0) != dashboard::reorganize ||
        mixed.move(dashboard::reorganize, 1, 0) != dashboard::reorganize ||
        mixed.move(dashboard::reorganize, -1, 0) != dashboard::notifications || mixed.move(dashboard::power, -1, 0) != dashboard::power ||
        mixed.move(dashboard::power, 0, -1) != dashboard::power ||
        centre(mixed, dashboard::reorganize) != dashboard::reorganize || centre(mixed, dashboard::power) != dashboard::power ||
        centre(mixed, dashboard::settings) != dashboard::settings || centre(mixed, dashboard::notifications) != dashboard::notifications ||
        mixed.tile(dashboard::power, left).right >= mixed.tile(dashboard::settings, left).left ||
        mixed.tile(dashboard::notifications, left).right >= mixed.tile(dashboard::reorganize, left).left || mixed.maxScroll(450) <= 0) return 13;
    const dashboard::Layout overlay{ids, saved, false};
    if (overlay.toolbarOrder() != std::vector<int>{dashboard::power, dashboard::reorganize} || !overlay.extras.empty() ||
        overlay.move(dashboard::power, 1, 0) != dashboard::reorganize) return 14;
    // Szybkie ustawienia under the widgets: down from the last widget, three rows, hit where drawn.
    if (mixed.extras.size() != 3 || mixed.extras.front().source != dashboard::quick_installed ||
        mixed.extras.front().box.top < mixed.items.back().box.bottom || centre(mixed, dashboard::quick_hidden) != dashboard::quick_hidden) return 15;
    // A hidden widget: gone from the drawer, an icon under Nieaktywne while organizing (no quick rows then).
    std::vector<widgets::Preference> off = saved;
    off.push_back({"discord", Size::wide, true});
    const dashboard::Layout shown{ids, off}, organizing{ids, off, true, true};
    const auto* discord = organizing.find(1);
    if (shown.find(1) || !discord || !discord->hidden || discord->size != Size::icon || organizing.inactive_top <= 0 ||
        discord->box.top < organizing.inactive_top || !organizing.extras.empty() || organizing.items.back().source != 1) return 16;
    return 0;
}
