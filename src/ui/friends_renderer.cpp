// Renderer: the right drawer's content (a plugin page, the dashboard or friends) and the
// list of friends.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "brand_icons.hpp"
#include "friends_layout.hpp"
#include "../friends/friend_networks.hpp"
#include "desktop_theme.hpp"
#include "desktop_view.hpp"
#include "palette.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

using palette::gray;

// What lies under a drawer `width` wide whose left edge has come to `x`, `progress` of the way in.
void Renderer::drawDrawerGround(float x, float width, float progress) {
    const float height = viewport_.height;
    // The drawer has 90% black beneath it; a smooth fade reaches the clear
    // scene one-third of a viewport away from its edge. With glass the scene under the drawer
    // is frosted and the black lets more of it through.
    if (desktop_style_) {
        // The desktop window: a solid side panel, as its other panels, over the dimmed window. It reaches a little
        // past the game's own panel, which may lie under it.
        const float pane = x - 5;
        brush(D2D1::ColorF(0.01f, 0.012f, 0.016f, 0.28f * progress));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, height), solid_.Get());
        drawSoftShadow(D2D1::RectF(pane, -60, viewport_.width + 60, height + 60), 0, 26, 0, 0.7f * progress);
        brush(desktop_theme::current().menu); // Motyw okna.
        target_->FillRectangle(D2D1::RectF(pane, 0, viewport_.width, height), solid_.Get());
        brush(palette::gray(1, 0.08f));
        target_->FillRectangle(D2D1::RectF(pane, 0, pane + 1, height), solid_.Get());
    } else if (flipped() && !context_->theme_scene) {
        // The light one: a white pane with an edge of its own; a fade would run into the white page.
        const float edge = std::min(1.0f, progress * 1.4f);
        { const OwnColours own(*this); brush(D2D1::ColorF(0.05f, 0.06f, 0.08f, 0.16f * progress)); target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, height), solid_.Get()); }
        drawSoftShadow(D2D1::RectF(x, -40, viewport_.width + 40, height + 40), 0, 34, 0, 0.22f * edge);
        brush(palette::gray(0.045f)); target_->FillRectangle(D2D1::RectF(x, 0, viewport_.width, height), solid_.Get());
        line(x, 0, x, height, palette::gray(1, 0.10f), 1);
    } else if (layered_) {
        // Over a game: frosting it would cost frames, so the pane is solid from its first moment (it slides in) and only
        // looks like frosted glass: a few wide, soft lights on it that stand still.
        const auto pane = D2D1::RectF(x, 0, viewport_.width, height);
        brush(D2D1::ColorF(0.050f, 0.056f, 0.070f));
        target_->FillRectangle(pane, solid_.Get());
        const auto accent = uiAccent();
        struct Light { float at_x, at_y, wide, high; D2D1_COLOR_F colour; float strength; };
        const Light lights[] = {
            {0.12f, 0.06f, 0.95f, 0.34f, D2D1::ColorF(0.44f, 0.58f, 0.86f), 0.17f},
            {0.96f, 0.36f, 0.80f, 0.30f, D2D1::ColorF(0.62f, 0.50f, 0.84f), 0.11f},
            {0.04f, 0.70f, 0.78f, 0.27f, D2D1::ColorF(accent.r, accent.g, accent.b), 0.07f},
            {0.80f, 1.00f, 1.00f, 0.32f, D2D1::ColorF(0.36f, 0.62f, 0.74f), 0.14f}};
        for (const auto& light : lights) {
            const auto tone = [&](float part) { return D2D1::ColorF(light.colour.r, light.colour.g, light.colour.b, light.strength * part); };
            const D2D1_GRADIENT_STOP stops[] = {{0, tone(1)}, {0.35f, tone(0.70f)}, {0.70f, tone(0.17f)}, {1, tone(0)}}; // Close to a bell.
            ComPtr<ID2D1RadialGradientBrush> glow;
            if (auto* collection = gradientStops(stops, 4); collection && SUCCEEDED(target_->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(x + width * light.at_x, height * light.at_y), {}, width * light.wide, height * light.high),
                    collection, glow.GetAddressOf())))
                target_->FillRectangle(pane, glow.Get());
        }
        line(x, 0, x, height, palette::gray(1, 0.14f), 1.0f);
    } else if (const bool frosted = frostPane(D2D1::RectF(x, 0, viewport_.width, height), progress); friends_backdrop_) {
        const float edge = viewport_.width - width;
        friends_backdrop_->SetStartPoint(D2D1::Point2F(edge - viewport_.width * drawer_style_.fade_fraction, 0));
        friends_backdrop_->SetEndPoint(D2D1::Point2F(edge, 0));
        friends_backdrop_->SetOpacity(progress * drawer_style_.opacity * (frosted ? 1.0f - 0.3f * (theme_main_target_ ? std::max(0.65f, glass_level_) : glass_level_) : 1.0f));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, height), friends_backdrop_.Get());
    }
}

void Renderer::drawFriends() {
    const float progress = smoothFade(context_->friends_progress);
    if (progress < 0.004f) return;
    if (context_->friends_docked) { drawFriendsPage(progress); return; }
    const bool rail = context_->side_panel.has_value() && !desktop_style_;
    const float width = side_panel::width(rail), height = viewport_.height;
    const float x = side_panel::left(viewport_.width, rail, progress), contents = x + (rail && context_->side_panel->rail_left ? side_panel::rail_width : 0);
#ifdef LAUNCHME_UI_TEST
    if (context_->scene_for_test) if (auto* scene = placeImage(240, context_->scene_for_test)) fillImage(*scene, D2D1::RectF(0, 0, viewport_.width, height), 0, 1);
#endif
    drawDrawerGround(x, width, progress);
    if (rail) {
        drawRecentApps(x, progress * smoothFade(context_->recent_fade));
        drawPanelRail(contents == x ? x + friends_layout::drawer_width : x, progress);
    }
    const float sf = rail ? smoothFade(context_->side_panel->section_fade) : 1.0f;
    const bool fade_content = sf < 0.996f && realizer_;
    D2D1_MATRIX_3X2_F saved_tx{};
    if (fade_content) {
        target_->GetTransform(&saved_tx);
        const auto clip = D2D1::RectF(contents, 0, contents + friends_layout::drawer_width, height);
        realizer_->PushLayer(D2D1::LayerParameters1(clip, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                    D2D1::IdentityMatrix(), sf), nullptr);
        target_->SetTransform(D2D1::Matrix3x2F::Translation(0, (1.0f - sf) * 12.0f) * saved_tx);
    }
    if (context_->plugin_drawer) drawPluginPage(contents, true);
    else if (context_->drawer_page) drawDrawerPage(contents);
    else if (context_->dashboard.list && context_->friend_chat) drawFriendChat(contents);
    else if (context_->dashboard.list) drawFriendsList(contents);
    else drawDashboard(contents);
    if (fade_content) {
        target_->SetTransform(saved_tx);
        realizer_->PopLayer();
    }
}

// A friend's conversation (friend_chat_view.hpp): Back and the name as the list's header, the
// messages as bubbles (theirs on the left, yours on the right) and the field with its Send button.
// The desktop window's Znajomi page (ViewContext::friends_docked): in the library's place beside the
// sidebar, the list on the left and the conversation (or what to do) beside it, in the window's theme.
void Renderer::drawFriendsPage(float progress) {
    const float dock_w = context_->friends_dock_right - context_->friends_dock_left, dock_h = context_->friends_dock_bottom - context_->friends_dock_top;
    if (dock_w <= 0 || dock_h <= 0) return;
    // As the docked Profil: the window's scale (a little smaller), at the dock's corner.
    D2D1_MATRIX_3X2_F base{};
    target_->GetTransform(&base);
    const auto saved = viewport_;
    const auto desk = desktopViewport();
    constexpr float compact = friends_layout::docked_scale;
    const float w = dock_w / compact, h = dock_h / compact;
    viewport_.scale = desk.scale * compact; viewport_.width = w; viewport_.height = h;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale) *
                          D2D1::Matrix3x2F::Translation(context_->friends_dock_left * desk.scale, context_->friends_dock_top * desk.scale));
    target_->PushAxisAlignedClip(D2D1::RectF(0, 0, w, h), D2D1_ANTIALIAS_MODE_ALIASED);
    const bool seamless = desktopSeamless(); // Szkło: the window's one background and light, no boxes of its own.
    const auto bg = seamless ? desktop_theme::current().app : desktop_theme::current().panel;
    brush(D2D1::ColorF(bg.r, bg.g, bg.b, std::min(1.0f, progress * 1.6f)));
    target_->FillRectangle(D2D1::RectF(0, 0, w, h), solid_.Get());
    const float list = friends_layout::drawer_width;
    if (seamless) { // The window's light, in the window's own space, where the page covers it.
        D2D1_MATRIX_3X2_F page{};
        target_->GetTransform(&page);
        const auto page_view = viewport_;
        viewport_ = desk;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(desk.scale, desk.scale));
        desktopWindowGlow(0.85f * std::min(1.0f, progress * 1.6f));
        target_->SetTransform(page);
        viewport_ = page_view;
    } else {
        const auto panel = desktop_theme::current().side;
        brush(D2D1::ColorF(panel.r, panel.g, panel.b, progress));
        target_->FillRectangle(D2D1::RectF(0, 0, list, h), solid_.Get());
        brush(D2D1::ColorF(1, 1, 1, 0.07f * progress));
        target_->FillRectangle(D2D1::RectF(list, 0, list + 1, h), solid_.Get());
    }
    drawFriendsList(0);
    if (context_->friend_chat) drawFriendChat(list, std::max(360.0f, w - list));
    else {
        const bool chat = context_->friends_chat_here;
        textLine(chat ? tr(L"Wybierz znajomego, aby porozmawiać") : tr(L"Wybierz znajomego, aby otworzyć czat w kliencie Steam"),
                 list + 40, h * 0.45f, w - list - 80, desktop_title_font_ ? desktop_title_font_.Get() : category_font_.Get(), palette::muted(0.9f * progress),
                 DWRITE_TEXT_ALIGNMENT_CENTER);
        if (!context_->friends_tabs.empty())
            textLine(tr(L"Znajomi z innych sieci otworzą się na stronie swojej sieci."), list + 40, h * 0.45f + (chat ? 36.0f : 64.0f), w - list - 80,
                     friend_status_font_.Get(), palette::muted(0.6f * progress), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (!chat) textLine(tr(L"Czat w Launchme działa z Aurelią: Ustawienia → Biblioteka → Steam."), list + 40, h * 0.45f + 36, w - list - 80,
                            friend_status_font_.Get(), palette::muted(0.6f * progress), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    target_->PopAxisAlignedClip();
    viewport_ = saved;
    target_->SetTransform(base);
}

// Profil's Back (profile_renderer.cpp), also the Znajomi page's. Desktop mode: none, as Ustawienia (the
// sidebar leaves the page); the title takes its place.
void Renderer::pageBack(D2D1_RECT_F back, float focus, bool hovered) {
    if (desktop_style_) return; // Pages of the window, as Ustawienia: the sidebar leaves them, no Back of their own.
    drawButtonGlass(back, 1, false, hovered);
    drawButtonFocus(back, focus);
    drawBackArrow(back, buttonInk(focus), 7.0f);
}

void Renderer::pageTitle(const std::wstring& title, D2D1_RECT_F back, float width) {
    const float cy = (back.top + back.bottom) * 0.5f;
    if (desktop_style_ && desktop_title_font_) { // Szczegóły's title: the desktop font at the window's size.
        constexpr float k = 1.0f / friends_layout::docked_scale;
        const float x = back.left + 4 * k; // Where Back would be: these pages have none (pageBack).
        D2D1_MATRIX_3X2_F base{};
        target_->GetTransform(&base);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(k, k, D2D1::Point2F(x, cy)) * base);
        textLine(title, x, cy, width / k, desktop_title_font_.Get(), palette::text());
        target_->SetTransform(base);
        return;
    }
    textLine(title, back.right + 18, cy, width, createProfileFonts() ? profile_title_font_.Get() : category_font_.Get(), palette::text());
}

void Renderer::drawFriendChat(float x, float width) {
    auto& s = *context_->friend_chat;
    const friend_chat::Layout layout{x, viewport_.height, width, context_->friends_docked};
    const auto back = layout.back();
    const auto back_rect = D2D1::RectF(back.left, back.top, back.right, back.bottom);
    if (!layout.page) { // The page needs none: the list stays beside the conversation.
        drawBackArrow(back_rect, drawButton(back_rect, s.back_focus ? 1.0f : 0.0f, 1, false, s.hover == 1), 6.0f);
    }
    // Who it is: the picture as in the list, then the name over one quiet line: what is happening, else what the friend is doing.
    const float picture_left = layout.page ? x + 26 : back.right + 14, title_left = picture_left + 58, title_mid = (back.top + back.bottom) * 0.5f;
    const float title_width = x + layout.width - 24 - title_left - (s.joinable ? 112 : 0);
    friendPicture(s.id, s.name, FriendNetwork::steam, D2D1::RectF(picture_left, title_mid - 22, picture_left + 44, title_mid + 22), 1);
    if (s.joinable) {
        const auto j = layout.join();
        const auto box = D2D1::RectF(j.left, j.top, j.right, j.bottom);
        brush(uiAccent()); target_->FillRoundedRectangle(pill(box), solid_.Get());
        textLine(tr(L"Dołącz"), box.left + 6, (box.top + box.bottom) * 0.5f, box.right - box.left - 12, friend_status_font_.Get(), inkOn(uiAccent(), 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    const bool problem = s.failed && !s.status.empty();
    textGroup(s.name, s.status.empty() ? s.presence : s.status, title_left, title_mid, title_width, friend_name_font_.Get(), color(0.95f, 0.95f, 0.95f),
              friend_status_font_.Get(), problem ? palette::danger() : color(0.62f, 0.62f, 0.62f), 1);
    // Messages, measured first: the newest stay in view while the list follows them.
    const auto log = layout.log();
    const float log_width = log.right - log.left, bubble_max = std::floor(log_width * 0.82f), pad_x = 14, pad_y = 10, gap = 8;
    struct Measured { float width = 0, height = 0; };
    std::vector<Measured> sizes(s.messages.size());
    float content = 0;
    for (size_t i = 0; i < s.messages.size(); ++i) {
        const auto& text = s.messages[i].text;
        const float inner = bubble_max - 2 * pad_x;
        const float h = paragraph(text, 0, 0, inner, friend_name_font_.Get(), palette::text(), 200, false);
        const float w = std::min(inner, std::ceil(textAdvance(text, friend_name_font_.Get())) + 2);
        sizes[i] = {w + 2 * pad_x, std::max(h, typeMetrics(friend_name_font_.Get()).line) + 2 * pad_y};
        content += sizes[i].height + gap;
    }
    s.content = content;
    const float visible = log.bottom - log.top, maximum = std::max(0.0f, content - visible);
    s.scroll = s.follow ? maximum : std::clamp(s.scroll, 0.0f, maximum);
    target_->PushAxisAlignedClip(D2D1::RectF(log.left - 2, log.top, log.right + 2, log.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // Fewer messages than the log holds sit at its bottom, next to the field.
    float y = log.top - s.scroll + std::max(0.0f, visible - content);
    for (size_t i = 0; i < s.messages.size(); ++i) {
        const auto& message = s.messages[i];
        const auto size = sizes[i];
        if (y + size.height >= log.top && y <= log.bottom) {
            const float left = message.self ? log.right - size.width : log.left;
            const auto box = D2D1::RectF(left, y, left + size.width, y + size.height);
            if (desktop_style_) { // The window's glass: one material, its own messages a little brighter.
                const settings_ui::Rect bubble{box.left, box.top, box.right, box.bottom};
                desktopFill(bubble, 16, gray(1, message.self ? 0.10f : 0.045f));
                desktopSpecularRim(bubble, 16, message.self ? 0.75f : 0.5f);
            } else {
                brush(message.self ? color(1, 1, 1, 0.16f) : color(1, 1, 1, 0.07f));
                target_->FillRoundedRectangle(corners::rect(box, 16, 16), solid_.Get());
            }
            paragraph(message.text, left + pad_x, y + pad_y, size.width - 2 * pad_x, friend_name_font_.Get(), palette::text(), 200);
        }
        y += size.height + gap;
    }
    if (s.messages.empty())
        textLine(s.busy ? tr(L"Wczytywanie rozmowy…") : tr(L"Brak wiadomości"), log.left + 2, log.bottom - 24, log_width, friend_status_font_.Get(), color(0.55f, 0.55f, 0.55f));
    target_->PopAxisAlignedClip();
    draw(ui::Scrollbar{.x = log.right + 6, .top = log.top, .bottom = log.top + visible, .offset = s.scroll, .range = maximum});
    // The field: a pill, brighter and outlined in the accent while it takes typing.
    const auto f = layout.field();
    const auto field = D2D1::RectF(f.left, f.top, f.right, f.bottom);
    const bool typing = !s.back_focus;
    if (desktop_style_) { // As the window's search field: a rounded glass field, a quiet accent line while typing.
        const settings_ui::Rect r{field.left, field.top, field.right, field.bottom};
        desktopFill(r, 12, gray(1, typing ? 0.065f : s.hover == 2 ? 0.055f : 0.04f));
        desktopSpecularRim(r, 12, 0.7f);
        if (typing) desktopStroke(r, 12, uiAccent(0.55f));
    } else {
        brush(color(1, 1, 1, typing ? 0.12f : s.hover == 2 ? 0.08f : 0.06f)); target_->FillRoundedRectangle(pill(field), solid_.Get());
        if (typing) { brush(uiAccent()); target_->DrawRoundedRectangle(pill(field), solid_.Get(), 1.5f); }
    }
    const float middle = (field.top + field.bottom) * 0.5f, text_left = field.left + 20, room = field.right - field.left - 40;
    const auto shown = s.input.size() > 80 ? L"…" + s.input.substr(s.input.size() - 79) : s.input;
    if (shown.empty()) textLine(tr(L"Wiadomość"), text_left, middle, room, friend_name_font_.Get(), color(0.5f, 0.5f, 0.5f));
    else textLine(shown, text_left, middle, room, friend_name_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_LEADING);
    if (typing && std::sin(elapsed_ * 4.0f) >= 0)
        textLine(L"│", text_left + std::min(room - 6, shown.empty() ? 0.0f : textAdvance(shown, friend_name_font_.Get())) - 2, middle, 20, friend_name_font_.Get(), palette::text());
    // Send: a round button with an arrow, faint while there is nothing to send.
    const auto send_box = layout.send();
    const auto send = D2D1::RectF(send_box.left, send_box.top, send_box.right, send_box.bottom);
    const bool ready = !s.input.empty() && !s.sending;
    D2D1_COLOR_F ink{};
    if (desktop_style_) {
        desktopCard({send.left, send.top, send.right, send.bottom}, 12, s.hover == 3 && ready ? 1.0f : 0.0f, 0);
        ink = gray(ready ? 0.92f : 0.45f);
    } else ink = drawButton(send, 0, 1, false, s.hover == 3 && ready, ready);
    const float cx = (send.left + send.right) * 0.5f, cy = (send.top + send.bottom) * 0.5f;
    line(cx - 7, cy, cx + 7, cy, ink, 2);
    line(cx + 1, cy - 6, cx + 7, cy, ink, 2);
    line(cx + 1, cy + 6, cx + 7, cy, ink, 2);
}

// The list of friends inside the drawer, opened from the dashboard's friends tile: Steam's, and those of
// the other connected accounts under tabs of their own.
void Renderer::friendPicture(uint64_t id, const std::wstring& name, FriendNetwork network, D2D1_RECT_F box, float alpha) {
    const float size = box.right - box.left, mid = (box.top + box.bottom) * 0.5f;
    const auto found = avatars_.find(id);
    if (found != avatars_.end() && found->second.bitmap) target_->DrawBitmap(found->second.bitmap.Get(), box, alpha);
    else {
        brush(color(0.133f, 0.133f, 0.133f, alpha)); // #222
        target_->FillRoundedRectangle(corners::rect(box, size * 0.17f, size * 0.17f), solid_.Get());
        if (!name.empty()) // No picture (yet): the name's first letter.
            textLine(std::wstring(1, static_cast<wchar_t>(towupper(name.front()))), box.left, mid, size, friend_name_font_.Get(), gray(0.62f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    // The network's mark: white on a dark disc in either interface, as any mark on a picture.
    const OwnColours own(*this);
    const auto source = network == FriendNetwork::xbox ? GameSource::xbox : network == FriendNetwork::epic ? GameSource::epic :
                        network == FriendNetwork::battlenet ? GameSource::battlenet : GameSource::steam;
    const auto centre = D2D1::Point2F(box.right - 4, box.bottom - 4);
    brush(color(0.07f, 0.075f, 0.085f, alpha));
    target_->FillEllipse(D2D1::Ellipse(centre, 11, 11), solid_.Get());
    desktopBrand(brand_icons::sourceKey(source), centre.x, centre.y, 13, color(0.96f, 0.96f, 0.96f, alpha));
}

void Renderer::drawFriendsList(float x) {
    const float width = friends_layout::drawer_width, height = viewport_.height;
    // Back button: same shape as the grid screens' one; B/Esc do the same.
    const bool page = context_->friends_docked;
    // A section of the side panel: titled and laid out in cards as its other sections, without a Back.
    const bool panel = !page && context_->side_panel;
    const float side = panel ? 24.0f : 18.0f, picture_left = panel ? 34.0f : 30.0f;
    const auto back = friends_layout::listBack(x, page);
    // Focus: one frame gliding between Back and the rows (ViewContext::drawer_glide, drawer-relative x).
    const auto& glide = context_->drawer_glide;
    // The desktop window's page: its rows as the window's glass cards (fill, light at the rim), not Tryb TV's pills.
    const bool glass_rows = page && desktop_style_;
    const auto rowPlate = [&](D2D1_RECT_F r, float alpha) {
        if (panel) { brush(gray(1, 0.1f)); target_->FillRoundedRectangle(corners::rect(r, 18, 18), solid_.Get()); return; }
        if (glass_rows) {
            const settings_ui::Rect card{r.left, r.top, r.right, r.bottom};
            desktopFill(card, 14, gray(1, alpha * 0.5f));
            desktopSpecularRim(card, 14, 0.8f);
            return;
        }
        brush(color(0.88f, 0.88f, 0.88f, alpha));
        target_->FillRoundedRectangle(r.bottom - r.top <= 64 ? pill(r) : corners::rect(r, 16, 16), solid_.Get());
    };
    const auto highlight = [&](float alpha) {
        if (!glide) return;
        rowPlate(D2D1::RectF(x + glide->left, glide->top, x + glide->right, glide->bottom), alpha);
    };
    highlight(0.13f);
    // Back: a glass circle with the dot; the focus frame gliding onto it marks it as well.
    const bool back_focus = context_->friends_back || (!context_->friends_tabs_focus && context_->friends && context_->friends->friends.empty());
    if (page) { // The docked Profil's Back and title.
        pageBack(D2D1::RectF(back.left, back.top, back.right, back.bottom), back_focus ? 1.0f : 0.0f, false);
        pageTitle(tr(L"Znajomi"), D2D1::RectF(back.left, back.top, back.right, back.bottom), width - (back.right - x) - 40);
    } else if (panel) {
        textLine(tr(L"Znajomi"), x + side, (back.top + back.bottom) * 0.5f, width - 2 * side, sidebar_font_.Get(), gray(0.96f));
    } else {
        const auto back_r = D2D1::RectF(back.left, back.top, back.right, back.bottom);
        drawBackArrow(back_r, drawButton(back_r, back_focus ? 1.0f : 0.0f, 1, false), 6.0f);
        textLine(tr(L"Znajomi"), back.right + 14, (back.top + back.bottom) * 0.5f, width - (back.right - x) - 40, category_font_.Get(), color(0.93f, 0.93f, 0.93f));
    }
    const bool tabs = !context_->friends_tabs.empty();
    if (tabs) {
        const int count = static_cast<int>(context_->friends_tabs.size());
        const auto first = friends_layout::tab(x, 0, count), last = friends_layout::tab(x, count - 1, count);
        brush(gray(1, 0.055f));
        target_->FillRoundedRectangle(pill(D2D1::RectF(first.left, first.top, last.right, last.bottom)), solid_.Get());
        for (int i = 0; i < count; ++i) {
            const auto t = friends_layout::tab(x, i, count);
            const bool active = i == context_->friends_tab;
            if (active) { brush(context_->friends_tabs_focus ? uiAccent() : gray(1, 0.16f)); target_->FillRoundedRectangle(pill(D2D1::RectF(t.left + 3, t.top + 3, t.right - 3, t.bottom - 3)), solid_.Get()); }
            labelLine(context_->friends_tabs[static_cast<size_t>(i)], t.left + 4, (t.top + t.bottom) * 0.5f, t.right - t.left - 8, friend_status_font_.Get(),
                     active ? (context_->friends_tabs_focus ? inkOn(uiAccent()) : gray(0.97f)) : palette::muted(0.9f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    const float header = friends_layout::listTop(tabs);
    const auto card = [&](float top) { // One friend's, as drawDrawerPage's.
        const auto shape = corners::rect(D2D1::RectF(x + side, top + 5, x + width - side, top + friends_layout::row_height - 5), 18, 18);
        brush(flipped() ? cardFill() : gray(1, 0.065f)); target_->FillRoundedRectangle(shape, solid_.Get());
        brush(gray(1, 0.12f)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1);
    };
    if (context_->friends_loading && panel) {
        for (float top = header - 5; top + friends_layout::row_height < std::min(height - 16, header + 6 * friends_layout::row_height); top += friends_layout::row_height) {
            card(top);
            const float ax = x + picture_left, tx = x + 101, tw = width - 150;
            drawSkeletonRect(D2D1::RectF(ax, top + 14, ax + 52, top + 66), 9, 1);
            drawSkeletonRect(D2D1::RectF(tx, top + 24, tx + tw * 0.6f, top + 37), 6, 1);
            drawSkeletonRect(D2D1::RectF(tx, top + 46, tx + tw * 0.36f, top + 56), 5, 0.85f);
        }
        return;
    }
    if (context_->friends_loading) {
        // Loading: six avatar + two-line skeleton rows with sweeping shimmer.
        for (int i = 0; i < 6; ++i) {
            const float top = header + 10.0f + static_cast<float>(i) * 68.0f;
            if (top + 52.0f > height - 16.0f) break;
            const float ax = x + 26.0f;
            drawSkeletonRect(D2D1::RectF(ax, top + 6.0f, ax + 44.0f, top + 50.0f), 22.0f, 1.0f);
            const float tx = ax + 58.0f, tw = std::max(80.0f, width - 108.0f);
            drawSkeletonRect(D2D1::RectF(tx, top + 12.0f, tx + tw * (i % 2 ? 0.52f : 0.68f), top + 25.0f), 6.0f, 1.0f);
            drawSkeletonRect(D2D1::RectF(tx, top + 33.0f, tx + tw * (i % 3 == 0 ? 0.42f : 0.34f), top + 43.0f), 5.0f, 0.85f);
        }
        return;
    }
    if (!context_->friends || !context_->friends->error.empty()) {
        const auto value = context_->friends ? context_->friends->error : std::wstring(tr(L"Brak danych Steam"));
        paragraph(value, x + 26, header + 18, width - 50, toast_sub_font_.Get(), color(0.78f, 0.78f, 0.78f), 4);
        return;
    }
    const auto& people = context_->friends->friends;
    if (people.empty()) {
        text(tr(L"Lista znajomych jest pusta"), x + 26, header + 18, width - 50, 36,
             toast_sub_font_.Get(), color(0.71f, 0.71f, 0.71f));
        return;
    }
    target_->PushAxisAlignedClip(D2D1::RectF(x + 1, header, viewport_.width, height - 12),
                                 D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float y = header + 11.0f - context_->friends_scroll_glide.value_or(static_cast<float>(context_->friends_scroll));
    constexpr const wchar_t* headings[] = {trKey(L"Grają teraz"), trKey(L"Dostępni"), trKey(L"Niedostępni"), trKey(L"Bez statusu")};
    const bool together = tabs && context_->friends_tab == 0; // Everyone at once: each row says which network it is from.
    for (int group = 0; group < friends_layout::groups; ++group) {
        const auto matches = [group](const FriendInfo& person) { return friends_layout::group(person) == group; };
        const size_t count = static_cast<size_t>(std::count_if(people.begin(), people.end(), matches));
        if (!count) continue;
        if (y >= header - 9 && y <= height)
            text(std::wstring(tr(headings[group])) + L"  " + std::to_wstring(count), x + (panel ? side + 2 : 30), y + (panel ? 15 : 13), width - 55, 33,
                 panel ? friend_status_font_.Get() : friend_section_font_.Get(), panel ? gray(0.68f) : color(0.78f, 0.78f, 0.78f));
        y += friends_layout::section_height;
        for (size_t index = 0; index < people.size(); ++index) {
            const auto& person = people[index];
            if (!matches(person)) continue;
            if (y + friends_layout::row_height >= header && y < height - 8) {
                if (panel) card(y);
                if (!glide && !context_->friends_back && !context_->friends_tabs_focus && index == context_->friends_cursor)
                    rowPlate(D2D1::RectF(x + side, y + 5, x + width - (panel ? side : 17), y + friends_layout::row_height - 5), 0.13f);
                const float ax = x + picture_left, ay = y + 14;
                friendPicture(person.id, person.name, person.network, D2D1::RectF(ax, ay, ax + 52, ay + 52));
                // Dołącz: the way into a game Steam says can be joined.
                const bool join = !friend_networks::joinAddress(person).empty();
                if (join) {
                    const auto b = friends_layout::joinButton(x, y);
                    const auto box = D2D1::RectF(b.left, b.top, b.right, b.bottom);
                    const bool chosen = !context_->friends_back && !context_->friends_tabs_focus && index == context_->friends_cursor;
                    const auto fill = uiAccent(chosen ? 1.0f : 0.22f);
                    brush(fill); target_->FillRoundedRectangle(pill(box), solid_.Get());
                    textLine(tr(L"Dołącz"), box.left + 6, (box.top + box.bottom) * 0.5f, box.right - box.left - 12, friend_status_font_.Get(),
                             chosen ? inkOn(uiAccent(), 1) : gray(0.95f), DWRITE_TEXT_ALIGNMENT_CENTER);
                }
                // Name and status as one group on the avatar's centre line.
                const float shade = group == 0 ? 0.79f : 0.62f;
                // The mark on the picture says which network it is; one that gives no status is named instead.
                const auto status = together && person.status < 0 ? friend_networks::name(person.network) : friend_networks::statusText(person);
                textGroup(person.name, status,
                          x + 101, ay + 26, width - (panel ? 140 : 122) - (join ? 100 : 0), friend_name_font_.Get(), color(0.95f, 0.95f, 0.95f),
                          friend_status_font_.Get(), color(shade, shade, shade), 1);
            }
            y += friends_layout::row_height;
        }
    }
    target_->PopAxisAlignedClip();
}
