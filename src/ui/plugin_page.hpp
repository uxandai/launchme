#pragma once
#include "../plugins/json.hpp"
#include "../platform/text_encoding.hpp"
#include "grid_columns.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace plugin_ui {
struct Row {
    std::wstring title, subtitle, uri;
    std::string game_key;
    bool heading = false;
    float top = 0;
    float extent = 0;
    std::string command;
    bool enabled = true;
    bool input = false;
    std::string download_id;
    bool tile = false;
    int column = 0;
    std::string id;
    std::string image;
    uint32_t tone = 0;
    std::wstring badge;
    bool badge_strong = false;
    bool busy = false;
    std::wstring artwork_name, platform;
    std::wstring meta; // Optional right-aligned count/badge on section headings.
    bool actionable() const { return enabled && (input || !uri.empty() || !command.empty()); }
    bool hasSubtitle() const { return !subtitle.empty() && subtitle != title; }
    float height() const { return extent ? extent : input ? 72.0f : heading ? 54.0f : !download_id.empty() ? 128.0f : !game_key.empty() ? 92.0f : hasSubtitle() ? 86.0f : 68.0f; }
};

struct FilterItem {
    std::wstring title, subtitle;
    std::string command;
    bool checked = false;
    bool enabled = true;
};

struct FilterGroup {
    std::wstring title;
    std::vector<FilterItem> items;
};

// Top-bar focus IDs (negative; >= 0 are page rows).
inline constexpr int focus_back = -1;
inline constexpr int focus_filters = -3;
inline constexpr int focus_search_btn = -4;
inline constexpr int focus_refresh = -5;
inline constexpr int focus_settings = -6;

constexpr size_t query_limit = 100;

struct Page {
    std::string plugin;
    std::wstring title, status;
    std::vector<Row> rows;
    std::wstring filter_label;
    int filter_count = 0;
    std::vector<FilterGroup> filter_groups;
    std::string refresh_command;
    bool loading = false;
    bool has_settings = false;
    bool search_open = false;
    bool menu_open = false;
    int menu_group = 0;
    int menu_row = 0;
    int focus = -1;
    float scroll = 0, total = 0;
    std::wstring query;
    std::string back_command;
    uint32_t refresh = 0;
    bool dialog = false;

    bool hasSearch() const { return !rows.empty() && rows.front().input; }
    bool hasFilters() const { return !filter_groups.empty(); }
    bool hasRefresh() const { return !refresh_command.empty(); }
    bool subpage() const { return !dialog && !back_command.empty(); }
    bool typing() const { return focus == 0 && hasSearch(); }
    bool showSearchBar() const { return !dialog && hasSearch() && (search_open || !query.empty() || typing()); }

    std::vector<int> barButtons() const {
        std::vector<int> out{focus_back};
        if (hasFilters()) out.push_back(focus_filters);
        if (hasSearch()) out.push_back(focus_search_btn);
        if (hasRefresh()) out.push_back(focus_refresh);
        if (has_settings) out.push_back(focus_settings);
        return out;
    }

    static constexpr float tile_gap = 22, tile_caption = 66, tile_minimum = 280;
    bool tiled = false;
    int columns = 0;
    float tile_width = 0, tile_height = 0, arranged_width = 0;

    void arrange(float width, float minimum = tile_minimum) {
        if (!tiled || width <= 0 || width == arranged_width) return;
        arranged_width = width;
        columns = std::max(2, static_cast<int>((width + tile_gap) / (minimum + tile_gap)));
        tile_width = std::floor((width - tile_gap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
        tile_height = std::round(tile_width * 9.0f / 16.0f);
        total = 0;
        int column = 0;
        float line = 0;
        bool had_section = false;
        for (auto& row : rows) {
            if (!row.tile) {
                column = 0;
                if (row.heading && had_section) total += 26.0f; // Generous breathing room between sections.
                if (row.heading) had_section = true;
                row.top = total;
                total += row.height();
                continue;
            }
            if (column == 0) { line = total; total += tile_height + tile_caption + tile_gap; }
            row.top = line; row.column = column; row.extent = tile_height + tile_caption + tile_gap;
            column = (column + 1) % columns;
        }
    }

    int step(int dx, int dy) const {
        const int count = static_cast<int>(rows.size());
        if (focus < 0 || focus >= count) return dx > 0 || dy > 0 ? next(1) : focus_back;
        const auto& from = rows[static_cast<size_t>(focus)];
        if (dx) {
            const int beside = focus + (dx < 0 ? -1 : 1);
            if (from.tile && beside >= 0 && beside < count && rows[static_cast<size_t>(beside)].tile &&
                rows[static_cast<size_t>(beside)].top == from.top && rows[static_cast<size_t>(beside)].actionable()) return beside;
            return dx < 0 && (!from.tile || from.column == 0) ? focus_back : focus;
        }
        if (!dy) return focus;
        const int direction = dy < 0 ? -1 : 1;
        int line = -1;
        for (int i = focus + direction; i >= 0 && i < count; i += direction) {
            if (rows[static_cast<size_t>(i)].input && !showSearchBar()) continue;
            if (rows[static_cast<size_t>(i)].actionable() && rows[static_cast<size_t>(i)].top != from.top) { line = i; break; }
        }
        if (line < 0) return direction < 0 ? focus_back : focus;
        if (!rows[static_cast<size_t>(line)].tile) return line;
        int best = line;
        for (int i = line; i >= 0 && i < count && rows[static_cast<size_t>(i)].tile && rows[static_cast<size_t>(i)].top == rows[static_cast<size_t>(line)].top; i += direction)
            if (rows[static_cast<size_t>(i)].actionable() &&
                std::abs(rows[static_cast<size_t>(i)].column - from.column) < std::abs(rows[static_cast<size_t>(best)].column - from.column)) best = i;
        return best;
    }

    void asDrawer() {
        total = 0;
        for (auto& row : rows) {
            row.extent = row.input ? 60.0f : row.heading ? 44.0f : (!row.game_key.empty() || !row.download_id.empty()) ? 80.0f : row.hasSubtitle() ? 78.0f : 54.0f;
            row.top = total;
            total += row.height();
        }
    }

    int next(int direction) const {
        const int start = focus < 0 ? (direction > 0 ? 0 : -1) : focus + direction;
        for (int i = start; i >= 0 && i < static_cast<int>(rows.size()); i += direction) {
            if (rows[static_cast<size_t>(i)].input && !showSearchBar()) continue;
            if (rows[static_cast<size_t>(i)].actionable()) return i;
        }
        return direction < 0 ? focus_back : focus;
    }
};

struct Layout {
    float width, height;
    bool drawer;
    bool dialog;
    float search_unfold;
    float top, left;

    Layout(float width, float height, bool drawer = false, bool dialog = false, float search_unfold = 0.0f)
        : width(width), height(height), drawer(drawer), dialog(dialog && !drawer),
          search_unfold((!drawer && !dialog) ? std::clamp(search_unfold, 0.0f, 1.0f) : 0.0f),
          top(drawer ? 112.0f : (164.0f + this->search_unfold * 76.0f)), left(drawer ? 24.0f : grid_layout::left(width, 0)) {
        if (this->dialog) { left = (width - std::min(1000.0f, width - 80)) * 0.5f + 32; top = panelTop() + 136; }
    }
    Layout(float width, float height, bool drawer, bool dialog, bool search_open)
        : Layout(width, height, drawer, dialog, search_open ? 1.0f : 0.0f) {}

    // Two-band store header:
    //   Band 1 (y = 31..79):  Back circle on left + centered Store Tabs strip (library_tabs::top = 34).
    //   Band 2 (y = 98..146): Big bold white Store Title on left + right-aligned icon toolbar.
    //   Band 3 (y = 162..220): Animated 58px search pill (when unfolded).
    static constexpr float tabs_drop = 0;
    static float columnLeft(float width) { return grid_layout::left(width, 0); }
    static constexpr float status_top = 152;
    static constexpr float header_top = 98.0f;
    static constexpr float header_height = 48.0f;
    float fieldTop() const { return 162.0f; }

    struct Box {
        float left, top, right, bottom;
        bool contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
    };

    Box field() const { return {left, fieldTop(), width - left, fieldTop() + 58.0f}; }
    Box fieldClear() const { const auto f = field(); return {f.right - 54.0f, f.top, f.right, f.bottom}; }
    bool framed() const { return !drawer && !dialog; }
    static Box backBox(float width) { const float l = columnLeft(width); return {l, 31, l + 48, 79}; }
    static Box storeSettingsBox(float width) { const float l = columnLeft(width); return {width - l - 46.0f, header_top + 1.0f, width - l, header_top + 47.0f}; }
    float panelTop() const { return std::max(32.0f, (height - 640) * 0.5f); }
    float bottom() const { return dialog ? std::min(height - 40, panelTop() + 640) - 24 : height - (drawer ? 16 : 36); }
    float backLeft() const { return dialog ? left : drawer ? 24.0f : left; }
    float backTop() const { return dialog ? panelTop() + 24 : drawer ? 38.0f : 31.0f; }
    float maxScroll(const Page& page) const { return std::max(0.0f, page.total - (bottom() - top)); }
    float rowTop(const Page& page, size_t i) const { return top + page.rows[i].top - page.scroll; }

    bool back(float x, float y) const { const float size = drawer ? 36.0f : 48.0f; return x >= backLeft() && x < backLeft() + size && y >= backTop() && y < backTop() + size; }

    // Band 2 right-aligned controls (46px tall glass circles/pills, plenty of room beside the store title):
    // [Filters pill] [Search] [Refresh] [Settings]
    Box topButton(const Page& page, int id) const {
        if (!framed()) return {0, 0, 0, 0};
        if (id == focus_back) {
            if (page.subpage()) return {left, 44.0f, left + 48.0f, 92.0f}; // Prominent Back beside title (like Settings / Downloads).
            return {backLeft(), backTop(), backLeft() + 48.0f, backTop() + 48.0f};
        }
        float right = width - left;
        const float t = (page.subpage() ? 45.0f : header_top + 1.0f), b = t + 46.0f, gap = 10.0f;
        if (page.has_settings) {
            Box r{right - 46.0f, t, right, b};
            if (id == focus_settings) return r;
            right = r.left - gap;
        }
        if (page.hasRefresh()) {
            Box r{right - 46.0f, t, right, b};
            if (id == focus_refresh) return r;
            right = r.left - gap;
        }
        if (page.hasSearch()) {
            Box r{right - 46.0f, t, right, b};
            if (id == focus_search_btn) return r;
            right = r.left - gap;
        }
        if (page.hasFilters()) {
            const float fw = std::clamp(132.0f + static_cast<float>(page.filter_label.size()) * 8.5f + (page.filter_count > 0 ? 28.0f : 0.0f), 152.0f, 260.0f);
            Box r{right - fw, t, right, b};
            if (id == focus_filters) return r;
        }
        return {0, 0, 0, 0};
    }

    float titleRight(const Page& page) const {
        if (!framed()) return width - left;
        float r = width - left;
        for (int id : page.barButtons()) {
            if (id == focus_back) continue;
            const auto b = topButton(page, id);
            if (b.left > 0) r = std::min(r, b.left - 20.0f);
        }
        return r;
    }

    int hitTopBar(const Page& page, float x, float y) const {
        if (framed() && topButton(page, focus_back).contains(x, y)) return focus_back;
        if (!framed() && back(x, y)) return focus_back;
        if (!framed()) return -2;
        for (int id : page.barButtons()) {
            if (id == focus_back) continue;
            if (topButton(page, id).contains(x, y)) return id;
        }
        return -2;
    }

    static constexpr float filter_col_w = 276.0f, filter_col_gap = 12.0f, filter_head_h = 38.0f, filter_row_h = 48.0f;
    Box filterMenuBox(const Page& page) const {
        const size_t cols = std::clamp<size_t>(page.filter_groups.size(), 1, 2);
        size_t max_items = 0;
        for (size_t c = 0; c < cols; ++c) max_items = std::max(max_items, page.filter_groups[c].items.size());
        const float w = static_cast<float>(cols) * filter_col_w + static_cast<float>(cols - 1) * filter_col_gap + 24.0f;
        const float h = 20.0f + filter_head_h + static_cast<float>(max_items) * filter_row_h;
        const auto anchor = topButton(page, focus_filters);
        const float right = std::min(width - left, std::max(anchor.right, left + w));
        return {right - w, anchor.bottom + 10.0f, right, anchor.bottom + 10.0f + h};
    }

    Box filterItemBox(const Page& page, size_t group, size_t item) const {
        const auto m = filterMenuBox(page);
        const float col_l = m.left + 12.0f + static_cast<float>(group) * (filter_col_w + filter_col_gap);
        const float y = m.top + 10.0f + filter_head_h + static_cast<float>(item) * filter_row_h;
        return {col_l, y + 2.0f, col_l + filter_col_w, y + filter_row_h - 2.0f};
    }

    bool filterMenuHit(const Page& page, float x, float y, int& out_group, int& out_item) const {
        if (!page.menu_open || !page.hasFilters()) return false;
        const size_t cols = std::min<size_t>(page.filter_groups.size(), 2);
        for (size_t g = 0; g < cols; ++g) {
            for (size_t i = 0; i < page.filter_groups[g].items.size(); ++i) {
                if (page.filter_groups[g].items[i].enabled && filterItemBox(page, g, i).contains(x, y)) {
                    out_group = static_cast<int>(g);
                    out_item = static_cast<int>(i);
                    return true;
                }
            }
        }
        return false;
    }

    int hit(const Page& page, float x, float y) const {
        if (framed() && search_unfold > 0.5f && field().contains(x, y)) return 0;
        if (x < left || x >= width - left || y < top || y >= bottom()) return -2;
        for (size_t i = 0; i < page.rows.size(); ++i) {
            if (page.rows[i].input && framed()) continue;
            if (!page.rows[i].actionable()) continue;
            if (page.rows[i].tile) { if (tile(page, i).contains(x, y)) return static_cast<int>(i); continue; }
            if (y >= rowTop(page, i) && y < rowTop(page, i) + page.rows[i].height() - 6) return static_cast<int>(i);
        }
        return -2;
    }

    Box tile(const Page& page, size_t i) const {
        const float x = left + static_cast<float>(page.rows[i].column) * (page.tile_width + Page::tile_gap), y = rowTop(page, i);
        return {x, y, x + page.tile_width, y + page.tile_height + Page::tile_caption};
    }

    float contentWidth() const { return width - 2 * left; }
};

inline bool validCommand(std::string_view command) {
    return command.size() <= 64 && std::all_of(command.begin(), command.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    });
}

inline Page parse(const json::Value& input, std::string plugin) {
    using namespace plugins::wire;
    Page page; page.plugin = std::move(plugin);
    if (const auto* dialog = input.get("dialog")) {
        if (dialog->type != json::Value::Type::boolean) throw std::runtime_error("Invalid plugin dialog");
        page.dialog = dialog->flag;
    }
    if (const auto* tiled = input.get("tiled")) {
        if (tiled->type != json::Value::Type::boolean) throw std::runtime_error("Invalid plugin tiled flag");
        page.tiled = tiled->flag && !page.dialog;
    }
    if (const auto* loading = input.get("loading")) {
        if (loading->type != json::Value::Type::boolean) throw std::runtime_error("Invalid plugin loading flag");
        page.loading = loading->flag;
    }
    if (const auto* rcmd = input.get("refreshCommand")) {
        page.refresh_command = rcmd->stringOr();
        if (page.refresh_command.empty() || !validCommand(page.refresh_command)) throw std::runtime_error("Invalid plugin refreshCommand");
    }
    page.title = text_encoding::wide(text(input, "title")); page.status = text_encoding::wide(text(input, "status"));
    const auto& sections = field(input, "sections");
    if (page.title.empty() || page.title.size() > 256 || page.status.size() > 1024 || sections.type != json::Value::Type::array || sections.elements.size() > 8)
        throw std::runtime_error("Invalid plugin page");
    const auto add = [&](Row row) { row.top = page.total; page.total += row.height(); page.rows.push_back(std::move(row)); };
    if (const auto* back = input.get("back")) {
        page.back_command = back->stringOr();
        if (page.back_command.empty() || !validCommand(page.back_command)) throw std::runtime_error("Invalid plugin page back command");
    }
    if (const auto* refresh = input.get("refresh")) {
        if (refresh->type != json::Value::Type::number || refresh->numeric < 1 || refresh->numeric > 60 || std::floor(refresh->numeric) != refresh->numeric)
            throw std::runtime_error("Invalid plugin page refresh");
        page.refresh = static_cast<uint32_t>(refresh->numeric);
    }
    if (const auto* filters = input.get("filters")) {
        if (filters->type != json::Value::Type::object) throw std::runtime_error("Invalid plugin filters");
        page.filter_label = text_encoding::wide(text(*filters, "label"));
        if (page.filter_label.size() > 64) throw std::runtime_error("Invalid filter label");
        if (const auto* cnt = filters->get("activeCount"); cnt && cnt->type == json::Value::Type::number)
            page.filter_count = std::clamp(static_cast<int>(cnt->numeric), 0, 99);
        const auto& groups = field(*filters, "groups");
        if (groups.type != json::Value::Type::array || groups.elements.size() > 2) throw std::runtime_error("Invalid filter groups");
        for (const auto& g : groups.elements) {
            FilterGroup fg;
            fg.title = text_encoding::wide(text(g, "title"));
            const auto& items = field(g, "items");
            if (items.type != json::Value::Type::array || items.elements.size() > 16) throw std::runtime_error("Invalid filter items");
            for (const auto& it : items.elements) {
                FilterItem fi{text_encoding::wide(text(it, "title")), text_encoding::wide(text(it, "subtitle")), text(it, "command"), false, true};
                if (const auto* ch = it.get("checked"); ch && ch->type == json::Value::Type::boolean) fi.checked = ch->flag;
                if (const auto* en = it.get("enabled"); en && en->type == json::Value::Type::boolean) fi.enabled = en->flag;
                if (fi.title.empty() || fi.title.size() > 256 || fi.command.empty() || !validCommand(fi.command))
                    throw std::runtime_error("Invalid filter item");
                fg.items.push_back(std::move(fi));
            }
            if (!fg.items.empty()) page.filter_groups.push_back(std::move(fg));
        }
    } else if (const auto* menu = input.get("menu")) {
        if (menu->type != json::Value::Type::array || menu->elements.size() > 16) throw std::runtime_error("Invalid plugin page menu");
        FilterGroup fg;
        fg.title = L"Opcje";
        for (const auto& item : menu->elements) {
            FilterItem fi{text_encoding::wide(text(item, "title")), text_encoding::wide(text(item, "subtitle")), text(item, "command"), false, true};
            if (const auto* en = item.get("enabled"); en && en->type == json::Value::Type::boolean) fi.enabled = en->flag;
            if (fi.title.empty() || fi.title.size() > 256 || fi.command.empty() || !validCommand(fi.command))
                throw std::runtime_error("Invalid plugin page menu item");
            fg.items.push_back(std::move(fi));
        }
        if (!fg.items.empty()) {
            page.filter_label = L"Opcje";
            page.filter_groups.push_back(std::move(fg));
        }
    }
    if (const auto* search = input.get("search")) {
        Row row; row.input = true;
        row.command = text(*search, "command"); row.title = text_encoding::wide(text(*search, "placeholder"));
        if (!page.dialog) row.extent = 0.001f;
        page.query = text_encoding::wide(text(*search, "query"));
        if (!page.query.empty()) page.search_open = true;
        if (search->type != json::Value::Type::object || row.command.empty() || !validCommand(row.command) || row.title.size() > 256 ||
            page.query.size() > query_limit || page.query.find_first_of(std::wstring(L"\0\r\n", 3)) != page.query.npos)
            throw std::runtime_error("Invalid plugin page search");
        add(std::move(row));
    }
    bool had_section = false;
    for (const auto& section : sections.elements) {
        const auto title = text_encoding::wide(text(section, "title"));
        const auto meta = text_encoding::wide(text(section, "meta"));
        if (title.size() > 256 || meta.size() > 64) throw std::runtime_error("Invalid section title");
        if (had_section && !page.tiled) page.total += 28.0f; // Clear visual separation between grouped Settings-style card blocks.
        had_section = true;
        Row hdr{title, {}, {}, {}, true};
        hdr.meta = meta;
        add(std::move(hdr));
        const auto& items = field(section, "items");
        if (items.type != json::Value::Type::array || items.elements.size() + page.rows.size() > 4000) throw std::runtime_error("Plugin page exceeds limit");
        if (items.elements.empty()) {
            const auto empty_msg = text_encoding::wide(text(section, "empty"));
            if (!empty_msg.empty()) {
                Row empty_row{empty_msg, {}, {}, {}, false};
                empty_row.enabled = false;
                add(std::move(empty_row));
            }
        }
        for (const auto& item : items.elements) {
            Row row{text_encoding::wide(text(item, "title")), text_encoding::wide(text(item, "subtitle")), text_encoding::wide(text(item, "uri")), text(item, "gameKey")};
            row.command = text(item, "command");
            if (item.get("downloadId")) {
                row.download_id = text(item, "downloadId");
                if (row.download_id.empty() || !validCommand(row.download_id) || item.get("gameKey")) throw std::runtime_error("Invalid download artwork reference");
            }
            if ((item.get("command") && row.command.empty()) || (item.get("uri") && row.uri.empty()) ||
                (item.get("command") && item.get("uri"))) throw std::runtime_error("Invalid plugin page action");
            if (const auto* enabled = item.get("enabled")) {
                if (enabled->type != json::Value::Type::boolean) throw std::runtime_error("Invalid item enabled flag");
                row.enabled = enabled->flag;
            }
            if (const auto* tile = item.get("tile")) {
                if (tile->type != json::Value::Type::boolean) throw std::runtime_error("Invalid item tile flag");
                row.tile = tile->flag && page.tiled;
            }
            if (const auto* badge = item.get("badge")) {
                if (badge->type != json::Value::Type::string || badge->text.size() > 64) throw std::runtime_error("Invalid item badge");
                row.badge = text_encoding::wide(badge->text);
            }
            if (const auto* strong = item.get("badgeStrong")) {
                if (strong->type != json::Value::Type::boolean) throw std::runtime_error("Invalid item badgeStrong flag");
                row.badge_strong = strong->flag;
            }
            if (const auto* busy = item.get("busy")) {
                if (busy->type != json::Value::Type::boolean) throw std::runtime_error("Invalid item busy flag");
                row.busy = busy->flag;
            }
            if (const auto* tone = item.get("tone")) {
                if (tone->type != json::Value::Type::number || tone->numeric < 0 || tone->numeric > 0xFFFFFF) throw std::runtime_error("Invalid item tone");
                row.tone = static_cast<uint32_t>(tone->numeric);
            }
            if (const auto* art = item.get("artworkName")) {
                if (art->type != json::Value::Type::string || art->text.size() > 256) throw std::runtime_error("Invalid item artworkName");
                row.artwork_name = text_encoding::wide(art->text);
            }
            if (const auto* plat = item.get("platform")) {
                if (plat->type != json::Value::Type::string || plat->text.size() > 64) throw std::runtime_error("Invalid item platform");
                row.platform = text_encoding::wide(plat->text);
            }
            const bool valid_uri = row.uri.empty() || ((row.uri.starts_with(L"https://") || row.uri.starts_with(L"http://")) &&
                row.uri.find_first_of(std::wstring(L"\0\r\n\" ", 5)) == row.uri.npos);
            if (row.title.empty() || row.title.size() > 512 || row.subtitle.size() > 1024 || row.uri.size() > 2048 ||
                !valid_uri || !validCommand(row.command) || (!row.uri.empty() && !row.command.empty()))
                throw std::runtime_error("Invalid plugin page item");
            add(std::move(row));
        }
    }
    page.focus = page.next(1);
    if (page.typing()) { const int first = page.next(1); if (first != page.focus) page.focus = first; }
    return page;
}
}
