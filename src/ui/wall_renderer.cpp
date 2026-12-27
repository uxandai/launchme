#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "grid_layout.hpp"
#include "../library/steam_stats.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using palette::gray;

// Ściana and Album (src/library/view_options.hpp): the library views built around the focused game's picture.

namespace {
using Microsoft::WRL::ComPtr;

float luminance(D2D1_COLOR_F c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

D2D1_COLOR_F faded(D2D1_COLOR_F c, float alpha) { c.a = alpha; return c; }
D2D1_COLOR_F between(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    return D2D1::ColorF(std::lerp(a.r, b.r, t), std::lerp(a.g, b.g, t), std::lerp(a.b, b.b, t));
}
}

namespace render_detail {
// A picture's colour as a page to read on: always as dark, whatever the picture; a grey one stays grey.
D2D1_COLOR_F pageTone(D2D1_COLOR_F accent, float light) {
    const float grey = luminance(accent), keep = 0.72f;
    const D2D1_COLOR_F soft = D2D1::ColorF(std::lerp(grey, accent.r, keep), std::lerp(grey, accent.g, keep), std::lerp(grey, accent.b, keep));
    const float scale = light / std::max(0.04f, luminance(soft));
    return D2D1::ColorF(std::min(0.34f, soft.r * scale), std::min(0.34f, soft.g * scale), std::min(0.34f, soft.b * scale));
}
}

D2D1_COLOR_F Renderer::pictureTone(size_t index, float light) const {
    const auto from = [&](const CoverSlots& images) { return index < images.size() && images[index].bitmap ? &images[index] : nullptr; };
    const Cover* image = from(posters_); // A background has no colour of its own (createBitmap): the poster's.
    if (!image) image = from(covers_);
    return render_detail::pageTone(image ? image->accent : D2D1::ColorF(0.3f, 0.34f, 0.4f), light);
}

// Playtime and achievements, each on its own glass pill, as many as fit before `right`. The platform's logo stands with the facts.
void Renderer::drawGameBadges(float x, float cy, float right, float alpha) {
    constexpr float h = 46;
    const auto* info = context_->preview;
    const auto pill = [&](const std::wstring& value, const wchar_t* label, auto icon) {
        const float value_w = std::ceil(textAdvance(value, category_font_.Get()));
        const std::wstring caption = label;
        const float caption_w = std::ceil(textAdvance(caption, friend_section_font_.Get()));
        const float w = 18 + 24 + 12 + value_w + 10 + caption_w + 20;
        if (x + w > right) return;
        const auto r = D2D1::RectF(x, cy - h * 0.5f, x + w, cy + h * 0.5f);
        glassFill(glassPanel(corners::rect(r, h * 0.5f, h * 0.5f), 12), gray(0.06f, 0.62f), alpha);
        icon(x + 18 + 12, cy);
        textLine(value, x + 18 + 24 + 12, cy, value_w + 2, category_font_.Get(), gray(0.97f, alpha));
        textLine(caption, x + 18 + 24 + 12 + value_w + 10, cy + 1, caption_w + 2, friend_section_font_.Get(), palette::muted(alpha));
        x += w + 12;
    };
    if (info && info->playtime_minutes && *info->playtime_minutes)
        pill(formatPlaytime(*info->playtime_minutes), tr(L"Czas gry"), [&](float ix, float iy) { desktopGlyph(desktop_ui::glyph::history, ix, iy, 18, gray(0.92f, alpha)); });
    if (info && info->achievements_total)
        pill(std::to_wstring(info->achievements_unlocked) + L" / " + std::to_wstring(info->achievements_total), tr(L"Osiągnięcia"),
             [&](float ix, float iy) { drawTrophy(ix, iy, alpha); });
}

// "W grze · 2020 · Akcja": the state, the year, the genres, and with `score` the players' verdict.
std::wstring Renderer::gameFactsLine(const Game& game, bool score) const {
    std::wstring facts;
    const auto add = [&](const std::wstring& value) { if (!value.empty()) facts += (facts.empty() ? L"" : L"   ·   ") + value; };
    const auto session = sessionOf(game);
    if (!context_->blades.empty()) {
        // Blades tiles stay clean: show active session or install progress, not "Zainstalowane" / "Do instalacji".
        if (session == SessionState::frozen) add(tr(L"Wstrzymana"));
        else if (session == SessionState::running) add(tr(L"W grze"));
        else if (game.installation.active()) add(installationText(game.installation));
    } else {
        add(libraryStatus(game, session));
    }
    if (const auto* info = context_->preview) {
        add(gameReleaseYear(info->release_date));
        add(info->genres);
        if (score) add(info->score);
    }
    return facts;
}

// The platform's logo, then `facts` (its name in words while there is no logo).
void Renderer::drawGameFacts(const Game& game, const std::wstring& facts, float x, float center_y, float width, float alpha) {
    const float mark = drawPlatformMark(activePlatformName(game), x, center_y, 24, std::min(130.0f, width), alpha, settings_body_font_.Get());
    const float left = x + (mark > 0 ? mark + 20 : 0);
    if (!facts.empty() && left < x + width) textLine(facts, left, center_y, x + width - left, settings_body_font_.Get(), gray(0.86f, alpha));
}

// The game's logo standing on the rectangle's foot; its name, large, without one.
void Renderer::drawLogoOrName(const Game& game, D2D1_RECT_F rect, float alpha) {
    if (selected_ < logos_.size() && logos_[selected_].bitmap) { drawLibraryLogo(rect, alpha); return; }
    if (context_->logo_pending || (selected_ < logos_.size() && logos_[selected_].decoding)) return;
    const float width = rect.right - rect.left;
    const float height = paragraph(game.name, rect.left, 0, width, hero_font_.Get(), palette::text(alpha), 2, false);
    paragraph(game.name, rect.left, rect.bottom - height, width, hero_font_.Get(), palette::text(alpha), 2);
}

void Renderer::drawLibraryWall() {
    const float width = viewport_.width, height = viewport_.height;
    const bool search = context_->library_controls && context_->library_controls->search;
    const float clip_top = search ? wall_layout::list_top + wall_layout::search_drop - 12 : 92;
    target_->PushAxisAlignedClip(D2D1::RectF(0, clip_top, width, height), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // Rows scrolled up fade out under the top bar instead of being cut off.
    const auto shownAt = [&](const GameCard& card) { return smoothFade((card.y + card.size - clip_top) / std::max(1.0f, card.size * 0.7f)); };
    const float wide = wall_layout::cardAspect(width);
    const auto unfolded = [&](const GameCard& card) { return std::clamp((card.aspect - 2.0f / 3.0f) / std::max(0.01f, wide - 2.0f / 3.0f), 0.0f, 1.0f); };
    const float previous_corner = squircle_corner_;
    squircle_corner_ = 0.4f;
    for (size_t i = 0; i < cards_->size(); ++i) {
        const auto& card = (*cards_)[i];
        if (i == selected_ || unfolded(card) > 0.02f || card.y > height || card.y + card.size < clip_top) continue;
        drawRectangularCard(card, i, shownAt(card));
    }
    for (size_t i = 0; i < cards_->size(); ++i) // The card the focus has just left folds back over its neighbours.
        if (const auto& card = (*cards_)[i]; i != selected_ && unfolded(card) > 0.02f) drawWallCard(card, i, shownAt(card), unfolded(card));
    squircle_corner_ = previous_corner;
    // The rows fade out before the screen's foot, so the button hints never sit on a poster.
    if (column_shade_) {
        column_shade_->SetStartPoint(D2D1::Point2F(0, height - 150));
        column_shade_->SetEndPoint(D2D1::Point2F(0, height - 40));
        column_shade_->SetOpacity(1);
        target_->FillRectangle(D2D1::RectF(0, height - 150, width, height), column_shade_.Get());
    }
    if (const float launch = smoothFade(context_->launch_progress); launch > 0.001f) {
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, launch * 0.82f));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
    const auto& card = (*cards_)[selected_];
    const bool clear = card.y >= clip_top + 6; // Its outline and glow are not cut by the clip.
    if (clear) target_->PopAxisAlignedClip();
    drawWallCard(card, selected_, shownAt(card), unfolded(card));
    if (!clear) target_->PopAxisAlignedClip();
}

// One card between a poster (`open` 0) and the wide card (1): the poster gives way to the game's picture,
// which fades at its foot into the picture's own colour, where the words are.
void Renderer::drawWallCard(const GameCard& card, size_t index, float alpha, float open) {
    const float transparency = card.opacity * alpha;
    if (transparency < 0.01f) return;
    const auto& game = card.game;
    const bool focused = index == selected_;
    const float emphasis = focused ? card.emphasis : 0.0f, grown = 1.0f + 0.05f * (focused ? smoothFade(context_->launch_progress) : 0.0f);
    const float w = card.width() * grown, h = card.size * grown, x = card.x - (w - card.width()) * 0.5f, y = card.y - (h - card.size) * 0.5f;
    const auto frame = D2D1::RectF(x, y, x + w, y + h);
    std::optional<OwnColours> own(std::in_place, *this); // Words on a picture: the same in the light interface.
    const float previous_corner = squircle_corner_;
    const float wall_corner = std::lerp(0.4f, 0.2f, open);
    squircle_corner_ = wall_corner;
    const auto shape = tileShape(frame, tile_shape_);
    ComPtr<ID2D1Geometry> outline = shape;
    if (const float out = focusOutset(3.2f); out > 0 && emphasis > 0.004f)
        if (auto wider = tileShape(D2D1::RectF(x - out, y - out, x + w + out, y + h + out), tile_shape_)) outline = wider;
    for (int layer = 6; layer >= 1 && shape; --layer) {
        const float spread = layer * 0.5f * (4.0f + 3.0f * open);
        brush(D2D1::ColorF(0, 0, 0, 0.5f * (0.05f + 0.04f * open) * transparency));
        if (const auto shadow = tileShape(D2D1::RectF(x - spread, y + 10 - spread, x + w + spread, y + h + 10 + spread), tile_shape_))
            target_->FillGeometry(shadow.Get(), solid_.Get());
    }
    squircle_corner_ = previous_corner;
    if (!shape) return;
    const auto imageOf = [&](CoverSlots& images) -> Cover* { return index < images.size() && images[index].bitmap ? &images[index] : nullptr; };
    Cover* hero = imageOf(heroes_);
    const bool square_blades = !context_->blades.empty() && context_->hub_page.art == hub_layout::Art::squares;
    Cover* still = square_blades ? imageOf(covers_) : imageOf(posters_);
    if (!still) still = square_blades ? imageOf(posters_) : imageOf(covers_);
    const auto tone = pictureTone(index, 0.06f);
    const float shown = hero ? open * reveal(*hero) : 0.0f;
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get()), nullptr);
    brush(faded(tone, transparency));
    target_->FillRectangle(frame, solid_.Get());
    float image_h = h;
    if (still && shown < 0.999f) {
        fillImage(*still, frame, 0, transparency * reveal(*still) * (1 - 0.72f * open));
        if (open > 0.02f && !hero) { // No background: the whole poster at the right, over its own dimmed fill.
            const float ph = h - 56, pw = std::min(ph * 2.0f / 3.0f, w * 0.42f);
            fillImage(*still, D2D1::RectF(x + w - 28 - pw, y + 28, x + w - 28, y + h - 28), 10, transparency * open * reveal(*still), false, nullptr, true);
        }
    }
    const bool blades_card = !context_->blades.empty();
    if (hero) {
        const auto pixels = hero->bitmap->GetSize();
        const float whole = pixels.width > 0 ? w * pixels.height / pixels.width : h;
        image_h = blades_card ? h : std::lerp(h, std::clamp(whole, h * 0.66f, h), open); // Blades fills the whole active card; Wall leaves room at the foot.
        fillImage(*hero, D2D1::RectF(x, y, x + w, y + image_h), 0, transparency * shown);
    }
    if (blades_card && focused && isGame(game) && open > 0.5f)
        drawVideoIn(frame, shape.Get(), transparency * open);
    const auto fade = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, std::initializer_list<D2D1_GRADIENT_STOP> list) {
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> shade;
        if (SUCCEEDED(createStops(list.begin(), static_cast<UINT32>(list.size()), stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), stops.Get(), shade.GetAddressOf())))
            target_->FillRectangle(frame, shade.Get());
    };
    const float dark = transparency * open;
    if (blades_card)
        fade({0, y + h * 0.46f}, {0, y + h}, {{0, faded(tone, 0)}, {0.52f, faded(tone, 0.48f * dark)}, {1, faded(tone, 0.86f * dark)}});
    else
        fade({0, y + image_h * 0.34f}, {0, y + image_h}, {{0, faded(tone, 0)}, {0.45f, faded(tone, 0.62f * dark)}, {0.8f, faded(tone, 0.94f * dark)}, {1, faded(tone, dark)}});
    fade({x, 0}, {x + w * 0.62f, 0}, {{0, faded(tone, 0.55f * dark)}, {1, faded(tone, 0)}});
    target_->PopLayer();

    if (const float words = focused ? transparency * smoothFade((open - 0.45f) / 0.55f) * smoothFade(detail_) : 0.0f; words > 0.01f) {
        const float pad = std::clamp(h * 0.062f, 22.0f, 44.0f), left = x + pad, right = x + w - pad, lift = 8 * (1 - smoothFade(detail_));
        float bottom = y + h - pad;
        if (const auto* info = context_->preview; info && ((info->playtime_minutes && *info->playtime_minutes) || info->achievements_total)) {
            drawGameBadges(left, bottom - 23, right, words);
            bottom -= 46 + 20;
        }
        if (!context_->library_summary.empty()) {
            const float summary_width = std::min(right - left, 640.0f);
            const auto summary = shortSummary(context_->library_summary, summary_width, psfive_summary_font_.Get(), 2);
            const float height = paragraph(summary, left, 0, summary_width, psfive_summary_font_.Get(), gray(0.9f, words), 2, false);
            paragraph(summary, left, bottom - height + lift, summary_width, psfive_summary_font_.Get(), gray(0.9f, words), 2);
            bottom -= height + 14;
        }
        drawGameFacts(game, gameFactsLine(game, true), left, bottom - 11, right - left, words);
        bottom -= 22 + 18;
        const float room = std::min(h * 0.24f, bottom - y - pad);
        if (room > 40) drawLogoOrName(game, D2D1::RectF(left, bottom - room + lift, left + std::min(520.0f, (right - left) * 0.6f), bottom + lift), words);
    }
    const auto accent = uiAccent();
    if (focused && context_->focus_ring) {
        if (emphasis > 0.004f) {
            squircle_corner_ = wall_corner;
            drawFocusRing(accent, emphasis * transparency, grown, false);
            squircle_corner_ = previous_corner;
        }
    }
    else if (emphasis > 0.004f) {
        if (glowAlpha() > 0.004f) {
            brush(faded(accent, std::min(1.0f, emphasis * transparency * glowAlpha() * (0.045f + glowPulse() * 0.14f))));
            target_->DrawGeometry(outline.Get(), solid_.Get(), glowWidth(13.0f));
        }
        brush(faded(accent, emphasis * transparency * 0.95f));
        target_->DrawGeometry(outline.Get(), solid_.Get(), 3.2f);
    }
    if (emphasis < 0.996f) {
        brush(gray(1, (1 - emphasis) * 0.16f * transparency));
        target_->DrawGeometry(shape.Get(), solid_.Get(), 1.0f);
    }
}

// Album's page: the picture's own colour, the picture beyond the slanted edge fading into it at the foot.
void Renderer::drawLibraryAlbumPage() {
    if (!cards_ || selected_ >= cards_->size()) return;
    const float width = viewport_.width, height = viewport_.height;
    const album_layout::Layout layout{width, height, context_->album_slanted};
    // Beside the open Widok drawer the list and the poster are drawn smaller (drawGrid): the seam goes with them.
    const float drawer = context_->library_panel == library_ui::Panel::views && context_->library_controls ?
        std::max(0.0f, library_ui::views::offset(context_->library_views_progress) + library_ui::views::width) : 0.0f;
    const float scale = drawer > 0.5f && width > drawer + 200 ? (width - drawer - 16 * drawer / library_ui::views::width) / width : 1.0f;
    const auto seam = [&](float y) {
        const float inside = (y - height * (1 - scale) * 0.5f) / scale;
        return width * (1 - scale) + scale * std::lerp(layout.seamTop(), layout.seamBottom(), inside / height);
    };
    const float seam_top = seam(0), seam_bottom = seam(height);
    auto* candidate = selected_ < heroes_.size() ? heroes_[selected_].bitmap.Get() : nullptr;
    if (!candidate && selected_ < posters_.size()) candidate = posters_[selected_].bitmap.Get();
    const float fade = stepCinematicFade(candidate);
    if (cinematic_hero_.Get() != album_picture_) { // The page's colour goes over with the picture.
        album_picture_ = cinematic_hero_.Get();
        album_from_ = album_tone_.a > 0 ? album_tone_ : pictureTone(selected_, 0.07f);
        album_to_ = pictureTone(selected_, 0.07f);
    }
    album_tone_ = between(album_from_, album_to_, fade);
    const auto deep = D2D1::ColorF(album_tone_.r * 0.5f, album_tone_.g * 0.5f, album_tone_.b * 0.5f);
    brush(album_tone_);
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    ComPtr<ID2D1PathGeometry> beyond;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory_->CreatePathGeometry(beyond.GetAddressOf())) || FAILED(beyond->Open(sink.GetAddressOf()))) return;
    sink->BeginFigure(D2D1::Point2F(seam_top, 0), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(width, 0));
    sink->AddLine(D2D1::Point2F(width, height));
    sink->AddLine(D2D1::Point2F(seam_bottom, height));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return;
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), beyond.Get()), nullptr);
    brush(deep);
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    const float left = std::min(seam_top, seam_bottom), room = width - left;
    float foot = height;
    const auto picture = [&](ID2D1Bitmap* image, float opacity, CropFocus focus) {
        if (!image || opacity <= 0.001f) return;
        const auto pixels = image->GetSize();
        if (pixels.width <= 0 || pixels.height <= 0) return;
        foot = std::clamp(room * pixels.height / pixels.width, height * 0.76f, height);
        const float size = std::max(room / pixels.width, foot / pixels.height), w = pixels.width * size, h = pixels.height * size;
        const float x = std::clamp(left + room * 0.5f - focus.x * w, width - w, left), y = std::clamp(foot * 0.5f - focus.y * h, foot - h, 0.0f);
        target_->DrawBitmap(image, D2D1::RectF(x, y, x + w, y + h), opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    };
    const bool current = selected_ < heroes_.size() && heroes_[selected_].bitmap.Get() == cinematic_hero_.Get();
    picture(cinematic_previous_hero_.Get(), 1 - fade, {});
    picture(cinematic_hero_.Get(), fade, current ? heroes_[selected_].focus : CropFocus{});
    const auto shade = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, std::initializer_list<D2D1_GRADIENT_STOP> list) {
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> gradient;
        if (SUCCEEDED(createStops(list.begin(), static_cast<UINT32>(list.size()), stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), stops.Get(), gradient.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, 0, width, height), gradient.Get());
    };
    shade({0, foot * 0.30f}, {0, foot}, {{0, faded(deep, 0)}, {0.4f, faded(deep, 0.55f)}, {0.75f, faded(deep, 0.92f)}, {1, faded(deep, 1)}});
    shade({0, 0}, {0, 170}, {{0, faded(deep, 0.72f)}, {1, faded(deep, 0)}}); // Under the top bar.
    target_->PopLayer();
    line(seam_top, 0, seam_bottom, height, gray(1, 0.16f), 1.5f);
}

void Renderer::drawLibraryAlbum() {
    if (selected_ >= cards_->size()) return;
    const album_layout::Layout layout{viewport_.width, viewport_.height, context_->album_slanted};
    const auto& game = (*cards_)[selected_].game;
    const float fade = smoothFade(detail_), lift = 8 * (1 - fade), left = layout.left(), width = layout.right() - left;
    const bool summary = !context_->library_summary.empty();
    drawLogoOrName(game, box(layout.logo(summary), lift), fade);
    drawGameFacts(game, gameFactsLine(game, true), left, layout.factsCenter(summary), width, fade);
    if (summary) {
        const float summary_width = std::min(720.0f, width);
        paragraph(shortSummary(context_->library_summary, summary_width, psfive_summary_font_.Get(), 2), left, layout.summaryTop() + lift * 0.75f,
                  summary_width, psfive_summary_font_.Get(), gray(0.96f, fade), 2);
    }
    drawLibraryActions();
    const auto more = layout.action(1);
    drawGameBadges(more.right + 22, (more.top + more.bottom) * 0.5f, layout.right(), fade);
    if (const float launch = smoothFade(context_->launch_progress); launch > 0.001f) {
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, launch * 0.82f));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    }
    // The poster last, upright over the seam: a launch dims everything but it.
    if (big_box::shown(context_->library_options)) { drawFocusedBox((*cards_)[selected_], fade, false); return; }
    Cover* image = selected_ < posters_.size() && posters_[selected_].bitmap ? &posters_[selected_] :
                   selected_ < covers_.size() && covers_[selected_].bitmap ? &covers_[selected_] : nullptr;
    if (!image) return;
    const auto place = layout.poster();
    const float cx = (place.left + place.right) * 0.5f, cy = (place.top + place.bottom) * 0.5f;
    const float grown = (0.96f + 0.04f * fade) * (1 + 0.06f * smoothFade(context_->launch_progress));
    D2D1_MATRIX_3X2_F base{};
    target_->GetTransform(&base);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(grown, grown, D2D1::Point2F(cx, cy)) * base);
    const auto rect = box(place);
    const OwnColours own(*this);
    fillImage(*image, rect, 14, fade * reveal(*image));
    brush(gray(1, 0.2f * fade));
    target_->DrawRoundedRectangle(corners::rect(rect, 14, 14), solid_.Get(), 1.0f);
    target_->SetTransform(base);
}
