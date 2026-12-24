// Katalog's list of collections, stores and consoles, left of the games (catalog_layout.hpp).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "catalog_layout.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;

void Renderer::drawCatalog() {
    if (!context_ || !context_->catalog_shown || context_->catalog.empty()) return;
    using namespace palette;
    const auto& entries = context_->catalog;
    const catalog_layout::Layout list{viewport_.height, entries};
    const float scroll = context_->catalog_scroll;
    const auto box = [](const settings_ui::Rect& r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); };
    target_->PushAxisAlignedClip(D2D1::RectF(0, catalog_layout::top - 8, catalog_layout::left + catalog_layout::width + 14, list.bottom()), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // The shown one: a glass row; the focus: the white button gliding over the list.
    const int focus = context_->catalog_focus, active = context_->catalog_active;
    if (active >= 0) {
        brush(gray(1, focus >= 0 ? 0.09f : 0.15f));
        target_->FillRoundedRectangle(pill(box(list.box(active, scroll))), solid_.Get());
    }
    const float glide = context_->catalog_glide.value_or(static_cast<float>(std::max(focus, 0)));
    auto dark = gray(0.05f);
    if (focus >= 0) {
        const float y = catalog_layout::top + list.offset(glide) - scroll;
        dark = drawButton(D2D1::RectF(catalog_layout::left, y, catalog_layout::left + catalog_layout::width, y + catalog_layout::row), 1, 1, false);
    }
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        const auto& entry = entries[static_cast<size_t>(i)];
        const auto r = list.box(i, scroll);
        if (r.top - catalog_layout::heading > list.bottom() || r.bottom < catalog_layout::top - 8) continue;
        if (!entry.heading.empty())
            textLine(entry.heading, r.left + 14, r.top - 15, catalog_layout::width - 28, friend_status_font_.Get(), muted(0.9f));
        const float lit = focus >= 0 ? std::clamp(1.0f - std::abs(static_cast<float>(i) - glide), 0.0f, 1.0f) : 0.0f;
        const bool here = i == active, hover = i == context_->catalog_hover;
        if (hover && !here && lit < 0.5f) { brush(gray(1, 0.06f)); target_->FillRoundedRectangle(pill(box(r)), solid_.Get()); }
        const auto light = gray(here || hover ? 0.97f : 0.78f);
        const auto ink = D2D1::ColorF(std::lerp(light.r, dark.r, lit), std::lerp(light.g, dark.g, lit), std::lerp(light.b, dark.b, lit), std::lerp(light.a, dark.a, lit));
        const float cy = (r.top + r.bottom) * 0.5f, icon_x = r.left + 28;
        const bool own = entry.kind == catalog_layout::Kind::category && !entry.id.empty() &&
            drawCollectionLogo(text_encoding::wide("collection:" + entry.id), D2D1::RectF(icon_x - 14, cy - 12, icon_x + 14, cy + 12), 1);
        if (!own && !desktopBrand(entry.brand, icon_x, cy, 20, ink)) desktopGlyph(entry.icon, icon_x, cy, 18, ink);
        const auto count = std::to_wstring(entry.count);
        const float count_w = std::ceil(textAdvance(count, friend_status_font_.Get())) + 4;
        textLine(count, r.right - 16 - count_w, cy, count_w, friend_status_font_.Get(), D2D1::ColorF(ink.r, ink.g, ink.b, ink.a * 0.62f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        textLine(entry.title, r.left + 52, cy, r.right - 16 - count_w - 10 - (r.left + 52), menu_font_.Get(), ink);
    }
    target_->PopAxisAlignedClip();
    if (list.maxScroll() > 1 && (focus >= 0 || context_->catalog_hover >= 0))
        draw(ui::Scrollbar{.x = catalog_layout::left + catalog_layout::width + 8, .top = catalog_layout::top, .bottom = list.bottom(), .offset = scroll, .range = list.maxScroll()});
}
