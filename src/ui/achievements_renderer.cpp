// Szczegóły → Osiągnięcia over the details screen (src/app/achievements.cpp).
#include "renderer.hpp"
#include "renderer_internal.hpp"

#include <algorithm>

namespace {
using palette::gray;
using render_detail::box;
}

void Renderer::drawAchievements() {
    const auto& state = *context_->achievements;
    const float width = viewport_.width, height = viewport_.height;
    const achievements_ui::Layout layout{width, height};
    const float ease = modalEntrance(2, 0.18f);
    // Frosted backdrop over the game's blurred art (works over both Szczegóły and PSfive).
    drawFrostedBackdrop(0.88f * ease);
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    const bool fading = ease < 0.999f;
    target_->SetTransform(D2D1::Matrix3x2F::Translation(0, 18.0f * (1.0f - ease)) * base);
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
    struct Restore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F base; ~Restore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(base); } } restore{this, fading, base};

    const auto back = layout.back();
    // Back: a glass circle with a back arrow, white while it has the focus (Up from the first row).
    const auto circle = backCircle(back.left, back.top, back.right, back.bottom);
    const float back_hv = smoothHover(0x7810u, state.hover_back && !state.card);
    drawBackArrow(circle, drawButton(circle, state.selected < 0 ? 1.0f : back_hv * 0.45f, 1, false, back_hv > 0.01f));
    const float left = layout.left(), right = layout.right();
    textLine(tr(L"Osiągnięcia"), back.right + 22, (back.top + back.bottom) * 0.5f, right - back.right - 22, settings_heading_font_.Get(), gray(0.96f));
    // Game, count and progress.
    const float header = layout.panel().top();
    std::wstring about = state.source.empty() ? state.title : state.title + L" · " + state.source;
    if (state.kept) about += L" · " + (tr(L"Zachowane przez Launchme: ") + std::to_wstring(state.kept));
    textLine(about, left, header + 14, right - left - 260, menu_font_.Get(), gray(0.72f));
    if (state.total) {
        const bool platinum = state.unlocked >= state.total;
        const std::wstring count = std::to_wstring(state.unlocked) + L" / " + std::to_wstring(state.total) +
                                   L"  (" + std::to_wstring(state.unlocked * 100 / state.total) + L"%)";
        textLine(count, right - 250, header + 14, 250, menu_font_.Get(), platinum ? D2D1::ColorF(0.98f, 0.84f, 0.42f) : gray(0.95f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        const float target_share = static_cast<float>(state.unlocked) / state.total;
        const float share = ringReveal(static_cast<uint32_t>(state.total * 10007u + state.unlocked * 31u + 900u), target_share);
        brush(gray(1, 0.12f));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, header + 44, right, header + 50), 3, 3), solid_.Get());
        if (share > 0) {
            brush(platinum ? palette::gold() : uiAccent());
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, header + 44, left + (right - left) * share, header + 50), 3, 3), solid_.Get());
        }
    }
    if (!state.all_items.empty()) {
        for (int f = 0; f < achievements_ui::filter_count; ++f) {
            const auto pill = layout.filterPill(f);
            const auto filter = static_cast<achievements_ui::Filter>(f);
            const bool active = state.filter == filter;
            const bool rare_tab = filter == achievements_ui::Filter::rare;
            const float hv = smoothHover(0x7800u + static_cast<uint32_t>(f), state.hover_filter == f && !state.card);
            draw(ui::Pick{.r = pill, .text = achievements_ui::filterLabel(filter), .selected = active, .hover = hv, .tone = rare_tab ? ui::Tone::gold : ui::Tone::accent});
        }
    }
    const bool fetching = state.items.empty() && state.all_items.empty() && state.loading;
    const auto [outline, list] = listWait(0x7830u, fetching);
    if (outline > 0) // The list's outline until it is here.
        for (size_t i = 0; layout.row(i, 0).top < layout.bottom() - layout.row_height * 0.5f; ++i) {
            const auto r = layout.row(i, 0);
            const float icon_top = r.top + (layout.row_height - layout.icon) * 0.5f, words = r.left + 32 + layout.icon, middle = (r.top + r.bottom) * 0.5f;
            drawSkeletonRect(D2D1::RectF(r.left + 12, icon_top, r.left + 12 + layout.icon, icon_top + layout.icon), 10, outline);
            drawSkeletonRect(D2D1::RectF(words, middle - 21, words + 230 + 50 * static_cast<float>(i % 3), middle - 5), 8, outline);
            drawSkeletonRect(D2D1::RectF(words, middle + 8, words + 400 - 60 * static_cast<float>(i % 2), middle + 21), 6, outline);
            drawSkeletonRect(D2D1::RectF(r.right - 128, middle - 7, r.right - 18, middle + 7), 7, outline);
        }
    if (fetching) return;
    std::optional<Moved> arriving;
    if (list < 1) arriving.emplace(*this, D2D1::IdentityMatrix(), list);
    if (state.items.empty()) {
        const std::wstring empty = !state.all_items.empty() ? std::wstring(tr(L"Brak osiągnięć w tej kategorii."))
                                 : !state.message.empty() ? state.message
                                 : std::wstring(tr(L"Lista osiągnięć nie jest dostępna."));
        textLine(empty, left, layout.top() + 30, right - left, menu_font_.Get(), gray(0.6f));
        return;
    }
    const float scroll = context_->achievements_scroll_glide.value_or(state.scroll);
    target_->PushAxisAlignedClip(D2D1::RectF(left - 6, layout.top() - 6, right + 6, layout.bottom()), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // Smooth spring-gliding row highlight.
    if (state.selected >= 0 && state.selected < static_cast<int>(state.items.size())) {
        auto h = box(layout.row(static_cast<size_t>(state.selected), scroll));
        if (context_->achievements_glide) {
            const auto& g = *context_->achievements_glide;
            h = D2D1::RectF(g.left, g.top, g.right, g.bottom);
        }
        brush(gray(1, 0.12f));
        target_->FillRoundedRectangle(corners::rect(h, 16, 16), solid_.Get());
        brush(gray(1, 0.14f));
        target_->DrawRoundedRectangle(corners::rect(h, 16, 16), solid_.Get(), 1.0f);
    }
    for (size_t i = 0; i < state.items.size(); ++i) {
        const auto r = layout.row(i, scroll);
        if (r.bottom < layout.top() - 6 || r.top > layout.bottom()) continue;
        const auto& item = state.items[i];
        const bool rare = item.achieved && item.percent >= 0 && item.percent < 10.0f;
        const float row_hv = smoothHover(0x7820u + static_cast<uint32_t>(i), state.hover_row == static_cast<int>(i) && state.selected != static_cast<int>(i) && !state.card);
        if (row_hv > 0.01f) {
            brush(gray(1, 0.06f * row_hv));
            target_->FillRoundedRectangle(corners::rect(box(r), 16, 16), solid_.Get());
        }
        const float icon_top = r.top + (layout.row_height - layout.icon) * 0.5f;
        const auto icon = D2D1::RectF(r.left + 12, icon_top, r.left + 12 + layout.icon, icon_top + layout.icon);
        brush(gray(1, 0.06f));
        target_->FillRoundedRectangle(corners::rect(icon, 10, 10), solid_.Get());
        if (i < artwork_thumbnails_.size() && artwork_thumbnails_[i].bitmap)
            fillImage(artwork_thumbnails_[i], icon, 10, (item.achieved ? 1.0f : 0.6f) * reveal(artwork_thumbnails_[i])); // Locked: the grey icon.
        else drawAchievementBlank(icon, item.achieved);
        if (rare) { // Warm gold accent rim on earned rare (<10%) achievements.
            brush(palette::gold(0.88f));
            target_->DrawRoundedRectangle(corners::rect(icon, 10, 10), solid_.Get(), 2.0f);
        }
        const float text_left = icon.right + 20, detail_width = 230;
        textGroup(item.name, item.description, text_left, (r.top + r.bottom) * 0.5f, r.right - text_left - detail_width - 24,
                  menu_font_.Get(), gray(item.achieved ? 0.97f : 0.7f), settings_body_font_.Get(), gray(item.achieved ? 0.62f : 0.46f), 2);
        if (!item.detail.empty())
            textLine(item.detail, r.right - detail_width - 18, (r.top + r.bottom) * 0.5f, detail_width, settings_body_font_.Get(),
                     rare ? palette::gold() : item.achieved ? uiAccent() : gray(0.52f), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    // The client's cache holds only part of the list: say how many are not shown.
    if (state.filter == achievements_ui::Filter::all && !state.complete && state.total > state.items.size()) {
        const auto r = layout.row(state.items.size(), scroll);
        if (r.top < layout.bottom())
            textLine(tr(L"Pozostałe osiągnięcia: ") + std::to_wstring(state.total - state.items.size()), r.left + 12,
                     r.top + layout.row_height * 0.5f, r.right - r.left - 24, settings_body_font_.Get(), gray(0.5f));
    }
    target_->PopAxisAlignedClip();
    const float maximum = layout.maxScroll(state.rows());
    draw(ui::Scrollbar{.x = right + 14, .top = layout.top(), .bottom = layout.bottom(), .offset = scroll, .range = maximum});
    if (state.card && state.selected >= 0 && state.selected < static_cast<int>(state.items.size())) drawAchievementCard(state, layout);
}

void Renderer::drawAchievementBlank(const D2D1_RECT_F& icon, bool earned) {
    const float cx = (icon.left + icon.right) * 0.5f, cy = (icon.top + icon.bottom) * 0.5f, scale = (icon.right - icon.left) / 40.0f;
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(cx, cy)) * base);
    if (earned) drawTrophy(cx, cy, 0.9f);
    else {
        brush(gray(1, 0.32f));
        target_->PushAxisAlignedClip(D2D1::RectF(cx - 8, cy - 10, cx + 8, cy - 2), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE); // The shackle ends where the body starts.
        target_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 4, cy - 8, cx + 4, cy + 3), 4, 4), solid_.Get(), 1.8f);
        target_->PopAxisAlignedClip();
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx - 6.5f, cy - 2, cx + 6.5f, cy + 7.5f), 2, 2), solid_.Get());
    }
    target_->SetTransform(base);
}

// The selected achievement's card over the dimmed list: frosted glass, smooth scale/fade entrance,
// and warm gold highlighting for rare (<10%) earned achievements.
void Renderer::drawAchievementCard(const achievements_ui::State& state, const achievements_ui::Layout& layout) {
    const float width = viewport_.width, height = viewport_.height;
    const auto index = static_cast<size_t>(state.selected);
    const auto& item = state.items[index];
    const bool rare = item.achieved && item.percent >= 0 && item.percent < 10.0f;
    const float ease = modalEntrance(3, 0.16f);
    brush(D2D1::ColorF(0, 0, 0, 0.64f * ease));
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    const auto c = layout.card();
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    const float scale = 0.95f + 0.05f * ease;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F((c.left + c.right) * 0.5f, (c.top + c.bottom) * 0.5f)) *
                          D2D1::Matrix3x2F::Translation(0, 16.0f * (1.0f - ease)) * base);
    tvModalShadow(box(c), 22, ease);
    const auto shape = corners::rect(box(c), 22, 22);
    const auto glass = glassPanel(shape, 18);
    const bool fading = ease < 0.999f;
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
    struct Restore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F base; ~Restore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(base); } } restore{this, fading, base};
    glassFill(glass, D2D1::ColorF(0.05f, 0.056f, 0.072f, 0.94f));
    if (panel_borders_) {
        brush(gray(1, 0.16f));
        target_->DrawRoundedRectangle(shape, solid_.Get(), 1);
    }
    // Back: the card's only button, so it has the focus (Enter/A and Back both press it).
    const auto back = layout.cardBack();
    const auto circle = backCircle(back.left, back.top, back.right, back.bottom);
    drawBackArrow(circle, drawButton(circle, 1.0f, 1, false));
    // Where it is in the list, and whose it is.
    std::wstring where = std::to_wstring(index + 1) + L" / " + std::to_wstring(state.items.size());
    if (!state.source.empty()) where = state.source + L"  ·  " + where;
    textLine(where, back.right + 18, (back.top + back.bottom) * 0.5f, c.right - 40 - back.right - 18, settings_body_font_.Get(), gray(0.55f),
             DWRITE_TEXT_ALIGNMENT_TRAILING);
    // The icon, larger: the colour one once earned, the grey one (dimmed) while locked.
    const float size = achievements_ui::Layout::card_icon, icon_left = c.left + 40, icon_top = back.bottom + 28;
    const auto icon = D2D1::RectF(icon_left, icon_top, icon_left + size, icon_top + size);
    if (rare) {
        brush(palette::gold(0.22f));
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(icon.left - 3, icon.top - 3, icon.right + 3, icon.bottom + 3), 21, 21), solid_.Get(), 6.0f);
    }
    brush(gray(1, 0.06f));
    target_->FillRoundedRectangle(corners::rect(icon, 18, 18), solid_.Get());
    if (index < artwork_thumbnails_.size() && artwork_thumbnails_[index].bitmap)
        fillImage(artwork_thumbnails_[index], icon, 18, (item.achieved ? 1.0f : 0.6f) * reveal(artwork_thumbnails_[index]));
    else drawAchievementBlank(icon, item.achieved);
    if (item.achieved) {
        brush(rare ? palette::gold(0.95f) : uiAccent(0.85f));
        target_->DrawRoundedRectangle(corners::rect(icon, 18, 18), solid_.Get(), 2.5f);
    }
    // The name with its description right under it, then the state.
    const float text_left = icon.right + 32, text_right = c.right - 40, text_width = text_right - text_left;
    const auto description = item.description.empty() && !item.achieved && !item.unknown ? std::wstring(tr(L"Opis pojawi się po zdobyciu.")) : item.description;
    const float rarity_top = c.bottom - 104;
    const float line = typeMetrics(details_body_font_.Get()).line;
    const float name_top = icon_top + 8, room = rarity_top - 16 - name_top - typeMetrics(settings_heading_font_.Get()).line - 40; // 40: the state.
    const float described = textGroup(item.name, description, text_left, name_top, text_width, settings_heading_font_.Get(), gray(item.achieved ? 0.98f : 0.8f),
                                      details_body_font_.Get(), gray(item.description.empty() ? 0.5f : 0.82f), std::max(1, static_cast<int>(room / line)), true, heading_group_gap);
    auto status = item.unknown ? std::wstring(tr(L"Brak danych o odblokowaniu")) : item.achieved ? (item.earned.empty() ? std::wstring(tr(L"Zdobyte")) : tr(L"Zdobyte ") + item.earned) : std::wstring(tr(L"Niezdobyte"));
    if (item.kept) status += std::wstring(L" · ") + tr(L"zachowane przez Launchme");
    textLine(status, text_left, described + 22, text_width, settings_body_font_.Get(),
             rare ? palette::gold() : item.achieved ? uiAccent() : gray(0.55f));
    // Rarity: its word and the share of players, over an animated bar of that share.
    if (item.percent >= 0) {
        const float left = c.left + 40, right = c.right - 40;
        brush(gray(1, 0.06f));
        target_->FillRectangle(D2D1::RectF(left, rarity_top - 10, right, rarity_top - 9), solid_.Get());
        textLine(tr(L"Rzadkość"), left, rarity_top + 14, right - left, friend_section_font_.Get(), gray(0.5f));
        textLine(std::wstring(achievements_ui::rarity(item.percent)) + L"  ·  " + item.share, left, rarity_top + 42, right - left, menu_font_.Get(),
                 rare ? D2D1::ColorF(0.98f, 0.85f, 0.45f) : gray(0.95f));
        const float bar_top = rarity_top + 66;
        brush(gray(1, 0.12f));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, bar_top, right, bar_top + 6), 3, 3), solid_.Get());
        const float share = ringReveal(static_cast<uint32_t>(index + 1200u), std::clamp(item.percent / 100.0f, 0.0f, 1.0f));
        if (share > 0) {
            brush(rare ? palette::gold() : uiAccent());
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, bar_top, left + std::max(6.0f, (right - left) * share), bar_top + 6), 3, 3),
                                          solid_.Get());
        }
    }
}
