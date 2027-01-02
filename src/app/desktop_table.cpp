#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/steam_stats.hpp"
#include <algorithm>
#include <numeric>
#include <sstream>

using namespace desktop_ui;
std::wstring desktopPlayedWhen(uint64_t seconds);

const wchar_t* Table::label(int field) {
    constexpr const wchar_t* labels[] = {trKey(L"Tytuł"), trKey(L"Moja ocena"), trKey(L"Osiągnięcia"), trKey(L"Kolekcje"),
        trKey(L"Czas gry"), trKey(L"Ostatnia sesja"), trKey(L"Platforma"), trKey(L"Stan")};
    return tr(labels[std::clamp(field, 0, int(count) - 1)]);
}

namespace {
Table loadColumns(const std::string& config) {
    Table result;
    std::istringstream input(config);
    if (!(input >> result.sort >> result.descending) || result.sort < -1 || result.sort >= Table::count) return {};
    bool seen[Table::count]{};
    for (auto& field : result.order) {
        int width = 0;
        if (!(input >> field >> width) || field < 0 || field >= Table::count || seen[field] ||
            width < -640 || width > 640 || std::abs(width) < 120) return {};
        result.widths[field] = width;
        seen[field] = true;
    }
    if (result.order[0] != Table::title || result.widths[0] < 120 || (result.sort >= 0 && result.widths[result.sort] < 0)) return {};
    return result;
}
}

void Launcher::desktopBuildTable(std::vector<Game>& games) {
    const float scroll = desktop_table_.scroll;
    desktop_table_ = loadColumns(settings_.desktop_columns);
    desktop_table_.scroll = scroll;
    std::vector<Table::Row> rows;
    rows.reserve(games.size());
    for (const auto& game : games) {
        auto& row = rows.emplace_back();
        const auto key = gameKey(game);
        if (const auto it = settings_.desktop_stars.find(key); it != settings_.desktop_stars.end()) row.rating = it->second;
        row.percent = achievementPercent(game);
        row.store = activePlatformName(game);
        row.played = desktopPlayedWhen(game.last_played);
        const auto* info = preview_.find(game);
        row.minutes = gamePlaytime(game, info ? info->playtime_minutes : std::nullopt).value_or(0);
        if (row.minutes) row.hours = formatPlaytime(row.minutes);
        if (desktop_table_.widths[Table::collections] > 0) {
            for (const auto& c : settings_collections_) {
                if (favoriteCollection(c) || pluginCollection(c) || (srmCollectionsHidden() && srmCollection(c)) || !desktopMember(game, c)) continue;
                if (!row.groups.empty()) row.groups += L", ";
                row.groups += c.name;
            }
        }
    }
    const int field = desktop_table_.sort;
    if (field < 0) { desktop_records_ = std::move(rows); return; }
    std::vector<size_t> indices(games.size());
    std::iota(indices.begin(), indices.end(), size_t{});
    std::stable_sort(indices.begin(), indices.end(), [&](size_t i, size_t j) {
        if (field == Table::progress && (rows[i].percent < 0) != (rows[j].percent < 0)) return rows[i].percent >= 0;
        if (desktop_table_.descending) std::swap(i, j);
        const auto& a = rows[i]; const auto& b = rows[j];
        switch (field) {
        case Table::stars: return a.rating < b.rating;
        case Table::progress: return a.percent < b.percent;
        case Table::time: return a.minutes < b.minutes;
        case Table::last: return games[i].last_played < games[j].last_played;
        case Table::installed: return games[i].installed < games[j].installed;
        case Table::collections: return a.groups < b.groups;
        case Table::platform: return a.store < b.store;
        default: return _wcsicmp(games[i].name.c_str(), games[j].name.c_str()) < 0;
        }
    });
    std::vector<Game> ordered;
    ordered.reserve(games.size());
    desktop_records_.reserve(games.size());
    for (const auto i : indices) {
        ordered.push_back(std::move(games[i]));
        desktop_records_.push_back(std::move(rows[i]));
    }
    games = std::move(ordered);
}

bool Launcher::desktopRefreshTableRow(size_t index) {
    if (index >= desktop_records_.size() || index >= cards_.size()) return false;
    auto& row = desktop_records_[index];
    const auto& game = cards_[index].game;
    bool changed = false;
    const int percent = achievementPercent(game);
    if (percent >= 0 && row.percent != percent) {
        row.percent = percent;
        changed = true;
        desktop_table_resort_ |= desktop_table_.sort == Table::progress;
    }
    if (const auto* info = preview_.find(game); info && info->playtime_minutes) {
        const auto minutes = gamePlaytime(game, info->playtime_minutes).value_or(0);
        if (minutes != row.minutes) {
            row.minutes = minutes;
            row.hours = minutes ? formatPlaytime(minutes) : std::wstring{};
            changed = true;
            desktop_table_resort_ |= desktop_table_.sort == Table::time;
        }
    }
    return changed;
}

void Launcher::desktopTableDataArrived(const std::string& key) {
    // The selection may already have moved to another game while this request was in flight.
    if (!desktopActive() || settings_.desktop_view != 4 || key.empty()) return;
    for (size_t i = 0; i < cards_.size(); ++i) {
        if (gameKey(cards_[i].game) != key) continue;
        if (desktopRefreshTableRow(i)) InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    }
}

void Launcher::desktopSaveTable(bool rebuild) {
    const auto& table = desktop_table_;
    std::ostringstream value;
    value << table.sort << ' ' << table.descending;
    for (const int field : table.order) value << ' ' << field << ' ' << table.widths[field];
    settings_.desktop_columns = value.str();
    settings_dirty_ = true;
    settings_edited_ = std::chrono::steady_clock::now();
    if (rebuild) rebuildCards(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::desktopColumnAction(int action) {
    auto& t = desktop_table_;
    if (action == 100) t = {};
    else if (action >= 20) {
        const int position = action % 10, to = position + (action >= 30 ? 1 : -1);
        if (position > 0 && position < Table::count && to > 0 && to < Table::count)
            std::swap(t.order[position], t.order[to]);
    } else if (action > 0 && action < Table::count) {
        t.widths[action] *= -1;
        if (t.sort == action) t.sort = -1;
    }
    desktopSaveTable(true);
}

void Launcher::desktopTableScroll(float delta) {
    const auto layout = desktopLayout();
    const float width = layout.gridRight() - layout.gridLeft();
    desktop_table_.scroll = std::clamp(desktop_table_.offset(width) + delta, 0.f, desktop_table_.limit(width));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::desktopTableDrag(float x) {
    if (GetCapture() != hwnd_ || settings_.desktop_view != 4) { table_drag_ = -1; return false; }
    auto& t = desktop_table_;
    if (table_drag_ == Table::count) {
        const auto l = desktopLayout();
        const float width = l.gridRight() - l.gridLeft();
        t.scroll = std::clamp(table_width_ + (x - table_origin_) * t.total() / std::max(1.f, width - t.pinned(width)), 0.f, t.limit(width));
    } else {
        t.widths[table_drag_] = std::clamp(int(table_width_ + x - table_origin_), 120, 640);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

bool Launcher::desktopTableClick(float x, float y, bool context, bool twice) {
    const auto l = desktopLayout();
    const float left = l.gridLeft(), width = l.gridRight() - left;
    if (x < left || x >= l.gridRight() || y < l.tableTop() || y >= l.height) return false;
    auto& t = desktop_table_;
    const bool header = y < l.gridTop();
    if (context && !header) return false;
    const auto drag = [&](int id, float start) {
        table_drag_ = id; table_origin_ = x; table_width_ = start; SetCapture(hwnd_);
    };
    const float pinned = t.pinned(width);
    if (!context && header && y >= l.gridTop() - 12 && x >= left + pinned && t.limit(width) > 0) {
        const float pos = (x - left - pinned) * t.total() / (width - pinned);
        const float offset = t.offset(width);
        if (pos < offset || pos > offset + width - pinned) desktopTableScroll(pos - offset - (width - pinned) / 2);
        drag(Table::count, t.offset(width));
        return true;
    }
    float start = left;
    for (int position = 0; position < Table::count; ++position) {
        const int field = t.order[position];
        if (t.widths[field] < 0) continue;
        const float end = start + (field ? float(t.widths[field]) : pinned);
        if (x >= start && x < end) {
            if (header) {
                if (context || (field == 0 && x < left + 36)) {
                    Menu menu; menu.kind = Menu::Kind::view; menu.x = x; menu.y = y;
                    auto add = [&](const wchar_t* name, int value, bool checked = false) {
                        auto& item = menu.items.emplace_back(); item.action = Action::table_column;
                        item.label = name; item.value = value; item.checked = checked;
                    };
                    if (position > 1) add(tr(L"Przesuń w lewo"), 20 + position);
                    if (position > 0 && position < Table::count - 1) add(tr(L"Przesuń w prawo"), 30 + position);
                    for (int id : t.order) if (id) add(Table::label(id), id, t.widths[id] > 0);
                    add(tr(L"Przywróć kolumny"), 100);
                    desktop_menu_ = std::move(menu);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                } else if (end - x <= 9) drag(field, end - start);
                else if (!twice) {
                    t.descending = t.sort == field ? !t.descending :
                        field == Table::stars || field == Table::progress || field == Table::time || field == Table::last;
                    t.sort = field;
                    desktopSaveTable(true);
                    desktop_scroll_ = desktop_scroll_target_ = 0;
                }
                return true;
            }
            if (field != Table::stars || x < start + 7 || x >= start + 107) return false;
            const int index = l.hitCard(cards_.size(), desktop_scroll_, x, y);
            if (index < 0 || twice || size_t(index) >= desktop_records_.size()) return true;
            desktopFocus(index, false);
            const auto key = gameKey(cards_[index].game);
            const int stars = 1 + int((x - start - 7) / 20);
            auto& current = desktop_records_[index].rating;
            if (current == stars) { settings_.desktop_stars.erase(key); current = 0; }
            else settings_.desktop_stars[key] = current = stars;
            desktopSaveTable(t.sort == Table::stars);
            return true;
        }
        start = end - (field == 0 ? t.offset(width) : 0);
    }
    return header;
}
