#include "renderer.hpp"
#include "desktop_render_internal.hpp"

using namespace desktop_ui;
using namespace desktop_draw;

void Renderer::drawDesktopTable(const Layout& l, const View& view) {
    const auto& t = *view.table;
    const float left = l.gridLeft(), right = l.gridRight(), width = right - left, top = l.tableTop();
    const float pinned = t.pinned(width), split = left + pinned, offset = t.offset(width);
    const auto band = [&](float x, float y, float w, float h, D2D1_COLOR_F color) {
        brush(color);
        target_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), solid_.Get());
    };
    desktopFill({left, top, right, top + 34}, 6, gray(1, .055f));
    desktopGlyph(glyph::list, left + 18, top + 17, 15, palette::text());
    auto columns = [&](auto drawCell) {
        drawCell(0, left, pinned);
        target_->PushAxisAlignedClip(D2D1::RectF(split, top, right, l.height), D2D1_ANTIALIAS_MODE_ALIASED);
        float x = split - offset;
        for (const int field : t.order) {
            if (!field || t.widths[field] < 0) continue;
            const float w = static_cast<float>(t.widths[field]);
            if (x + w > split && x < right) drawCell(field, x, w);
            x += w;
        }
        target_->PopAxisAlignedClip();
    };
    columns([&](int f, float x, float w) {
        const float gap = f == 0 ? 36.f : 10.f;
        const bool current = t.sort == f;
        textLine(Table::label(f), x + gap, top + 17, w - gap - 24, desktop_strong_font_.Get(), current ? uiAccent(1) : palette::text());
        if (current) textLine(t.descending ? L"↓" : L"↑", x + w - 22, top + 17, 16, desktop_font_.Get(), uiAccent(1));
        band(x + w - 5, top + 8, 1, 18, gray(1, .22f));
    });
    if (t.limit(width) > 0) {
        const float scale = (width - pinned) / t.total();
        band(split, top + 38, width - pinned, 4, gray(1, .09f));
        desktopFill({split + offset * scale, top + 37, split + (offset + width - pinned) * scale, top + 43}, 3, gray(1, .42f));
    }
    if (!cards_ || !view.records) return;
    target_->PushAxisAlignedClip(D2D1::RectF(left, l.gridTop(), right, l.height), D2D1_ANTIALIAS_MODE_ALIASED);
    const auto [first, end] = l.visibleRange(std::min(view.records->size(), cards_->size()), view.scroll);
    for (size_t i = first; i < end; ++i) {
        const auto row = l.poster(i, view.scroll);
        const auto& game = (*cards_)[i].game;
        const auto& data = (*view.records)[i];
        const float cy = (row.top + row.bottom) / 2;
        const bool marked = i < view.marked.size() && view.marked[i];
        const float hover = i < view.card_hover.size() ? view.card_hover[i] : 0;
        if (i == selected_ || marked) desktopFill(row, 5, uiAccent(marked ? .25f : .15f));
        else desktopFill(row, 5, gray(1, (i % 2 ? .024f : 0.f) + .05f * hover));
        if (i == selected_ && view.keyboard && view.zone == 1) desktopStroke(row, 5, uiAccent(1), 1);
        if (marked) desktopGlyph(glyph::check, left + 14, cy, 12, uiAccent(1));
        columns([&](int f, float x, float w) {
            const auto ink = palette::text();
            if (f == Table::title) {
                textLine(game.name, x + 26, cy, w - 37, desktop_strong_font_.Get(), ink);
                return;
            }
            if (f == Table::stars) {
                for (int j = 0; j < 5; ++j)
                    desktopGlyph(j < data.rating ? glyph::star_fill : glyph::star, x + 17 + 20 * j, cy, 15,
                        j < data.rating ? D2D1::ColorF(.95f, .68f, .19f) : palette::muted());
                return;
            }
            std::wstring value;
            switch (f) {
            case Table::progress:
                if (data.percent >= 0) {
                    const float length = w - 74;
                    band(x + 10, cy - 2, length, 4, gray(1, .13f));
                    if (data.percent > 0) band(x + 10, cy - 2, length * data.percent / 100.f, 4, uiAccent(1));
                    textLine(std::to_wstring(data.percent) + L"%", x + w - 54, cy, 52, desktop_font_.Get(), ink);
                    return;
                }
                break;
            case Table::collections: value = data.groups; break;
            case Table::platform: value = data.store; break;
            case Table::time: value = data.hours; break;
            case Table::last: value = data.played; break;
            case Table::installed: value = game.installed ? tr(L"Zainstalowana") : tr(L"Niezainstalowana"); break;
            }
            textLine(value.empty() ? L"—" : value, x + 10, cy, w - 19, desktop_font_.Get(), value.empty() ? palette::muted() : ink);
        });
    }
    band(split - 1, l.gridTop(), 1, l.height - l.gridTop(), gray(1, .09f));
    target_->PopAxisAlignedClip();
}
