// Szukaj (finder_view.hpp): the field, the groups, what was found and what can be done with it.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "finder_view.hpp"
#include "grid_layout.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <array>
#include <cmath>

using namespace render_detail;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace { constexpr size_t rows_at = 260, preview_at = 300; } // Slots of placeImage.

// Ostatnie wyszukiwania (src/app/recent_searches.cpp): what opened something before, newest first.
void Renderer::drawRecentSearches() {
    textLine(tr(L"Ostatnie wyszukiwania"), 72, 214, viewport_.width - 136, toast_sub_font_.Get(), palette::muted());
    const grid_layout::RecentSearchLayout history{viewport_.width, viewport_.height, static_cast<int>(context_->recent_searches.size())};
    for (int i = 0; i <= history.count; ++i) {
        const auto row = history.row(i);
        const auto box = D2D1::RectF(row.left, row.top, row.right, row.bottom);
        const float cy = (row.top + row.bottom) * 0.5f;
        const bool focused = context_->recent_search_focus == i, clear = i == history.count;
        if (focused || clear) {
            brush(palette::gray(1, focused ? 0.96f : 0.065f));
            target_->FillRoundedRectangle(pill(box), solid_.Get());
        }
        const auto ink = focused ? palette::gray(0.06f) : palette::gray(0.86f);
        const auto icon = focused ? ink : palette::muted();
        desktopGlyph(clear ? desktop_ui::glyph::remove : desktop_ui::glyph::history, row.left + 30, cy, 19, icon);
        if (clear) {
            textLine(context_->clear_history_confirm ? tr(L"Potwierdź wyczyszczenie historii") : tr(L"Wyczyść historię wyszukiwania"),
                     row.left + 56, cy, row.right - 135, menu_font_.Get(), context_->clear_history_confirm ? palette::dangerStrong() : ink);
        } else {
            textLine(context_->recent_searches[i], row.left + 56, cy, row.right - 173, menu_font_.Get(), ink);
            desktopGlyph(desktop_ui::glyph::close, row.right - 27, cy, 14, icon);
        }
    }
}

void Renderer::drawFinder() {
    const auto& state = *context_->finder;
    const finder::Layout layout{viewport_.width, viewport_.height, state.covers, state.aspect};
    target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f)));
    if (!drawFrostedScene()) { drawBackground(); drawFrostedBackdrop(1); }
    beginScreenForeground();
    // The field over the whole width: what is typed there is the page's title.
    const auto back = box(layout.back());
    drawBackArrow(back, drawButton(back, state.back ? 1.0f : 0.0f, 1, false), 6.0f);
    const auto field = layout.field();
    drawStoreField(field.left, field.top, field.right, field.bottom, state.query, state.placeholder, !state.back && !state.installed_focus && state.action < 0, std::min(state.caret, state.query.size()));
    // Glass pill matching Back and the search field: dimmed when off, accent disc around the icon when on (same as library bar), white pill when focused.
    {
        const auto toggle = box(layout.installedToggle());
        drawButtonGlass(toggle, 1.0f, false);
        if (state.installed_focus) drawButtonFocus(toggle, 1.0f);
        const float cy = (toggle.top + toggle.bottom) * 0.5f;
        const std::wstring label = tr(L"Zainstalowane");
        const float label_w = std::min(toggle.right - toggle.left - 62.0f, std::ceil(textAdvance(label, menu_font_.Get())) + 2.0f);
        const float icon_slot = 34.0f;
        const float start = (toggle.left + toggle.right - (icon_slot + label_w)) * 0.5f;
        const float icx = start + 13.0f;
        if (state.installed_only) {
            if (state.installed_focus) {
                desktopGlyph(desktop_ui::glyph::download, icx, cy, 16.0f, buttonInk(1.0f));
                brush(uiAccent());
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(icx + 10.5f, cy - 9.5f), 3.2f, 3.2f), solid_.Get());
            } else {
                brush(uiAccent());
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(icx, cy), 13.0f, 13.0f), solid_.Get());
                desktopGlyph(desktop_ui::glyph::download, icx, cy, 14.5f, inkOn(uiAccent()));
            }
        } else {
            const auto off_icon = state.installed_focus ? buttonInk(1.0f) : gray(0.86f, 0.62f);
            desktopGlyph(desktop_ui::glyph::download, icx, cy, 16.0f, off_icon);
        }
        const auto text_ink = state.installed_focus ? buttonInk(1.0f) : state.installed_only ? gray(0.96f) : gray(0.86f, 0.62f);
        textLine(label, start + icon_slot, cy, label_w, menu_font_.Get(), text_ink);
    }
    finder_chips_.assign(state.groups.size(), {});
    if (state.groups.empty()) {
        if (!context_->recent_searches.empty()) drawRecentSearches();
        return;
    }
    // The groups with something in them; LB and RB step through them.
    float x = finder::Layout::margin;
    const float chips = 128;
    auto* const caption = menu_font_.Get();
    const float hint = drawShoulderHint(true, x, chips, 1, false);
    x += hint + 12;
    // Keep every filter at the same type size. Drop counts first when the row is too wide.
    std::array<std::wstring, finder::group_count> labels;
    std::array<float, finder::group_count> widths{};
    const size_t groups = std::min(state.groups.size(), labels.size());
    const float available = viewport_.width - finder::Layout::margin - hint - x - 12;
    float padding = 34;
    for (const bool counts : {true, false}) {
        float total = 0, visible = 0;
        for (size_t i = 0; i < groups; ++i) {
            const auto& group = state.groups[i];
            if (i && !group.count) continue;
            labels[i] = group.title;
            if (counts) labels[i] += L"  " + std::to_wstring(group.count) + (group.more ? L"+" : L"");
            widths[i] = std::ceil(textAdvance(labels[i], caption));
            total += widths[i] + 8;
            ++visible;
        }
        padding = std::clamp((available - total) / std::max(visible, 1.0f), 18.0f, 34.0f);
        if (total + visible * padding <= available) break;
    }
    for (size_t i = 0; i < groups; ++i) {
        const auto& label = labels[i];
        if (label.empty()) continue;
        const float w = widths[i] + padding;
        const settings_ui::Rect r{x, chips - 18, x + w, chips + 18};
        finder_chips_[i] = r;
        draw(ui::Pick{.r = r, .text = label, .selected = static_cast<int>(i) == state.group, .font = caption});
        x += w + 8;
    }
    drawShoulderHint(true, x + 4, chips, 1);
    if (state.rows.empty()) {
        const float middle = viewport_.height * 0.46f;
        desktopGlyph(desktop_ui::glyph::search, viewport_.width * 0.5f, middle - 54, 44, gray(0.40f));
        textLine(tr(L"Nic takiego tu nie ma"), 68, middle, viewport_.width - 136, menu_font_.Get(), gray(0.88f), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(state.installed_only ? tr(L"Włączony jest filtr „Tylko zainstalowane” — przełącz go u góry, aby szukać we wszystkich grach.") : tr(L"Spróbuj innego słowa albo krótszej nazwy."),
                 68, middle + 30, viewport_.width - 136, settings_body_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }

    const auto cardPicture = [&](int card) -> Cover* {
        const auto at = static_cast<size_t>(card);
        if (card < 0) return nullptr;
        if (state.aspect != 1.0f && at < posters_.size() && posters_[at].bitmap) return &posters_[at];
        return at < covers_.size() && covers_[at].bitmap ? &covers_[at] : nullptr;
    };
    // A square is cropped to what the art's focus says, as the tiles are; a poster or a wide tile is kept whole.
    // Its corners are the tiles' (Kształt kafli): a shape tessellated once for `size`, `art` being where that stands now.
    const auto fillCard = [&](Cover& image, D2D1_RECT_F art, float opacity, D2D1_SIZE_F size, bool whole = true) {
        const auto* shape = posterShape(size.width, size.height);
        if (!shape) return;
        D2D1_MATRIX_3X2_F base{};
        target_->GetTransform(&base);
        target_->SetTransform(D2D1::Matrix3x2F::Scale((art.right - art.left) / size.width, (art.bottom - art.top) / size.height) * D2D1::Matrix3x2F::Translation(art.left, art.top) * base);
        const auto local = D2D1::RectF(0, 0, size.width, size.height);
        if (!whole || std::abs(size.width / size.height - 1) < 0.02f) fillImage(image, local, 0, opacity, false, shape->geometry.Get(), false, shape->fill.Get());
        else fillPoster(image, local, 0, opacity, false, shape->geometry.Get(), shape->fill.Get());
        target_->SetTransform(base);
    };
    const auto sizeOf = [](const D2D1_RECT_F& r) { return D2D1::SizeF(r.right - r.left, r.bottom - r.top); };
    // The focused cover, its outline and the glow reach past the column. A mask over the whole screen is dear: only for a
    // list longer than the screen.
    constexpr float outside = 30, over = 26;
    const auto stage = D2D1::RectF(finder::Layout::margin - outside, layout.listTop() - over, layout.listRight() + outside, layout.listBottom() + over);
    const bool faded = (state.scroll > 0.5f || layout.maxScroll(static_cast<int>(state.rows.size())) > 0.5f) && beginEdgeFade(stage, 18);
    // Another letter: what is still found glides to its new place, what is new fades in, the rest fades where it stood.
    std::vector<uint64_t> keys;
    if (moves()) {
        std::unordered_map<uint64_t, uint64_t> twins; // The same title twice (two stores): each its own.
        for (const auto& row : state.rows) {
            const uint64_t key = std::hash<std::wstring>{}(row.title) ^ (row.card >= 0 ? 0x9E3779B97F4A7C15ull : row.person + row.icon);
            keys.push_back(key + 0x5851F42D4C957F2Dull * twins[key]++);
        }
    }
    const bool arrived = finder_frame_ + 2 < frame_seq_, relisted = arrived || keys != finder_keys_;
    if (arrived || finder_lifts_.size() > 400) finder_lifts_.clear();
    const float ring_dt = std::clamp(elapsed_ - finder_ring_at_, 0.001f, 0.05f);
    finder_ring_at_ = elapsed_;
    const auto tuning = context_->focus_spring ? spring::bounce : spring::glide;
    if (!moves() || arrived) { finder_from_.clear(); finder_gone_.clear(); finder_moved_at_ = {}; }
    else if (keys != finder_keys_) {
        finder_from_.clear(); finder_gone_.clear();
        for (auto& seen : finder_seen_) {
            finder_from_[seen.key] = D2D1::Point2F(seen.at.left, seen.at.top);
            if (std::find(keys.begin(), keys.end(), seen.key) == keys.end()) finder_gone_.push_back(std::move(seen));
        }
        finder_moved_at_ = std::chrono::steady_clock::now();
    }
    finder_keys_ = std::move(keys);
    finder_frame_ = frame_seq_;
    finder_seen_.clear();
    const bool moving = moves() && finder_moved_at_ != std::chrono::steady_clock::time_point{} && motionAge(finder_moved_at_) < 0.2f;
    const auto eased = [&](float seconds) { return 1 - std::pow(1 - std::min(1.0f, motionAge(finder_moved_at_) / seconds), 3.0f); };
    const float come = moving ? eased(0.2f) : 1.0f, gone = moving ? eased(0.12f) : 1.0f;
    if (moving) ui_animating_ = true; else finder_gone_.clear();
    // On its way for as long as `way` lives; remembers where it stands.
    const auto place = [&](int i, settings_ui::Rect r, std::optional<Moved>& way) {
        if (!moves()) return;
        auto& seen = finder_seen_.emplace_back();
        seen.key = finder_keys_[static_cast<size_t>(i)]; seen.row = state.rows[static_cast<size_t>(i)]; seen.at = r;
        if (come >= 1) return;
        const auto from = finder_from_.find(seen.key);
        if (from == finder_from_.end()) { way.emplace(*this, D2D1::IdentityMatrix(), come); return; }
        const float x = (from->second.x - r.left) * (1 - come), y = (from->second.y - r.top) * (1 - come);
        seen.at = {r.left + x, r.top + y, r.right + x, r.bottom + y};
        way.emplace(*this, D2D1::Matrix3x2F::Translation(x, y), 1.0f);
    };
    // What the row looks like, should it be gone from the next list.
    const auto keep = [&](const D2D1_RECT_F& art, float column, const Cover* image, bool cover, bool from_card) {
        if (finder_seen_.empty() || !moves()) return;
        auto& seen = finder_seen_.back();
        seen.art = art; seen.column = column; seen.cover = cover; seen.from_card = from_card;
        if (image) seen.picture = *image;
    };
    // Okładki: the focused one last, over its neighbours.
    const auto drawCover = [&](int i) {
        const auto& row = state.rows[static_cast<size_t>(i)];
        const auto r = layout.row(i, state.scroll);
        if (r.bottom < layout.listTop() - 10 || r.top > layout.listBottom()) return;
        const bool focused = i == state.focus && state.action < 0, held = i == state.focus && state.action >= 0;
        std::optional<Moved> way;
        place(i, r, way);
        const uint64_t lift_key = static_cast<size_t>(i) < finder_keys_.size() ? finder_keys_[static_cast<size_t>(i)] : static_cast<uint64_t>(i);
        auto& grown = finder_lifts_[lift_key];
        const float wanted = focused ? 7.0f : 0.0f;
        if (arrived || !moves()) grown.snap(wanted); else grown.step(wanted, ring_dt, tuning.omega, tuning.zeta);
        if (!grown.settled(wanted, 0.05f)) ui_animating_ = true;
        const float lift = grown.value;
        auto art = box(layout.art(i, state.scroll, state.aspect, state.aspect));
        const auto size = sizeOf(art);
        const float rise = lift - focusInset(3.2f) * std::clamp(lift / 7.0f, 0.0f, 1.0f); // "Grafika do środka": the picture gives way to the outline.
        art = D2D1::RectF(art.left - rise, art.top - rise, art.right + rise, art.bottom + rise);
        auto* const image = cardPicture(row.card);
        keep(art, 0, image, true, true);
        if (image) fillCard(*image, art, reveal(*image), size);
        else if (const auto shape = tileShape(art, tile_shape_)) {
            brush(gray(1, 0.055f)); target_->FillGeometry(shape.Get(), solid_.Get());
            brush(gray(1, 0.11f)); target_->DrawGeometry(shape.Get(), solid_.Get(), 1);
            desktopGlyph(desktop_ui::glyph::game, (art.left + art.right) * 0.5f, (art.top + art.bottom) * 0.5f, std::min(art.right - art.left, art.bottom - art.top) * 0.34f, gray(0.88f, 0.9f));
        }
        if (!row.kind.empty()) { // Why it was found: over the picture's foot.
            const float w = std::min(art.right - art.left - 16, std::ceil(textAdvance(row.kind, toast_sub_font_.Get())) + 22), y = art.bottom - 24;
            const OwnColours own(*this);
            brush(D2D1::ColorF(0.02f, 0.024f, 0.03f, 0.84f));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(art.left + 8, y - 14, art.left + 8 + w, y + 14), 14, 14), solid_.Get());
            labelLine(row.kind, art.left + 19, y, w - 20, toast_sub_font_.Get(), gray(0.95f));
        }
        labelLine(row.title, r.left + 2, r.bottom - finder::Layout::cover_title * 0.5f + 5 + lift * 0.5f, r.right - r.left - 4, menu_font_.Get(), gray(focused || held ? 1.0f : 0.86f));
    };
    const auto drawRow = [&](const finder::Row& row, settings_ui::Rect r, D2D1_RECT_F art, float column, Cover* image, bool from_card, bool focused, bool held) {
        draw(ui::Card{.r = r, .radius = 18, .lit = focused ? 1.0f : held ? 0.45f : 0.0f});
        if (flipped() && (focused || held)) { brush(gray(1, focused ? 0.13f : 0.06f)); target_->FillRoundedRectangle(corners::rect(box(r), 18, 18), solid_.Get()); }
        const float mid = (r.top + r.bottom) * 0.5f;
        const bool game = row.card >= 0 || (row.picture && !row.round);
        if (image && from_card) fillCard(*image, art, reveal(*image), sizeOf(art));
        else if (image && row.round) fillImage(*image, art, corners::square ? 0.0f : (art.bottom - art.top) * 0.5f, reveal(*image));
        else if (image) fillCard(*image, art, reveal(*image), sizeOf(art), false);
        else if (row.person) friendPicture(row.person, row.title, FriendNetwork::steam, D2D1::RectF(art.left + 6, art.top + 6, art.right - 6, art.bottom - 6), 1);
        else if (row.icon) draw(ui::IconTile{.r = {art.left + (game ? 0.0f : 4.0f), art.top + 4, art.right - (game ? 0.0f : 4.0f), art.bottom - 4}, .icon = row.icon, .radius = 14});
        float right = r.right - 20;
        if (!row.kind.empty()) {
            const float w = std::ceil(textAdvance(row.kind, toast_sub_font_.Get())) + 24;
            draw(ui::Chip{.text = row.kind, .left = right - w, .y = mid, .font = toast_sub_font_.Get()});
            right -= w + 14;
        }
        textGroup(row.title, row.text, column, mid, right - column, menu_font_.Get(), gray(0.97f), friend_status_font_.Get(), gray(0.62f), 1);
    };
    for (auto& seen : finder_gone_) {
        const Moved going(*this, D2D1::IdentityMatrix(), 1 - gone);
        auto* const image = seen.picture.bitmap ? &seen.picture : nullptr;
        if (!seen.cover) drawRow(seen.row, seen.at, seen.art, seen.column, image, seen.from_card, false, false);
        else if (image) fillCard(*image, seen.art, 1, sizeOf(seen.art));
    }
    for (int i = 0; i < std::min(state.covers, static_cast<int>(state.rows.size())); ++i) if (i != state.focus) drawCover(i);
    if (layout.cover(state.focus) && state.focus < static_cast<int>(state.rows.size())) drawCover(state.focus);
    for (int i = std::max(0, state.covers); i < static_cast<int>(state.rows.size()); ++i) {
        const auto& row = state.rows[static_cast<size_t>(i)];
        const auto r = layout.row(i, state.scroll);
        if (r.bottom < layout.listTop() - 10 || r.top > layout.listBottom()) continue;
        const bool focused = i == state.focus && state.action < 0, held = i == state.focus && state.action >= 0;
        const bool game = row.card >= 0 || (row.picture && !row.round);
        const float widest = layout.grid() ? 1.0f : std::max(1.0f, state.aspect); // Pictures and icons stand in the middle of one column, the words start after it.
        const auto art = box(layout.art(i, state.scroll, game ? state.aspect : 1.0f, widest));
        const float column = layout.art(i, state.scroll, widest, widest).right + 18;
        auto* image = cardPicture(row.card);
        const bool from_card = image != nullptr;
        if (!image) image = placeImage(rows_at + static_cast<size_t>(i % 40), row.picture);
        std::optional<Moved> way;
        place(i, r, way);
        keep(art, column, image, false, from_card);
        drawRow(row, r, art, column, image, from_card, focused, held);
    }
    if (faded) endEdgeFade();
    // The outline over them all, outside the mask, with the tiles' glow: it springs from one to the next and goes with the list as it scrolls.
    target_->PushAxisAlignedClip(stage, D2D1_ANTIALIAS_MODE_ALIASED);
    if (state.focus >= 0 && state.focus < static_cast<int>(state.rows.size())) {
        const bool cover = layout.cover(state.focus);
        const float out = cover ? 7.0f + focusOutset(3.2f) : 1.0f;
        const auto at = cover ? layout.art(state.focus, state.scroll, state.aspect, state.aspect) : layout.row(state.focus, state.scroll);
        const settings_ui::Rect goal{at.left - out, at.top - out, at.right + out, at.bottom + out};
        if (arrived || !finder_ring_valid_ || !moves()) finder_ring_.snap(goal.left, goal.top, goal.right, goal.bottom);
        else {
            const float rolled = relisted ? 0.0f : finder_ring_scroll_ - state.scroll;
            finder_ring_.top.value += rolled; finder_ring_.bottom.value += rolled;
            finder_ring_.step(goal.left, goal.top, goal.right, goal.bottom, ring_dt, tuning);
            if (!finder_ring_.settled(goal.left, goal.top, goal.right, goal.bottom)) ui_animating_ = true;
        }
        finder_ring_valid_ = true;
        const auto ring = D2D1::RectF(finder_ring_.left.value, finder_ring_.top.value, finder_ring_.right.value, finder_ring_.bottom.value);
        const float strength = state.action < 0 ? 1.0f : 0.5f;
        if (cover) { if (const auto shape = tileShape(ring, tile_shape_)) drawCoverOutline(shape.Get(), uiAccent(), strength, true); }
        else if (ComPtr<ID2D1RoundedRectangleGeometry> shape; ring.right > ring.left && ring.bottom > ring.top && SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(ring, 19, 19), shape.GetAddressOf())))
            drawCoverOutline(shape.Get(), uiAccent(), strength, false);
    } else finder_ring_valid_ = false;
    finder_ring_scroll_ = state.scroll;
    target_->PopAxisAlignedClip();
    if (!layout.hasPreview()) return;

    // The focused thing: its picture, a line of facts, a few words and what can be done with it.
    const auto& preview = state.preview;
    const auto pane = layout.preview();
    draw(ui::Card{.r = pane, .radius = 20});
    const int count = static_cast<int>(preview.actions.size());
    const auto picture = box(layout.picture());
    const auto at = static_cast<size_t>(std::max(0, preview.card));
    Cover* scene = preview.card >= 0 ? (at < heroes_.size() && heroes_[at].bitmap ? &heroes_[at] : nullptr) : placeImage(preview_at, preview.picture);
    Cover* logo = preview.card >= 0 ? (scene && at < logos_.size() && logos_[at].bitmap ? &logos_[at] : nullptr) : placeImage(preview_at + 1, preview.logo);
    const float left = pane.left + 22, width = pane.right - pane.left - 44;
    if (scene) {
        const auto shape = corners::rect(box(pane), 20, 20);
        ComPtr<ID2D1RoundedRectangleGeometry> clip;
        target_->PushAxisAlignedClip(picture, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, clip.GetAddressOf()))) fillImage(*scene, D2D1::RectF(picture.left, picture.top, picture.right, picture.bottom + 24), corners::square ? 0.0f : 20.0f, reveal(*scene));
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> foot;
        const D2D1_GRADIENT_STOP list[] = {{0, D2D1::ColorF(0.02f, 0.024f, 0.03f, 0)}, {1, D2D1::ColorF(0.02f, 0.024f, 0.03f, 0.86f)}};
        const OwnColours own(*this); // Over a picture, in either theme.
        if (clip && SUCCEEDED(createStops(list, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, picture.top + (picture.bottom - picture.top) * 0.4f), D2D1::Point2F(0, picture.bottom)), stops.Get(), foot.GetAddressOf())))
            target_->FillGeometry(clip.Get(), foot.Get());
        target_->PopAxisAlignedClip();
        if (logo) fillImage(*logo, D2D1::RectF(picture.left + 22, picture.bottom - 108, picture.left + 262, picture.bottom - 20), 0, reveal(*logo), false, nullptr, true);
    } else {
        // Without a wide picture: its cover, a face or its icon in the middle of the same place.
        const float cx = (picture.left + picture.right) * 0.5f, cy = (picture.top + picture.bottom) * 0.5f + 6, h = (picture.bottom - picture.top) * 0.36f;
        if (auto* cover = cardPicture(preview.card)) fillCard(*cover, D2D1::RectF(cx - h * state.aspect, cy - h, cx + h * state.aspect, cy + h), reveal(*cover), D2D1::SizeF(2 * h * state.aspect, 2 * h));
        else if (preview.person) friendPicture(preview.person, preview.title, FriendNetwork::steam, D2D1::RectF(cx - 56, cy - 56, cx + 56, cy + 56), 1);
        else if (preview.icon || preview.card >= 0) draw(ui::IconTile{.r = {cx - 48, cy - 48, cx + 48, cy + 48}, .icon = preview.icon ? preview.icon : desktop_ui::glyph::game, .radius = 24});
    }
    textGroup(preview.title, preview.facts, left, picture.bottom + 18, width, category_font_.Get(), gray(0.97f), friend_status_font_.Get(), gray(0.64f), 1, true);
    const float words = picture.bottom + 78;
    const float room = layout.action(0, count).top - 14 - words;
    if (room > 22) paragraph(preview.text, left, words, width, settings_body_font_.Get(), gray(0.74f), std::max(1, static_cast<int>(room / 22)));
    for (int i = 0; i < count; ++i) {
        const auto& action = preview.actions[static_cast<size_t>(i)];
        const auto r = box(layout.action(i, count));
        const auto ink = drawButton(r, state.action == i ? 1.0f : 0.0f, 1, false);
        const float mid = (r.top + r.bottom) * 0.5f, label = std::min(r.right - r.left - 54, std::ceil(textAdvance(action.title, caption)) + 2);
        const float start = (r.left + r.right - label - 30) * 0.5f;
        desktopGlyph(action.icon, start + 9, mid, 19, action.on && state.action != i ? uiAccent() : ink);
        fadingLine(action.title, start + 30, mid, label, caption, ink, state.action == i);
    }
}
