#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "brand_icons.hpp"
#include "desktop_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>

namespace {
using palette::gray;
using render_detail::box;
D2D1_COLOR_F rgb(uint32_t color) {
    return D2D1::ColorF(((color >> 16) & 255) / 255.0f, ((color >> 8) & 255) / 255.0f, (color & 255) / 255.0f);
}
float middle(settings_ui::Rect r) { return (r.top + r.bottom) * 0.5f; }
}

bool Renderer::drawSystemLogo(const std::wstring& file, D2D1_RECT_F box, float alpha) { return drawAsset(L"systems", file, box, alpha); }

void Renderer::drawAvatar(const std::string& name, D2D1_RECT_F r, float alpha) {
    const float size = std::min(r.right - r.left, r.bottom - r.top);
    const auto centre = D2D1::Point2F((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f);
    // The disc's colour comes from the name, so a person keeps it everywhere.
    static constexpr std::array<uint32_t, 8> discs{0x2F4B7C, 0x5B3F8C, 0x8A3D62, 0x9A4A2F, 0x7A6420, 0x2F6B4F, 0x23687A, 0x4A5568};
    uint32_t hash = 2166136261u;
    for (const char c : name) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
    const OwnColours own(*this);
    auto disc = rgb(discs[hash % discs.size()]);
    disc.a = alpha;
    brush(disc);
    target_->FillEllipse(D2D1::Ellipse(centre, size * 0.5f, size * 0.5f), solid_.Get());
    const float half = size * 0.39f;
    drawAsset(L"avatars", std::wstring(name.begin(), name.end()) + L".png", D2D1::RectF(centre.x - half, centre.y - half, centre.x + half, centre.y + half), alpha);
}

bool Renderer::drawAsset(const wchar_t* kind, const std::wstring& file, D2D1_RECT_F box, float alpha) {
    const std::wstring key = std::wstring(kind) + L":" + file;
    auto found = platform_badges_.find(key);
    if (found == platform_badges_.end()) {
        // Beside the program (or in ../share/launchme on Linux). An empty entry: none, not asked again.
        wchar_t program[32768]{};
        GetModuleFileNameW(nullptr, program, static_cast<DWORD>(std::size(program)));
        const auto folder = std::filesystem::path(program).parent_path();
        std::vector<uint8_t> bytes;
        for (const auto& place : {folder / L"assets" / kind, folder / L".." / L"share" / L"launchme" / L"assets" / kind}) {
            std::ifstream input(place / file, std::ios::binary);
            if (!input) continue;
            bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            if (!bytes.empty()) break;
        }
        platform_badges_[key];
        if (!bytes.empty()) setPlatformBadge(key, std::move(bytes));
        found = platform_badges_.find(key); // Decoded at once: drawn this frame.
    }
    auto& cover = found->second;
    if (!cover.bitmap && cover.loaded()) createBitmap(cover); // Picks up its decoded pixels.
    if (!cover.bitmap) return false;
    const auto size = cover.bitmap->GetSize();
    if (size.width < 1 || size.height < 1) return false;
    const float w = box.right - box.left, h = box.bottom - box.top;
    const float scale = std::min(w / size.width, h / size.height);
    const float dw = size.width * scale, dh = size.height * scale;
    const float x = box.left + (w - dw) * 0.5f, y = box.top + (h - dh) * 0.5f;
    drawLogo(cover, D2D1::RectF(x, y, x + dw, y + dh), alpha, D2D1::RectF(0, 0, size.width, size.height));
    return true;
}

// Type scale: heading (settings_heading_font_), row title (category_font_), value
// (menu_font_), description (settings_body_font_), control caption (menu_font_).
// Every row is a title/description group centred on the row's centre line; the
// controls on the right share that line. No rules or dividers: fills and focus
// outlines carry the structure.
void Renderer::drawSettingsMode(settings_ui::Rect r, bool basic, bool focused, IDWriteTextFormat* font) {
    const float radius = (r.bottom - r.top) * 0.5f, half = (r.right - r.left) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
    brush(gray(1, 0.09f)); target_->FillRoundedRectangle(corners::rect(box(r), radius, radius), solid_.Get());
    const float left = basic ? r.left : r.left + half;
    brush(focused ? buttonFill() : gray(1, 0.17f));
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left + 3, r.top + 3, left + half - 3, r.bottom - 3), radius - 3, radius - 3), solid_.Get());
    for (int side = 0; side < 2; ++side) {
        const bool on = (side == 0) == basic;
        textLine(side == 0 ? tr(L"Podstawowe") : tr(L"Zaawansowane"), r.left + side * half + 6, cy, half - 12, font,
                 on && focused ? buttonInk(1) : gray(on ? 0.97f : 0.62f), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

void Renderer::drawSettings() {
    using namespace settings_ui;
    target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f)));
    // The last game's background, frosted and dimmed behind the whole screen (Efekt szkła).
    drawBackground();
    drawFrostedBackdrop(1);
    if (!context_->settings_rows) return;
    const auto& rows = *context_->settings_rows;
    const auto& state = context_->settings_state;
    const auto layout = Layout::of(viewport_.width, viewport_.height, state, rows);
    const float left = layout.contentLeft(), right = layout.contentRight();
    const float list_top = layout.listTop(), list_bottom = layout.listBottom();
    const auto accent = uiAccent();
    const auto fill = [&](Rect r, D2D1_COLOR_F ink, float radius = 12) {
        brush(ink);
        target_->FillRoundedRectangle(corners::rect(box(r), radius, radius), solid_.Get());
    };
    const auto outline = [&](Rect r, D2D1_COLOR_F ink, float thickness = 1.0f, float radius = 12) {
        brush(ink);
        target_->DrawRoundedRectangle(corners::rect(box(r), radius, radius), solid_.Get(), thickness);
    };
    // Match the TV editor's buttons. A long caption moves when selected.
    const auto centered = [&](const std::wstring& value, Rect r, D2D1_COLOR_F ink, bool active = false) {
        fadingLine(value, r.left, middle(r), r.right - r.left, menu_font_.Get(), ink, active, DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    // PSfive's pills: glass over the frosted backdrop, the focused one white. Returns the ink.
    const auto button = [&](Rect r, bool focused, bool hovered, bool enabled = true) {
        return drawButton(box(r), focused && enabled ? 1.0f : 0.0f, 1, false, hovered, enabled);
    };
    const auto faint = [](D2D1_COLOR_F ink, float alpha) { ink.a *= alpha; return ink; };
    const auto chevron = [&](float x, float y, int direction, D2D1_COLOR_F ink) {
        line(x - 4 * direction, y - 6, x + 2 * direction, y, ink, 1.8f);
        line(x + 2 * direction, y, x - 4 * direction, y + 6, ink, 1.8f);
    };
    const auto shapePreview = [&](float x, float y, int choice) {
        const auto shape = tileShape(D2D1::RectF(x, y - 17, x + 34, y + 17), static_cast<AppSettings::TileShape>(choice));
        if (!shape) return;
        brush(uiAccent(0.22f)); target_->FillGeometry(shape.Get(), solid_.Get());
        brush(accent); target_->DrawGeometry(shape.Get(), solid_.Get(), 1.6f);
    };
    // locked: the state cannot be changed here (drawn fainter).
    const auto toggle = [&](float toggle_right, float y, float on, bool locked = false) {
        draw(ui::Switch{.right = toggle_right, .y = y, .on = on, .locked = locked});
    };
    // Glyphs drawn as strokes so they sit exactly on the centre of their button.
    const auto sign = [&](Rect r, bool plus, D2D1_COLOR_F ink) {
        const float x = (r.left + r.right) * 0.5f, y = middle(r);
        line(x - 6, y, x + 6, y, ink, 1.8f);
        if (plus) line(x, y - 6, x, y + 6, ink, 1.8f);
    };
    // The platforms' and plugins' cog (Opcje) centred in its button.
    const auto drawCog = [&](Rect cog, D2D1_COLOR_F ink) {
        desktopGlyph(desktop_ui::glyph::settings, (cog.left + cog.right) * 0.5f, middle(cog), 23, ink);
    };

    const auto heading = settings_heading_font_.Get(), body = settings_body_font_.Get();
    // "Włączone"/"Wyłączone" right-aligned to `label_right`, the same width and ink for every switch.
    const auto stateLabel = [&](bool on, bool locked, float label_right, float y) {
        textLine(on ? tr(L"Włączone") : tr(L"Wyłączone"), label_right - 148, y, 148, body, palette::stateLabel(locked),
                 DWRITE_TEXT_ALIGNMENT_TRAILING);
    };
    // Keep a little light in the rail over dark artwork while still shading a bright backdrop.
    const float edge = layout.icons_top ? 0.0f : layout.railRight() + 8;
    const bool frosted = glass_level_ > 0.001f;
    brush(frosted ? D2D1::ColorF(0.073f, 0.078f, 0.088f, 0.4f) : D2D1::ColorF(0.065f, 0.07f, 0.08f, 1));
    target_->FillRectangle(D2D1::RectF(0, 0, edge, viewport_.height), solid_.Get());
    const auto& motion = context_->settings_motion;
    const float solid = motion ? motion->rail_focus : (state.options || state.pageBackFocused() || state.modeFocused()) ? 0.0f : 1.0f;
    if (layout.icons_top) drawSettingsTopRail(layout, solid);
    else {
    // The heading beside Back (a dot at the top, as on the other screens).
    textGroup(tr(L"Ustawienia"), {}, 108, Layout::heading_cap_top, layout.railRight() - 114, heading, gray(0.96f), body, gray(0.55f), 1, true);
    // Rail pill: solid white while the rail has focus, a faint fill while the rows do. It glides
    // between categories and down to Back (context_->settings_motion, src/app/focus_motion.cpp);
    // labels under it turn dark as it passes.
    const auto back = layout.backButton();
    const auto pill_target = state.backFocused() ? back : layout.categoryRail(state.category);
    const Rect pill{pill_target.left, motion ? motion->pill_top : pill_target.top, pill_target.right, motion ? motion->pill_bottom : pill_target.bottom};
    drawButtonGlass(box(back), 1, false); // Back: a glass pill, the rail's white pill glides onto it.
    fill(pill, gray(std::lerp(1.0f, 0.91f, solid), std::lerp(0.11f, 1.0f, solid)), (pill.bottom - pill.top) * 0.5f);
    // Labels light everywhere, then dark again clipped to the solid pill: the colour flips exactly
    // under the pill's edge while it slides.
    const auto labels = [&](bool on_pill) {
        for (int i = 0; i < static_cast<int>(categories.size()); ++i) {
            if (!settings_ui::categoryOpen(i)) continue;
            const auto r = layout.categoryRail(i);
            const float y = middle(r);
            const bool active = state.category == i;
            const float base = active ? 0.96f : 0.57f;
            const auto ink = gray(on_pill ? std::lerp(base, 0.08f, solid) : base);
            drawSettingsIcon(i, r.left + 34, y, ink);
            labelLine(tr(categories[i].title), r.left + 62, y, r.right - r.left - 74, category_font_.Get(), ink);
        }
        drawBackArrow(box(back), gray(on_pill ? std::lerp(0.96f, 0.08f, solid) : 0.96f, 0.92f), 6.0f);
    };
    labels(false);
    if (solid > 0.004f) {
        target_->PushAxisAlignedClip(box(pill), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        labels(true);
        target_->PopAxisAlignedClip();
    }
    }

    // Heading with its description directly beneath (one line); Layout::listTop() leaves the same gap below either.
    float heading_left = left;
    if (state.subpage()) {
        const auto back_button = layout.pageBack();
        const auto ink = drawButton(box(back_button), state.pageBackFocused() ? 1.0f : 0.0f, 1, false);
        drawBackArrow(box(back_button), ink, 6.0f);
        heading_left = back_button.right + 16;
    }
    if (layout.icons_top && !state.subpage())
        textLine(tr(categories[state.category].description), left, layout.categoryRail(state.category).bottom + 30, right - left, body, gray(0.6f));
    else textGroup(context_->settings_title.empty() ? tr(categories[state.category].title) : context_->settings_title,
              context_->settings_title.empty() ? std::wstring(tr(categories[state.category].description)) :
                                                 (context_->settings_parent.empty() ? std::wstring(tr(categories[state.category].title)) : context_->settings_parent),
              heading_left, layout.headingCap(),
              right - heading_left - (context_->settings_mode && !layout.icons_top ? Layout::mode_width + 24 : 0), heading, gray(0.96f), body, gray(0.55f), 1, true, heading_group_gap);
    if (context_->settings_mode) drawSettingsMode(layout.modeSwitch(), *context_->settings_mode, state.modeFocused(), friend_section_font_.Get());
    target_->PushAxisAlignedClip(D2D1::RectF(left - 3, list_top - 2, right + 3, list_bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // The list scrolls and the row highlight moves smoothly (settings_motion); hit tests use the targets.
    const bool row_motion = motion && motion->rows;
    const float scroll = row_motion ? motion->scroll : state.offset();
    if (layout.head > 0 && !rows.empty() && rows.front().hero)
        if (const auto r = layout.hero(scroll); r.bottom > list_top) drawSettingsHero(*rows.front().hero, box(r), true);
    for (const int i : layout.sections) {
        const float y = layout.row(i, scroll).top - Layout::section_label;
        if (y > list_top - 20 && y < list_bottom + 20)
            textLine(rows[i].section, left + 4, y, right - left, friend_section_font_.Get(), gray(0.58f));
    }
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        auto r = layout.row(i, scroll);
        if (tiled(rows[i].control)) continue; // Its tiles are the cards.
        if (r.bottom < list_top || r.top >= list_bottom) continue;
        // An open accordion section's rows sit inset under its heading, joined by a thin line.
        if (rows[i].indent > 0) {
            fill({r.left + 14, r.top - (layout.rowStep() - (layout.compact ? Layout::compact_height : Layout::row_height)), r.left + 17, r.bottom},
                 gray(1, 0.08f), 1.5f);
            r.left += 36.0f * static_cast<float>(rows[i].indent);
        }
        draw(ui::Card{.r = r, .lit = rows[i].control == Control::fold ? 0.35f : 0.0f});
        if (context_->settings_flash_row == i && context_->settings_flash_level > 0.004f) {
            fill(r, uiAccent(0.20f * context_->settings_flash_level), 16);
            outline(r, uiAccent(0.92f * context_->settings_flash_level), 2.0f, 16);
        }
    }
    if (!state.pageBackFocused() && !state.modeFocused() && !rows.empty() && 1.0f - solid > 0.004f && !tiled(rows[state.row()].control)) {
        const float row_top = list_top + (row_motion ? motion->row : layout.rowOffset(state.row())) - scroll;
        const float row_left = left + 36.0f * static_cast<float>(rows[state.row()].indent);
        const Rect highlight{row_left, row_top, right, row_top + (row_motion ? motion->height : layout.rowHeight(state.row()))};
        const float shown = 1.0f - solid;
        // A lighter card, no outline; the accent frame only while the row's value is being edited.
        fill(highlight, gray(1, 0.10f * shown), 16);
        if (rows[state.row()].lifted) {
            // Being moved: a glow around the row (it breathes slowly), then the accent frame.
            const float breath = 0.75f + 0.25f * std::sin(elapsed_ * 3.0f);
            for (int ring = 4; ring >= 1; --ring) {
                const float spread = 3.0f * static_cast<float>(ring);
                outline({highlight.left - spread, highlight.top - spread, highlight.right + spread, highlight.bottom + spread},
                        uiAccent(0.10f * breath * shown * (5 - ring) / 4.0f), 5.0f, 16 + spread);
            }
            fill(highlight, uiAccent(0.10f * shown), 16);
            outline(highlight, accent, 3.0f, 16);
        } else if (context_->settings_hold > 0 && state.options) {
            // A / Enter held: the frame charges up to the lift, a bar fills along the bottom.
            const float charge = context_->settings_hold;
            outline(highlight, uiAccent(charge), 1.0f + 2.0f * charge, 16);
            fill({highlight.left + 16, highlight.bottom - 5, highlight.left + 16 + (highlight.right - highlight.left - 32) * charge, highlight.bottom - 2},
                 accent, 1.5f);
        } else if (state.editing && !Layout::hasDangerBadge(rows[state.row()])) outline(highlight, accent, 1.5f, 16);
    }
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const auto& item = rows[i];
        const auto r = layout.row(i, scroll);
        if (r.bottom < list_top || r.top >= list_bottom) continue;
        const float y = Layout::middle(r);
        const bool selected = state.options && state.row() == i;
        const bool hovered = context_->settings_hover_row == i;
        const bool badge_focused = selected && dangerFocused(state, item);
        const bool control_focus = selected && !badge_focused && (state.editing || item.control == Control::action);
        float text_left = r.left + 24 + 36.0f * static_cast<float>(item.indent);
        // Platforms: the store's mark in a fixed-width column, so every name starts at one line.
        if (item.control == Control::platform && item.id == Id::pc_platform) {
            desktopBrand(brand_icons::sourceKey(item.source), text_left + 18, y, 34, gray(item.locked ? 0.5f : 0.9f));
            text_left += 60;
        } else if (optionsTile(item)) {
            desktopBrand("retroarch", text_left + 18, y, 34, gray(0.9f)); // Emulacja among the platforms.
            text_left += 60;
        } else if (!item.logo.empty()) {
            // Emulacja's systems: the console's logo in a fixed-width column (RetroArch's mark while it loads).
            if (!drawSystemLogo(item.logo, D2D1::RectF(text_left, y - 17, text_left + 124, y + 17), 0.92f))
                desktopBrand("retroarch", text_left + 62, y, 34, gray(0.9f));
            text_left += 144;
        } else if (!item.app.empty()) {
            drawAppMark(item.app, D2D1::RectF(text_left, y - 24, text_left + 48, y + 24), 12);
            text_left += 66;
        } else if (!item.avatar.empty()) {
            drawAvatar(item.avatar, D2D1::RectF(text_left, y - 26, text_left + 52, y + 26));
            text_left += 70;
        } else if (item.cover_slot >= 0) {
            drawStorageCover(item.cover_slot, D2D1::RectF(text_left, y - 28, text_left + 56, y + 28), 10.0f);
            text_left += 72;
        } else if (item.icon) {
            draw(ui::IconTile{.r = {text_left, y - 24, text_left + 48, y + 24}, .icon = item.icon, .radius = 12.0f});
            text_left += 64;
        }
        const int size_steps = sizeSteps(item.id);
        const bool stepped_size = size_steps > 1;
        if (item.id == Id::theme_studio) {
            // Prominent featured banner for Dostosuj wygląd with a live preview of the current TV dashboard.
            const float rad = 18.0f;
            const auto card = corners::rect(box(r), rad, rad);
            const D2D1_GRADIENT_STOP stops[] = {
                {0.0f, uiAccent(selected ? 0.24f : hovered ? 0.17f : 0.12f)},
                {0.55f, uiAccent(selected ? 0.12f : 0.06f)},
                {1.0f, gray(1, selected ? 0.07f : 0.03f)}
            };
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> grad_stops;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> grad;
            if (SUCCEEDED(createStops(stops, 3, grad_stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.right, r.bottom)),
                                                             grad_stops.Get(), grad.GetAddressOf()))) {
                target_->FillRoundedRectangle(card, grad.Get());
            } else {
                fill(r, uiAccent(selected ? 0.18f : 0.10f), rad);
            }
            outline(r, uiAccent(selected ? 0.90f : hovered ? 0.56f : 0.34f), selected ? 2.2f : 1.25f, rad);

            // Live miniature preview of the currently active TV dashboard on the left.
            const float pad = 16.0f;
            const float ph = (r.bottom - r.top) - 2.0f * pad;
            const float pw = std::min((r.right - r.left) * 0.34f, ph * 16.0f / 9.0f);
            const D2D1_RECT_F preview = D2D1::RectF(r.left + pad, r.top + pad, r.left + pad + pw, r.bottom - pad);
            drawLayoutScene(item.choice, preview, (selected || hovered) ? elapsed_ : 0.0f, (selected || hovered) ? 1.0f : 0.78f);
            brush(uiAccent(selected ? 0.65f : 0.28f));
            target_->DrawRoundedRectangle(corners::rect(preview, 12.0f, 12.0f), solid_.Get(), 1.3f);

            // Prominent primary CTA button on the right.
            const auto cta_label = item.value.empty() ? std::wstring(tr(L"Otwórz")) : item.value;
            const float cta_w = std::clamp(textAdvance(cta_label, action_font_.Get()) + 64.0f, 156.0f, 250.0f);
            const float cta_h = 48.0f;
            const D2D1_RECT_F cta = D2D1::RectF(r.right - pad - 8.0f - cta_w, y - cta_h * 0.5f, r.right - pad - 8.0f, y + cta_h * 0.5f);
            const auto cta_ink = drawPrimary(cta, selected ? 1.0f : 0.0f, 1.0f, hovered);
            textLine(cta_label, cta.left + 14.0f, y, cta_w - 28.0f, action_font_.Get(), cta_ink, DWRITE_TEXT_ALIGNMENT_CENTER);

            // Active dashboard pill, bold heading, and description in the middle.
            const float info_l = preview.right + 26.0f;
            const float info_w = std::max(80.0f, cta.left - 24.0f - info_l);
            float title_y = r.top + 66.0f;
            if (!item.badge.empty()) {
                draw(ui::Chip{.text = item.badge, .left = info_l, .y = r.top + 38.0f, .tone = ui::Tone::accent});
                title_y = r.top + 78.0f;
            }
            textLine(item.title, info_l, title_y, info_w, settings_heading_font_.Get(), gray(0.98f));
            if (!item.description.empty()) {
                paragraph(item.description, info_l, title_y + 24.0f, info_w, body, gray(selected ? 0.78f : 0.64f), 2);
            }
            continue;
        }
        if (item.control == Control::avatar) {
            drawCompanionPreviews(layout, item, i, scroll, selected);
            continue;
        }
        if (item.control == Control::layout) {
            textGroup(item.title, item.description, text_left, r.top + 22, r.right - text_left - 24,
                      category_font_.Get(), gray(0.93f), body, gray(0.52f), 1, true);
            drawSettingsLayouts(layout, i, scroll, selected);
            continue;
        }
        if (item.control == Control::pictures) {
            textGroup(item.title, item.description, text_left, r.top + 22, r.right - text_left - 24, category_font_.Get(), gray(0.93f), body, gray(0.52f), 1, true);
            drawSettingsPictures(layout, i, scroll, selected && 1.0f - solid > 0.004f);
            continue;
        }
        if (tiled(item.control)) {
            drawSettingsTiles(layout, item, i, scroll, selected && 1.0f - solid > 0.004f);
            continue;
        }
        const float controls_left = hasOptionsButton(item.id) ? r.right - Layout::options_controls - Layout::dangerRoom(item) :
                                    (item.control == Control::action && Layout::hasDangerBadge(item)) ? layout.actionButton(i, scroll, item).left :
                                    layout.controlsLeft(item.control);
        // What the row has room for: thin rows (DRM-free games) one line of description; a row with
        // tags (plugins) the lines fitSettingsDescriptions made room for, the tags under them; a dense
        // row without the focus its detail line; the rest ends with an ellipsis.
        const bool dense = item.dense && !selected;
        const int description_lines = layout.compact || dense ? 1 : !item.tags.empty() ? (item.lines > 2 ? item.lines - 1 : 1) : std::max(2, item.lines);
        const float badge_room = (item.badge.empty() || item.badge_danger) ? 0.0f : Layout::badge_space;
        textGroup(item.title, dense ? item.detail : item.description, text_left, y - (!item.tags.empty() ? 12.0f : item.progress >= 0 ? 7.0f : 0.0f),
                  controls_left - (stepped_size ? 72 : 24) - badge_room - text_left, category_font_.Get(),
                  item.locked ? gray(0.93f, 0.36f) : gray(item.faded ? 0.56f : 0.93f), body,
                  item.locked ? gray(0.52f, 0.42f) : gray(dense ? 0.46f : 0.52f), description_lines);
        // The badge: the game's own value (resettable with pad X / Delete), or the trailing red trash button.
        if (!item.badge.empty()) {
            const auto b = layout.badge(i, scroll, item);
            const bool resettable = !item.reset.empty();
            const bool badge_hover = resettable && context_->settings_hover_badge == i;
            if (item.badge_danger) {
                const bool icon_only = Layout::isIconBadge(item);
                const bool active = badge_hover || badge_focused;
                if (icon_only) {
                    fill(b, palette::dangerFill(badge_focused ? 0.30f : badge_hover ? 0.24f : 0.11f), 11.0f);
                    outline(b, palette::dangerStrong(badge_focused ? 0.98f : badge_hover ? 0.80f : 0.28f),
                            badge_focused ? 2.2f : 1.1f, 11.0f);
                    desktopGlyph(desktop_ui::glyph::remove, (b.left + b.right) * 0.5f, y, 18.0f,
                                 palette::danger(active ? 1.0f : 0.88f));
                } else {
                    if (badge_focused) outline(b, gray(1), 2.2f, 11.0f);
                    const OwnColours own(*this);
                    fill(b, palette::dangerFill(active ? 1.0f : 0.9f), 11.0f);
                    // The bin and the word, in the middle.
                    const float word = std::min(textAdvance(item.badge, toast_sub_font_.Get()) + 2, b.right - b.left - 40), start = (b.left + b.right - word - 24) * 0.5f;
                    desktopGlyph(desktop_ui::glyph::remove, start + 8.0f, y, 16.0f, gray(1));
                    labelLine(item.badge, start + 24.0f, y, word, toast_sub_font_.Get(), gray(1), DWRITE_TEXT_ALIGNMENT_LEADING);
                }
            } else {
                fill(b, uiAccent(badge_hover ? 0.32f : 0.16f), (b.bottom - b.top) * 0.5f);
                if (badge_hover) outline(b, uiAccent(0.8f), 1.2f, (b.bottom - b.top) * 0.5f);
                textLine((resettable ? L"\u21BA  " : L"") + item.badge, b.left + 14, y, b.right - b.left - 28, toast_sub_font_.Get(), uiAccent(0.98f),
                         DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }
        if (item.progress >= 0) { // A job's bar or a 2-segment disk usage bar under the row's text.
            const bool segmented = item.progress_secondary >= 0.0f;
            const float bh = segmented ? 5.0f : 4.0f;
            const float bar_left = text_left, bar_right = controls_left - 24, bar_top = r.bottom - 18.0f;
            const float bw = std::max(0.0f, bar_right - bar_left);
            if (segmented) draw(ui::Bar{.left = bar_left, .right = bar_right, .y = bar_top + bh * 0.5f, .value = item.progress, .height = bh, .ink = gray(1, 0.24f)});
            const float share = segmented ? item.progress_secondary : item.progress, end = bar_left + bw * std::clamp(share, 0.0f, 1.0f);
            if (!segmented) draw(ui::Bar{.left = bar_left, .right = bar_right, .y = bar_top + bh * 0.5f, .value = share, .height = bh});
            else if (share > 0) desktopFill({bar_left, bar_top, end, bar_top + bh}, bh * 0.5f, uiAccent());
        }
        // Each further line grows the centred group by half a line downwards: the tags follow it.
        const float tag_top = y + 24 + (item.description.empty() ? 0.0f : (description_lines - 1) * typeMetrics(body).line * 0.5f);
        float tag_left = text_left;
        for (const auto& tag : item.tags) {
            DWRITE_TEXT_METRICS metrics{};
            const auto measured = text_layouts_.get(dwrite_.Get(), tag, toast_sub_font_.Get(), 1024, 32);
            const float ink = measured && SUCCEEDED(measured->GetMetrics(&metrics)) ? metrics.widthIncludingTrailingWhitespace : tag.size() * 10.0f;
            const float width = 22.0f + std::ceil(ink);
            if (tag_left + width > layout.controlsLeft(item.control) - 24) break;
            fill({tag_left, tag_top, tag_left + width, tag_top + 20}, gray(1, 0.07f), 10);
            textLine(tag, tag_left + 10, tag_top + 10, width - 20, toast_sub_font_.Get(), gray(0.62f));
            tag_left += width + 7;
        }
        if (item.control == Control::choice || item.control == Control::secret || item.control == Control::text || item.control == Control::action) {
            if (item.control == Control::action) {
                if (item.locked && item.value.empty()) continue; // Information only (a status line): no button.
                const auto action = layout.actionButton(i, scroll, item);
                if (item.id == Id::storage_game) {
                    textLine(item.value, action.left - 32, y, action.right - (action.left - 32) - 8, category_font_.Get(), gray(0.86f), DWRITE_TEXT_ALIGNMENT_TRAILING);
                    continue;
                }
                const auto ink = button(action, control_focus, hovered && !badge_focused, !item.locked);
                centered(item.value.empty() ? tr(L"Otwórz") : item.value, {action.left + 16, action.top, action.right - 16, action.bottom}, ink, selected || hovered);
                continue;
            }
            const auto field = layout.field(i, scroll);
            const auto ink = button(field, control_focus, hovered);
            const bool shape = item.id == Id::tile_shape;
            if (shape) shapePreview(field.left + 18, y, item.choice);
            const float value_left = field.left + (shape ? 66 : 22);
            fadingLine(item.value, value_left, y, field.right - value_left - 44, menu_font_.Get(), ink, selected || hovered);
            chevron(field.right - 24, y, 1, faint(ink, 0.75f));
        } else if (item.control == Control::count) {
            // A total that opens its list: the number large and bold, a chevron after it.
            const float chevron_x = r.right - 34;
            textLine(item.value, r.right - 220, y, 160, settings_heading_font_.Get(), gray(0.96f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            chevron(chevron_x, y, 1, selected ? accent : gray(0.68f));
        } else if (item.control == Control::page && optionsTile(item)) {
            // Emulacja among the platforms: its summary, then the platforms' cog.
            const auto cog = layout.pluginCog(i, scroll, item);
            textLine(item.value, controls_left - 40, y, cog.left - 16 - (controls_left - 40), body, gray(0.78f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            drawCog(cog, faint(button(cog, selected, hovered), 0.85f));
        } else if (item.control == Control::page) {
            // A page of its own: its summary, then a chevron (a row being moved: the reorder mark).
            textLine(item.value, controls_left, y, r.right - 58 - controls_left, body, item.lifted ? accent : gray(0.78f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (item.lifted) desktopGlyph(desktop_ui::glyph::sort, r.right - 34, y, 22, accent);
            else chevron(r.right - 34, y, 1, selected ? accent : gray(0.68f));
        } else if (item.control == Control::fold) {
            // An accordion heading: its summary, then a chevron pointing down while it is open.
            textLine(item.value, controls_left, y, r.right - 58 - controls_left, body, item.value.empty() ? gray(0.6f) : accent, DWRITE_TEXT_ALIGNMENT_TRAILING);
            const auto ink = selected ? accent : gray(0.68f);
            if (item.checked) { line(r.right - 40, y - 3, r.right - 34, y + 3, ink, 1.8f); line(r.right - 34, y + 3, r.right - 28, y - 3, ink, 1.8f); }
            else chevron(r.right - 34, y, 1, ink);
        } else if (item.control == Control::slider) {
            auto readout = layout.sliderValue(i, scroll);
            if (stepped_size) readout.left -= 48;
            textLine(item.value, readout.left, y, readout.right - readout.left, body, gray(0.86f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            const auto minus = layout.minus(i, scroll), plus = layout.plus(i, scroll);
            sign(minus, false, button(minus, control_focus, hovered, item.level > 0));
            sign(plus, true, button(plus, control_focus, hovered, item.level < 1));
            const auto track = layout.track(i, scroll);
            draw(ui::Slider{.left = track.left, .right = track.right, .y = y, .level = item.level, .focused = selected, .steps = stepped_size ? size_steps : 0});
        } else if (item.control == Control::platform) {
            const float toggle_on = i < static_cast<int>(context_->settings_toggles.size()) ?
                                    context_->settings_toggles[static_cast<size_t>(i)] : (item.checked ? 1.0f : 0.0f);
            if (hasOptionsButton(item.id)) {
                const auto cog = layout.pluginCog(i, scroll, item);
                stateLabel(item.checked, false, cog.left - 112, y);
                toggle(cog.left - 42, y, toggle_on);
                drawCog(cog, faint(button(cog, selected && state.editing && !badge_focused, hovered), 0.85f));
                continue;
            }
            stateLabel(item.checked, false, r.right - 292, y);
            toggle(r.right - 228, y, toggle_on);
            const auto connect = layout.connect(i, scroll);
            centered(item.value, connect, button(connect, selected && state.editing, hovered), selected || hovered);
        } else {
            const float toggle_on = i < static_cast<int>(context_->settings_toggles.size()) ?
                                    context_->settings_toggles[static_cast<size_t>(i)] : (item.checked ? 1.0f : 0.0f);
            const float toggle_right = r.right - 28.0f;
            // State label right-aligned next to its switch.
            stateLabel(item.checked, item.locked, toggle_right - 66, y);
            toggle(toggle_right, y, toggle_on, item.locked);
        }
    }
    if (rows.empty()) {
        const Rect card{left, list_top, right, list_top + Layout::row_height};
        draw(ui::Card{.r = card});
        const bool collections = state.at(Page::home_rows);
        textGroup(collections ? tr(L"Brak nazwanych kolekcji") : tr(L"Brak pozycji"),
                  collections ? tr(L"Utwórz kolekcje w Steam. Pojawią się tutaj po odświeżeniu biblioteki.") : std::wstring{},
                  left + 24, middle(card), right - left - 48, category_font_.Get(), gray(0.82f), body, gray(0.53f));
    }
    target_->PopAxisAlignedClip();
    const float maximum = layout.maxScroll(static_cast<int>(rows.size()));
    draw(ui::Scrollbar{.x = right + 17, .top = list_top, .bottom = list_bottom, .offset = scroll, .range = maximum});
    if (context_->settings_save_failed) {
        const auto status = layout.saveStatus();
        centered(tr(L"Błąd zapisu · F5, aby ponowić"), status, palette::danger());
    } else if (state.category == static_cast<int>(Category::system) && !state.subpage()) {
        drawLaunchmeLogo(left + 4, hintsCenterY(), Layout::footer_logo, gray(0.96f, 0.5f));
    }

    if (const auto* editor = context_->color_editor) {
        // "Inny…": the swatch with its hex, three gradient sliders, then Cancel and Save.
        const float ease = modalEntrance(13, 0.16f);
        brush(gray(0, 0.72f * ease));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
        const auto panel = layout.colorPanel();
        D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
        const float scale = 0.96f + 0.04f * ease;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F((panel.left + panel.right) * 0.5f, (panel.top + panel.bottom) * 0.5f)) *
                              D2D1::Matrix3x2F::Translation(0, 14.0f * (1.0f - ease)) * base);
        tvModalShadow(box(panel), 22, ease);
        const auto color_glass = glassPanel(corners::rect(box(panel), 22, 22));
        const bool fading = ease < 0.999f;
        if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
        glassFill(color_glass, gray(0.055f, 0.94f));
        if (panel_borders_) outline(panel, gray(1, 0.16f), 1.0f, 22);
        textGroup(editor->title, {}, panel.left + 28, panel.top + 28, panel.right - panel.left - 56,
                  category_font_.Get(), gray(0.96f), body, gray(0.62f), 1, true);
        const uint32_t current = editor->rgb();
        const auto swatch = layout.colorSwatch();
        fill(swatch, rgb(current), 14);
        outline(swatch, gray(1, 0.16f), 1.0f, 14);
        wchar_t hex[16]{};
        swprintf_s(hex, L"#%06X", current);
        textLine(hex, swatch.left, swatch.bottom + 28, swatch.right - swatch.left, body, gray(0.86f), DWRITE_TEXT_ALIGNMENT_CENTER);
        const std::array<const wchar_t*, 3> slider_labels{tr(L"Odcień"), tr(L"Nasycenie"), tr(L"Jasność")};
        for (int slider = 0; slider < settings_ui::ColorEditor::sliders; ++slider) {
            const auto track = layout.colorTrack(slider);
            const float y = middle(track);
            const bool focused = editor->focus == slider;
            const auto label = layout.colorLabel(slider);
            textLine(slider_labels[slider], label.left, y, label.right - label.left, body, gray(focused ? 0.96f : 0.66f));
            // The bar shows what moving the knob does: the full spectrum, or this colour from grey
            // (saturation) or from black (brightness).
            std::array<D2D1_GRADIENT_STOP, 7> stops{};
            UINT32 count = 2;
            if (slider == 0) {
                count = 7;
                for (UINT32 i = 0; i < count; ++i) {
                    const auto ink = rgb(settings_ui::ColorEditor::rgb(i * 60.0f, 1, 1));
                    stops[i] = {i / 6.0f, ink};
                }
            } else if (slider == 1) {
                stops[0] = {0, rgb(settings_ui::ColorEditor::rgb(editor->hue, 0, editor->value))};
                stops[1] = {1, rgb(settings_ui::ColorEditor::rgb(editor->hue, 1, editor->value))};
            } else {
                stops[0] = {0, rgb(0)};
                stops[1] = {1, rgb(settings_ui::ColorEditor::rgb(editor->hue, editor->saturation, 1))};
            }
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> gradient;
            const auto bar = corners::rect(D2D1::RectF(track.left, y - 6, track.right, y + 6), 6, 6);
            if (SUCCEEDED(createStops(stops.data(), count, collection.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(track.left, y), D2D1::Point2F(track.right, y)),
                                                             collection.Get(), gradient.GetAddressOf())))
                target_->FillRoundedRectangle(bar, gradient.Get());
            brush(gray(1, focused ? 0.45f : 0.14f));
            target_->DrawRoundedRectangle(bar, solid_.Get(), 1.0f);
            const float knob = std::lerp(track.left, track.right, editor->level(slider));
            const float radius = focused ? 11.0f : 9.0f;
            brush(gray(0.96f));
            target_->FillRoundedRectangle(corners::round(D2D1::Point2F(knob, y), radius), solid_.Get());
            brush(slider == 0 ? rgb(settings_ui::ColorEditor::rgb(editor->hue, 1, 1)) : rgb(current));
            target_->FillRoundedRectangle(corners::round(D2D1::Point2F(knob, y), radius - 3.5f), solid_.Get());
            wchar_t readout[16]{};
            if (slider == 0) swprintf_s(readout, L"%d°", static_cast<int>(std::lround(editor->hue)));
            else swprintf_s(readout, L"%d%%", static_cast<int>(std::lround(editor->level(slider) * 100)));
            const auto value = layout.colorValue(slider);
            textLine(readout, value.left, y, value.right - value.left, body, gray(0.86f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        const auto save = layout.colorSave(), cancel = layout.colorCancel();
        centered(tr(L"Zapisz"), save, button(save, editor->focus == settings_ui::ColorEditor::save, false));
        centered(tr(L"Anuluj"), cancel, button(cancel, editor->focus == settings_ui::ColorEditor::cancel, false));
        if (fading) target_->PopLayer();
        target_->SetTransform(base);
        return;
    }
    if (rows.empty()) return;
    // Modal panels: 28 px padding, the title's capitals start at the padding line.
    if (state.editing && (rows[state.row()].control == Control::secret || rows[state.row()].control == Control::text)) {
        const auto& item = rows[state.row()];
        const auto panel = layout.secretPanel();
        const float ease = modalEntrance(14, 0.16f);
        brush(gray(0, 0.72f * ease));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
        D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
        const float scale = 0.96f + 0.04f * ease;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F((panel.left + panel.right) * 0.5f, (panel.top + panel.bottom) * 0.5f)) *
                              D2D1::Matrix3x2F::Translation(0, 14.0f * (1.0f - ease)) * base);
        tvModalShadow(box(panel), 22, ease);
        const auto glass = glassPanel(corners::rect(D2D1::RectF(panel.left, panel.top, panel.right, panel.bottom), 22, 22));
        const bool fading = ease < 0.999f;
        if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
        glassFill(glass, gray(0.055f, 0.94f));
        if (panel_borders_) outline(panel, gray(1, 0.16f), 1.0f, 22);
        std::wstring hint;
        if (item.id == Id::gog_callback)
            hint = context_->secret_length ? tr(L"Wklejono znaków: ") + std::to_wstring(context_->secret_length) + tr(L" · adres ukryty, bez skracania") :
                   std::wstring(tr(L"Wklej tutaj cały adres z przeglądarki (Ctrl+V)."));
        if (item.id == Id::epic_callback)
            hint = context_->secret_length ? tr(L"Wklejono znaków: ") + std::to_wstring(context_->secret_length) :
                std::wstring(tr(L"Wklej authorizationCode lub całą odpowiedź JSON po logowaniu."));
        if (item.id == Id::ea_callback || item.id == Id::battlenet_callback || item.id == Id::amazon_callback)
            hint = context_->secret_length ? tr(L"Wklejono znaków: ") + std::to_wstring(context_->secret_length) : item.description;
        textGroup(item.title, hint, panel.left + 28, panel.top + 28, panel.right - panel.left - 56,
                  category_font_.Get(), gray(0.96f), body, gray(0.62f), 1, true);
        const Rect input{panel.left + 28, panel.top + 90, panel.right - 28, panel.top + 153};
        const float round = (input.bottom - input.top) * 0.5f; // A pill field; the accent: it is being typed into.
        fill(input, context_->secret_selected ? gray(1, 0.13f) : gray(0.03f), round);
        outline(input, accent, 1.5f, round);
        // Masked input: one dot per character, on the field's centre line.
        brush(gray(0.80f));
        if (item.control == Control::text) {
            const auto m = typeMetrics(body);
            fieldText(context_->settings_text, std::min(context_->settings_text_caret, context_->settings_text.size()),
                      !context_->secret_selected && std::fmod(elapsed_, 1.0f) < 0.6f,
                      input.left + 26, middle(input) - m.line * 0.5f, input.right - input.left - 52, m.line, body, gray(0.95f));
        }
        if (layout.import_help) paragraph(companionImportHelp(), panel.left + 28, input.bottom + 24, panel.right - panel.left - 56, body, gray(0.68f), 12);
        const int dots = item.control == Control::text ? 0 : static_cast<int>(std::min<size_t>(context_->secret_length, 34));
        for (int dot = 0; dot < dots; ++dot)
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(input.left + 32 + dot * 13.0f, middle(input)), 3.5f, 3.5f), solid_.Get());
        const auto save = layout.secretSave(), cancel = layout.secretCancel();
        centered(tr(L"Zapisz"), save, button(save, !context_->secret_cancel && !context_->secret_browse, false));
        if (layout.import_help) {
            const auto browse = layout.secretBrowse();
            centered(tr(L"Przeglądaj…"), browse, button(browse, context_->secret_browse, false));
        }
        centered(tr(L"Anuluj"), cancel, button(cancel, context_->secret_cancel, false));
        if (fading) target_->PopLayer();
        target_->SetTransform(base);
        return;
    }
    // Choice picker: fades and rises in on opening, fades out with its last list after closing
    // (ViewContext::settings_picker_*); the highlight glides between the choices.
    const int picker_row = context_->settings_picker_row;
    if (picker_row < 0 || picker_row >= static_cast<int>(rows.size()) || !rows[picker_row].picker()) return;
    const float shown = std::clamp(context_->settings_picker_fade, 0.0f, 1.0f);
    const float ease = shown * shown * (3 - 2 * shown);
    if (ease <= 0.004f) return;
    const auto& item = rows[picker_row];
    const int tile = context_->settings_picker_tile;
    const int current = state.editing ? state.choice : context_->settings_picker_choice;
    const auto& choices = item.pickList(tile);
    const int count = static_cast<int>(choices.size());
    const float lift = (1 - ease) * 22;
    const auto shift = [&](Rect r) { r.top += lift; r.bottom += lift; return r; };
    const auto faded = [&](float value, float alpha = 1) { return gray(value, alpha * ease); };
    const auto panel = shift(layout.picker(count));
    brush(gray(0, 0.72f * ease));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    tvModalShadow(box(panel), 22, ease);
    const auto glass = glassPanel(corners::rect(D2D1::RectF(panel.left, panel.top, panel.right, panel.bottom), 22, 22));
    glassFill(glass, gray(0.055f, 0.94f), ease);
    if (panel_borders_) outline(panel, faded(1, 0.16f), 1.0f, 22);
    textGroup(item.pickTitle(tile), {}, panel.left + 28, panel.top + 28, panel.right - panel.left - 56,
              category_font_.Get(), faded(0.95f), body, faded(0.62f), 1, true);
    const int picked = item.picked(tile);
    const int first = layout.firstChoice(count, current), end = std::min(count, first + layout.visibleChoices());
    if (current >= 0 && current < count) {
        // The highlight at its gliding position, kept inside the visible choices.
        const float glide = std::clamp(context_->settings_choice_glide.value_or(static_cast<float>(current)),
                                       static_cast<float>(first), static_cast<float>(end - 1));
        auto r = shift(layout.choice(first, count, current));
        const float offset = (glide - first) * 54.0f;
        r.top += offset; r.bottom += offset;
        fill(r, faded(1, 0.13f), (r.bottom - r.top) * 0.5f);
    }
    for (int i = first; i < end; ++i) {
        const auto r = shift(layout.choice(i, count, current));
        const float y = middle(r);
        float label_left = r.left + 18;
        if (item.control == Control::sources) {
            // Devices: the direction's icon before every name.
            drawAudioIcon(label_left + 10, y, item.tiles[std::clamp(tile, 0, static_cast<int>(item.tiles.size()) - 1)].input, false, faded(0.8f));
            label_left += 38;
        }
        if (item.id == Id::tile_shape) {
            shapePreview(label_left, y, i);
            label_left += 50;
        }
        const bool colour_list = item.id == Id::accent || item.id == Id::ui_accent || item.id == Id::glass_colour || item.id == Id::button_color ||
                                 item.id == Id::desktop_accent || item.id == Id::desktop_button || item.id == Id::exit_color;
        if (colour_list && choices[i].custom) {
            // "Inny…": a small colour wheel.
            for (int segment = 0; segment < 12; ++segment) {
                const float from = segment * std::numbers::pi_v<float> / 6, to = from + std::numbers::pi_v<float> / 6 + 0.05f;
                auto ink = rgb(settings_ui::ColorEditor::rgb(segment * 30.0f, 0.85f, 1)); ink.a = ease;
                line(label_left + 10 + std::cos(from) * 6.5f, y + std::sin(from) * 6.5f,
                     label_left + 10 + std::cos(to) * 6.5f, y + std::sin(to) * 6.5f, ink, 5);
            }
            label_left += 34;
        } else if (colour_list) {
            // "Z okładki" has no fixed colour: show the neutral fallback used before a cover is analysed.
            // Buttons "as the interface accent": that accent.
            auto ink = choices[i].color ? rgb(choices[i].color) : item.id == Id::button_color ? uiAccent() : D2D1::ColorF(0.94f, 0.96f, 0.97f); ink.a = ease;
            brush(ink);
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(label_left + 10, y), 9, 9), solid_.Get());
            label_left += 34;
        }
        textLine(choices[i].label, label_left, y, r.right - label_left - 48, body, faded(current == i ? 0.97f : 0.86f));
        if (picked == i) {
            auto check = accent; check.a = ease;
            line(r.right - 31, y, r.right - 26, y + 5, check, 2);
            line(r.right - 26, y + 5, r.right - 17, y - 5, check, 2);
        }
    }
}

void Renderer::fitSettingsDescriptions(std::vector<settings_ui::Row>& rows, const settings_ui::State& state, bool desktop) {
    using namespace settings_ui;
    const auto layout = Layout::of(viewport_.width, viewport_.height, state);
    const auto body = settings_body_font_.Get();
    const float line = typeMetrics(body).line;
    for (auto& row : rows) {
        if (row.tags.empty() && row.id != Id::plugin_enabled) continue; // Plugins: a long description grows the row.
        if (desktop || layout.compact || row.description.empty() || line <= 0) { row.lines = 0; continue; }
        // The text width drawSettings gives the row (its title and description end before the controls).
        const float text_left = layout.contentLeft() + 24;
        const float controls_left = hasOptionsButton(row.id) ? layout.contentRight() - Layout::options_controls - Layout::dangerRoom(row) : layout.controlsLeft(row.control);
        const int wrapped = static_cast<int>(std::lround(paragraph(row.description, 0, 0, controls_left - 24 - text_left, body, {}, 8, false) / line));
        // A standard row holds the title, one line of description and the tags; up to three lines grow it.
        if (row.tags.empty()) row.lines = wrapped > 2 ? std::min(wrapped, 4) : 0; // Two lines fit a standard row.
        else row.lines = wrapped >= 2 ? std::min(wrapped, 3) + 1 : 0;
    }
}
