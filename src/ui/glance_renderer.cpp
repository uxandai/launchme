#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "components.hpp"
#include "desktop_view.hpp"
#include "quick_menu.hpp"
#include "../net/promos.hpp"
#include "../platform/unix_time.hpp"
#include <chrono>
#include <cmath>
#include <cwctype>

namespace {
using palette::gray;
using render_detail::box;
}

void Renderer::setGlanceThumbnail(size_t index, ImageBytes pixels) {
    if (index >= glance_thumbnails_.size()) return;
    auto& image = glance_thumbnails_[index];
    image = {}; image.pixels = std::move(pixels);
    if (image.pixels) createBitmap(image);
}

namespace {
std::wstring dateWords(int year, int month, int day, const wchar_t* format, DWORD flags = 0) {
    SYSTEMTIME time{}; time.wYear = static_cast<WORD>(year); time.wMonth = static_cast<WORD>(month); time.wDay = static_cast<WORD>(std::max(day, 1));
    const std::chrono::year_month_day date{std::chrono::year(year), std::chrono::month(static_cast<unsigned>(month)), std::chrono::day(static_cast<unsigned>(std::max(day, 1)))};
    time.wDayOfWeek = static_cast<WORD>(std::chrono::weekday(std::chrono::sys_days(date)).c_encoding());
    wchar_t buffer[128]{};
    return GetDateFormatEx(i18n::localeName(), flags, &time, format, buffer, 128, nullptr) ? std::wstring(buffer) : std::wstring{};
}
std::wstring capital(std::wstring text) { if (!text.empty()) text[0] = static_cast<wchar_t>(std::towupper(text[0])); return text; }
}

std::wstring glance_ui::chipLabel(const glance::Chip& chip) {
    if (chip.key.empty()) return tr(L"Wszystkie");
    if (chip.key == glance::articles) return tr(L"Publicystyka");
    if (chip.key == "near") return tr(L"Najbliższe 30 dni");
    if (chip.key == "wanted") return tr(L"Najbardziej wyczekiwane");
    if (chip.key == "later") return tr(L"Później");
    if (chip.key == "undated") return tr(L"Bez daty");
    if (chip.key == "recent") return tr(L"Już wydane");
    if (chip.key.size() == 7 && chip.key[4] == '-') return capital(dateWords(std::stoi(chip.key.substr(0, 4)), std::stoi(chip.key.substr(5)), 1, nullptr, DATE_YEARMONTH));
    for (const auto& outlet : glance::outlets(i18n::language())) if (chip.key == outlet.id) return outlet.name;
    return {};
}

std::wstring glance_ui::ago(uint64_t published, uint64_t now) {
    if (!published) return {};
    const uint64_t age = now > published ? now - published : 0;
    if (age < 3600) return std::to_wstring(std::max<uint64_t>(1, age / 60)) + tr(L" min temu");
    if (age < 24 * 3600) return std::to_wstring(age / 3600) + tr(L" godz. temu");
    if (age < 48 * 3600) return tr(L"wczoraj");
    if (age < 7 * 24 * 3600) return std::to_wstring(age / (24 * 3600)) + tr(L" dni temu");
    const std::chrono::year_month_day day{std::chrono::floor<std::chrono::days>(std::chrono::sys_seconds(std::chrono::seconds(published)))};
    return dateWords(int(day.year()), static_cast<int>(unsigned(day.month())), static_cast<int>(unsigned(day.day())), L"d MMM yyyy");
}

std::wstring glance_ui::releaseText(const glance::ReleaseDate& date) {
    switch (date.precision) {
    case glance::ReleasePrecision::day: return dateWords(date.year, date.month, date.day, L"d MMMM yyyy");
    case glance::ReleasePrecision::month: return capital(dateWords(date.year, date.month, 1, nullptr, DATE_YEARMONTH));
    case glance::ReleasePrecision::quarter: {
        static constexpr const wchar_t* quarters[] = {L"I", L"II", L"III", L"IV"};
        return std::wstring(quarters[(date.month - 1) / 3]) + tr(L" kwartał") + L" " + std::to_wstring(date.year);
    }
    case glance::ReleasePrecision::year: return std::to_wstring(date.year);
    default: return tr(L"Bez daty");
    }
}

std::wstring glance_ui::caption(const glance::Item& item, Section section, uint64_t now) {
    if (item.gift) return tr(L"Za darmo w Epic Games") + (L"  ·  " + promos::untilText(item.until, static_cast<int64_t>(now)));
    if (section != Section::upcoming) {
        const auto when = ago(item.published, now);
        return item.source + (when.empty() ? L"" : L"  ·  " + when);
    }
    auto text = releaseText(item.release);
    if (item.release.recent) { if (item.review_percent) text += L"  ·  " + std::to_wstring(*item.review_percent) + tr(L"% pozytywnych"); }
    else if (item.rank) text += L"  ·  " + std::wstring(tr(L"Życzenia: nr ")) + std::to_wstring(item.rank);
    return text;
}

// The chips' widths, in the letters this mode draws them with.
void Renderer::measureGlance(glance_ui::State& state) {
    state.measured_width = viewport_.width;
    state.chip_widths.clear();
    auto* const font = desktop_style_ ? desktop_small_font_.Get() : settings_body_font_.Get();
    for (const auto& chip : state.feed.chips) state.chip_widths.push_back(std::ceil(textAdvance(glance_ui::chipLabel(chip), font)) + (desktop_style_ ? 26.0f : 36.0f));
}

// The leaf of a calendar on a game's picture: its day, or as much as is known.
void Renderer::drawGlanceLeaf(const glance::ReleaseDate& date, float x, float y, float alpha) {
    using P = glance::ReleasePrecision;
    if (date.precision == P::unknown) return;
    const OwnColours own(*this);
    const float w = desktop_style_ ? 42.0f : 54.0f, h = desktop_style_ ? 44.0f : 58.0f, band = desktop_style_ ? 16.0f : 20.0f;
    const ui::Rect leaf{x, y, x + w, y + h};
    desktopFill(leaf, 9, D2D1::ColorF(0.97f, 0.97f, 0.98f, alpha));
    std::wstring head, body;
    static constexpr const wchar_t* quarters[] = {L"I", L"II", L"III", L"IV"};
    if (date.precision == P::day) { head = dateWords(date.year, date.month, date.day, L"MMM"); body = std::to_wstring(date.day); }
    else if (date.precision == P::month) { head = std::to_wstring(date.year); body = dateWords(date.year, date.month, 1, L"MMM"); }
    else if (date.precision == P::quarter) { head = std::to_wstring(date.year); body = quarters[(date.month - 1) / 3]; }
    else body = std::to_wstring(date.year);
    while (!head.empty() && head.back() == L'.') head.pop_back();
    while (!body.empty() && body.back() == L'.') body.pop_back();
    auto* const large = date.precision == P::day || date.precision == P::quarter ? (desktop_style_ ? desktop_title_font_.Get() : category_font_.Get())
                                                                                : (desktop_style_ ? desktop_strong_font_.Get() : menu_font_.Get());
    if (!head.empty()) textLine(head, x + 2, y + band * 0.5f + 3, w - 4, desktop_style_ ? desktop_small_font_.Get() : friend_status_font_.Get(), D2D1::ColorF(0.80f, 0.16f, 0.16f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
    textLine(body, x + 1, head.empty() ? y + h * 0.5f : y + band + (h - band) * 0.5f - 1, w - 2, large, D2D1::ColorF(0.08f, 0.09f, 0.10f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
}

// One card of Glance, the same in both modes: a picture, up to two lines of title and where it is from. The large
// one is all picture, with the first words of the article on it.
void Renderer::drawGlanceCard(const glance::Item& item, size_t index, settings_ui::Rect r, bool large, float alpha, float weight) {
    const auto section = static_cast<glance::Section>(context_->glance->section);
    const float radius = desktop_style_ ? 12.0f : 18.0f, inset = desktop_style_ ? 6.0f : 8.0f, pad = desktop_style_ ? 12.0f : 18.0f;
    const uint64_t now = context_->glance_now ? context_->glance_now : unix_time::now();
    const auto caption = glance_ui::caption(item, section, now);
    draw(ui::Card{.r = r, .radius = radius, .lit = weight, .alpha = alpha});
    const ui::Rect picture{r.left + inset, r.top + inset, r.right - inset, large ? r.bottom - inset : r.top + inset + std::round((r.right - r.left - 2 * inset) * 0.47f)};
    const float inner = std::max(4.0f, radius - inset + 2);
    desktopFill(picture, inner, gray(1, 0.05f * alpha));
    if (index < glance_thumbnails_.size() && glance_thumbnails_[index].bitmap) {
        auto& image = glance_thumbnails_[index];
        const auto pixels = image.bitmap->GetPixelSize();
        const float shape = static_cast<float>(pixels.width) / static_cast<float>(std::max(1u, pixels.height)), frame = (picture.right - picture.left) / std::max(1.0f, picture.bottom - picture.top);
        // A strip with the game's name in it is shown whole, over a blur of itself.
        const bool whole = item.app_id && !large && shape > frame * 1.12f;
        const float shown = alpha * reveal(image);
        if (auto* const blur = whole ? blurredArt(image) : nullptr) {
            Microsoft::WRL::ComPtr<ID2D1BitmapBrush> fill;
            const auto size = blur->GetSize();
            if (SUCCEEDED(target_->CreateBitmapBrush(blur, fill.GetAddressOf()))) {
                const float zoom = std::max((picture.right - picture.left) / size.width, (picture.bottom - picture.top) / size.height);
                fill->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation((picture.left + picture.right - size.width * zoom) * 0.5f, (picture.top + picture.bottom - size.height * zoom) * 0.5f));
                fill->SetOpacity(shown);
                target_->FillRoundedRectangle(corners::rect(box(picture), inner, inner), fill.Get());
            }
        }
        fillImage(image, box(picture), whole ? 0 : inner, shown, false, nullptr, whole);
    } else drawGlanceGlyph((picture.left + picture.right) * 0.5f, (picture.top + picture.bottom) * 0.5f, large ? 54.0f : 34.0f, gray(0.6f, 0.5f * alpha));
    if (section == glance::Section::upcoming) drawGlanceLeaf(item.release, picture.left + 10, picture.top + 10, alpha);
    auto* const meta = desktop_style_ ? desktop_small_font_.Get() : friend_status_font_.Get();
    const float line = desktop_style_ ? 18.0f : 24.0f;
    if (!large) {
        auto* const title = desktop_style_ ? desktop_strong_font_.Get() : menu_font_.Get();
        paragraph(item.title, r.left + pad, picture.bottom + (desktop_style_ ? 9.0f : 11.0f), r.right - r.left - 2 * pad, title, gray(0.97f, alpha), 2);
        textLine(caption, r.left + pad, r.bottom - (desktop_style_ ? 15.0f : 19.0f), r.right - r.left - 2 * pad, meta, gray(0.68f, alpha));
        return;
    }
    const OwnColours own(*this);
    const D2D1_GRADIENT_STOP shade[] = {{0, D2D1::ColorF(0, 0.0f)}, {0.45f, D2D1::ColorF(0, 0.55f * alpha)}, {1, D2D1::ColorF(0, 0.90f * alpha)}};
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> fill;
    const float from = picture.top + (picture.bottom - picture.top) * 0.36f;
    if (SUCCEEDED(createStops(shade, 3, stops.GetAddressOf())) &&
        SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, from), D2D1::Point2F(0, picture.bottom)), stops.Get(), fill.GetAddressOf()))) {
        target_->PushAxisAlignedClip(D2D1::RectF(picture.left, from, picture.right, picture.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target_->FillRoundedRectangle(corners::rect(box(picture), inner, inner), fill.Get());
        target_->PopAxisAlignedClip();
    }
    auto* const title = desktop_style_ ? desktop_title_font_.Get() : category_font_.Get();
    auto* const body = desktop_style_ ? desktop_font_.Get() : settings_body_font_.Get();
    const float x = picture.left + pad, width = picture.right - picture.left - 2 * pad;
    const float words = item.summary.empty() ? 0 : paragraph(item.summary, x, 0, width, body, gray(0.86f), 2, false) + 8;
    float y = picture.bottom - pad - line - words - paragraph(item.title, x, 0, width, title, gray(1), 2, false);
    y += paragraph(item.title, x, y, width, title, gray(0.99f, alpha), 2) + 4;
    if (words > 0) paragraph(item.summary, x, y, width, body, gray(0.86f, alpha), 2);
    textLine(caption, x, picture.bottom - pad - 4, width, meta, gray(0.80f, alpha));
}

// What a page says instead of cards, or why it has fewer of them.
std::wstring Renderer::glanceNotice() const {
    const auto& state = *context_->glance;
    if (state.loading) return {};
    if (state.section == static_cast<int>(glance::Section::owned) && !state.feed.games_total && state.feed.items.empty()) return tr(L"Brak gier Steam w bibliotece launchera.");
    if (state.feed.unavailable && state.feed.items.empty()) return tr(L"Nie udało się pobrać treści. Spróbuj odświeżyć.");
    if (state.feed.unavailable) return tr(L"Brak połączenia, ostatnio zapisane treści");
    if (state.feed.items.empty()) return state.section == static_cast<int>(glance::Section::owned) ? tr(L"Brak ogłoszeń twórców dla wybranych gier.") : tr(L"Brak nowych treści w tym źródle.");
    return state.feed.partial || state.feed.stale ? tr(L"Część źródeł nie odpowiada") : std::wstring{};
}

void Renderer::drawGlanceGlyph(float x, float y, float size, D2D1_COLOR_F ink) {
    // One closed, axis-symmetric outline. The old off-centre dot skewed the visual centre.
    const float r = size * 0.5f, inner = r * 0.25f;
    const D2D1_POINT_2F points[] = {{x,y-r},{x+inner,y-inner},{x+r,y},{x+inner,y+inner},
        {x,y+r},{x-inner,y+inner},{x-r,y},{x-inner,y-inner}};
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> shape;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory_->CreatePathGeometry(&shape)) || FAILED(shape->Open(&sink))) return;
    sink->BeginFigure(points[0],D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddLines(points+1,static_cast<UINT32>(std::size(points)-1));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return;
    brush(ink); target_->DrawGeometry(shape.Get(),solid_.Get(),1.8f);
}

void Renderer::drawGlanceShortcut() {
    const float alpha = context_->glance_alpha;
    if (alpha <= 0.003f) return;
    const float hover = context_->glance_hover;
    if (context_->home_widgets == home_widgets::Placement::pills) {
        // Flix: a slim pill - the glyph, the name and the key.
        const auto rect = box(context_->glance_spot);
        drawWidgetPill(rect,alpha,hover);
        const float cy = (rect.top+rect.bottom)*0.5f, key_x = rect.right-4-15;
        drawGlanceGlyph(rect.left+22,cy,18,gray(0.95f,alpha));
        textLine(L"Glance",rect.left+40,cy,key_x-15-8-(rect.left+40),settings_body_font_.Get(),gray(0.98f,alpha));
        brush(gray(0.98f,alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(key_x,cy),15,15),solid_.Get());
        textLine(context_->glance_key,key_x-15,cy,30,toast_sub_font_.Get(),gray(0.08f,alpha),DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }
    home_widgets::Spots spots;
    spots.placement = context_->home_widgets; spots.glance = context_->glance_spot;
    const auto r = home_widgets::glanceArea(spots,hover);
    const auto rect = box(r);
    const float previous_corner = squircle_corner_, previous_reference = corner_reference_;
    squircle_corner_ = 0.4f; corner_reference_ = 80;
    const auto shape = tileShape(rect, widgetShape());
    squircle_corner_ = previous_corner; corner_reference_ = previous_reference;
    if (!shape) return;
    // PSfive already captures the scene for its action pills. Avoid a second GPU copy for the shortcut.
    const Glass glass{shape, !context_->psfive && glass_level_ > 0.01f && frostCapture(shape.Get(),glassBlur(24))};
#ifdef LAUNCHME_UI_TEST
    glance_frosted_for_test = glass.frosted;
#endif
    // A light smoked pane: the wallpaper stays visible through the blur. One tint only,
    // instead of the old opaque navy fill plus a second coloured coat over it.
    glassFill(glass,D2D1::ColorF(0.04f,0.05f,0.07f,glass.frosted ? 0.30f : context_->psfive && glass_level_ > 0.01f ? 0.67f : 0.94f),alpha);
    brush(gray(1,(0.035f + hover*0.075f)*alpha)); target_->FillGeometry(shape.Get(),solid_.Get());
    brush(gray(1,(0.13f+hover*0.42f)*alpha)); target_->DrawGeometry(shape.Get(),solid_.Get(),1.0f);
    const float cx = r.right-47, cy = (r.top+r.bottom)*0.5f;
    textGroup(L"Glance",context_->glance_note.empty() ? std::wstring(tr(L"Aktualności Twoich gier i świata gamingu")) : context_->glance_note,r.left+24,cy,r.right-r.left-118,
        category_font_.Get(),gray(0.98f,alpha),settings_body_font_.Get(),gray(0.85f,alpha),2,false,6);
    brush(gray(0.98f,alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx,cy),23,23),solid_.Get());
    textLine(context_->glance_key,cx-23,cy,46,friend_section_font_.Get(),gray(0.08f,alpha),DWRITE_TEXT_ALIGNMENT_CENTER);
}

void Renderer::drawGlance() {
    drawBackground();
    if (wallpaper_video_) {
        // Keep scrolling independent of the video: no full-screen capture and blur on every frame.
        brush(gray(0.025f, 0.76f));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    } else drawFrostedBackdrop(0.70f);
    if (!context_->glance) return;
    beginScreenForeground(); // Animate the hub's UI over the stationary glass wallpaper.
    const auto& state = *context_->glance;
    const glance_ui::Layout layout{viewport_.width,viewport_.height};
    const auto back = layout.back(), refresh = layout.refresh();
    const float back_focus = state.motion_valid ? state.back_focus.value : state.focus == -2 ? 1.0f : 0.0f;
    const float refresh_focus = state.motion_valid ? state.refresh_focus.value : state.focus == -3 ? 1.0f : 0.0f;
    const float tab_focus = state.motion_valid ? state.tab_focus.value : state.focus == -1 ? 1.0f : 0.0f;
    drawButtonGlass(box(back),1,false,state.hover == -2);
    drawButtonFocus(box(back),back_focus);
    const auto ink = buttonInk(back_focus);
    const float cy = (back.top+back.bottom)*0.5f;
    line(back.left+22,cy,back.left+34,cy,ink,2);
    line(back.left+22,cy,back.left+28,cy-6,ink,2);
    line(back.left+22,cy,back.left+28,cy+6,ink,2);
    textLine(L"Glance",back.right+26,cy,250,settings_heading_font_.Get(),gray(0.97f));
    drawButtonGlass(box(refresh),1,false,state.hover == -3);
    drawButtonFocus(box(refresh),refresh_focus);
    const float refresh_x = (refresh.left+refresh.right)*0.5f;
    if (state.loading) desktopArc(refresh_x,cy,10,elapsed_*5.0f,4.2f,buttonInk(refresh_focus),2);
    else desktopGlyph(desktop_ui::glyph::refresh,refresh_x,cy,20,buttonInk(refresh_focus));
    const auto notice = glanceNotice();
    if (!notice.empty() && !state.feed.items.empty())
        textLine(notice,back.right+280,cy,refresh.left-20-(back.right+280),friend_status_font_.Get(),palette::muted(),DWRITE_TEXT_ALIGNMENT_TRAILING);
    for (int i = 0; i < glance::section_count; ++i) drawButtonGlass(box(layout.tab(i)),1,false,state.hover == -10-i);
    const auto selected_tab = layout.tabPosition(state.motion_valid ? state.tab_motion.value : static_cast<float>(glance_ui::tabIndex(state.section)));
    if (tab_focus < 0.999f) { // The open tab while the news have the focus: a lighter glass.
        brush(gray(1,0.16f*(1-tab_focus)));
        target_->FillRoundedRectangle(pill(box(selected_tab)),solid_.Get());
    }
    drawButtonFocus(box(selected_tab),tab_focus);
    for (int i = 0; i < glance::section_count; ++i) {
        const auto tab = layout.tab(i);
        const float ink_focus = tab_focus*std::clamp(1-std::abs(selected_tab.left-tab.left)/(tab.right-tab.left),0.0f,1.0f);
        textLine(glance_ui::title(i),tab.left+8,(tab.top+tab.bottom)*0.5f,tab.right-tab.left-16,
            friend_status_font_.Get(),buttonInk(ink_focus),DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (!state.chip_widths.empty() && state.chip_widths.size() == state.feed.chips.size()) {
        target_->PushAxisAlignedClip(D2D1::RectF(layout.left-4,170,viewport_.width-layout.left+4,224),D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (int i = 0; i < static_cast<int>(state.feed.chips.size()); ++i)
            draw(ui::Pick{.r = layout.chip(i,state), .text = glance_ui::chipLabel(state.feed.chips[static_cast<size_t>(i)]), .selected = i == state.chip(),
                          .focused = state.focus == -4 && i == state.chip(), .hover = state.hover == -20-i ? 1.0f : 0.0f});
        target_->PopAxisAlignedClip();
    }
    const auto grid = layout.grid(state);
    target_->PushAxisAlignedClip(D2D1::RectF(layout.left-6,grid.top-6,viewport_.width-layout.left+6,layout.bottom()+4),D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (int i = 0; i < state.count(); ++i) {
        const auto r = layout.visualCard(i,state);
        if (r.bottom < grid.top-6 || r.top > layout.bottom()+4) continue;
        drawGlanceCard(state.feed.items[static_cast<size_t>(i)],static_cast<size_t>(i),r,grid.large && i == 0,state.appearance(static_cast<size_t>(i)),state.weight(static_cast<size_t>(i)));
    }
    if (state.focus >= 0 && state.focus < state.count()) {
        auto r = layout.visualCard(state.focus,state);
        if (state.focus_valid) {
            const auto& f = state.focus_box;
            const auto rest = layout.card(state.focus,state.drawScroll(),state);
            const float dx = r.left-rest.left, dy = r.top-rest.top;
            r = {f.left.value+dx,f.top.value-state.drawScroll()+dy,f.right.value+dx,f.bottom.value-state.drawScroll()+dy};
        }
        desktopStroke(r,18,focusFill(gray(1,0.92f*state.appearance(static_cast<size_t>(state.focus)))),2.4f);
    }
    if (state.loading && state.feed.items.empty())
        for (int i = 0; i < grid.columns*2; ++i) {
            const auto r = grid.rect(i);
            draw(ui::Card{.r = r, .radius = 18});
            drawSkeletonRect(D2D1::RectF(r.left+8,r.top+8,r.right-8,r.bottom-94),12,1.0f);
            drawSkeletonRect(D2D1::RectF(r.left+18,r.bottom-78,r.right-60,r.bottom-62),5,0.9f);
            drawSkeletonRect(D2D1::RectF(r.left+18,r.bottom-28,r.left+140,r.bottom-16),4,0.7f);
        }
    target_->PopAxisAlignedClip();
    if (state.feed.items.empty() && !notice.empty()) {
        const float middle = (grid.top+layout.bottom())*0.5f;
        drawGlanceGlyph(viewport_.width*0.5f,middle-44,46,gray(0.6f,0.7f));
        textLine(notice,layout.left,middle+10,viewport_.width-2*layout.left,menu_font_.Get(),gray(0.80f),DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}
