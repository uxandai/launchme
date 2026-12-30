// Dodaj grę / Opcje uruchamiania in Tryb TV (custom_game_view.hpp), drawn as Settings' rows: a card per
// field, option or mod over the panel's width, its title on the left and its control on the right. The
// focus is an outline that springs between the items (ViewContext::editor_glide); nothing else lights up.
#include "renderer.hpp"

#include <algorithm>
#include <cmath>

// On Windows, keep one copy of the page, before any menus or dialogs. Navigating properties
// then doesn't redraw the library (including the PSfive glass and the game's 3D box) each frame.
bool Renderer::editorSceneReady(const ViewContext& context) {
#ifdef _WIN32
    // The other layers that cover the page and move for long (a download's disc, a film, a list being filled, a page of
    // its own over a home full of motion): the page is drawn live until its own pictures have faded in, then once.
    const int layer = context.trailer_fullscreen ? 1 : context.recap && context.recap->open ? 2 : context.identify ? 3 :
                      context.bulk_covers && context.bulk_covers->open ? 4 : context.gog_install && context.gog_install->open ? 5 :
                      context.emulator_setup ? 6 : context.recomp && context.recomp->open ? 7 :
                      context.aurelia && context.aurelia->open ? 8 : context.library_manager && context.library_manager->open ? 9 :
                      context.dualsense_setup && context.dualsense_setup->open ? 10 : context.companion && context.companion->picker ? 11 :
                      context.profile && context.profile->open && !context.desktop && !context.desktop_sheet ? 12 : // In the window it is docked beside a live page.
                      context.file_browser && context.file_browser->open ? 13 : 0;
    const auto now = std::chrono::steady_clock::now();
    const bool editor = context.custom_editor && context.custom_editor->open && context.custom_editor->flags;
    if (layer != scene_layer_) { scene_layer_ = layer; scene_from_ = now; if (!editor) editor_scene_.Reset(); }
#ifdef LAUNCHME_UI_TEST
    const bool ready = scene_cache_for_test_ && (editor || layer);
#else
    const bool ready = editor || (layer && now - scene_from_ > std::chrono::milliseconds(1200));
#endif
    if (ready &&
        context.launch_animation_seconds < 0 && !context.theme_scene && !context.desktop_embed &&
        context.screen_transition >= 0.999f && !screen_changed_ && !scanning_ && !layered_ &&
        !keep_scene_armed_ && !desktop_backdrop_armed_ && !crt_frame_) {
        const auto size = target_->GetPixelSize();
        if (editor_scene_ && (editor_scene_->GetPixelSize().width != size.width || editor_scene_->GetPixelSize().height != size.height))
            editor_scene_.Reset();
        return size.width && size.height;
    }
#else
    (void)context;
#endif
    editor_scene_.Reset();
    return false;
}

void Renderer::captureEditorScene() {
    const auto properties = D2D1::BitmapProperties(target_->GetPixelFormat(), 96, 96);
    if (SUCCEEDED(gpu_bitmap::create(target_.Get(), target_->GetPixelSize(), properties, editor_scene_.GetAddressOf())) &&
        FAILED(editor_scene_->CopyFromRenderTarget(nullptr, target_.Get(), nullptr))) editor_scene_.Reset();
}

// A picture of Grafika, whole and in its own proportions, in the middle of its slot. A logo is made for a dark
// picture: it gets a dark plate, in light mode too.
void Renderer::drawPropsPicture(Cover& art, D2D1_RECT_F room, float radius, bool logo) {
    const auto pixels = art.bitmap->GetPixelSize();
    if (!pixels.width || !pixels.height) return;
    const OwnColours own(*this);
    if (logo) {
        brush(palette::gray(0.09f)); target_->FillRoundedRectangle(corners::rect(room, radius, radius), solid_.Get());
        room = D2D1::RectF(room.left + 14, room.top + 12, room.right - 14, room.bottom - 12);
    }
    const float zoom = std::min((room.right - room.left) / static_cast<float>(pixels.width), (room.bottom - room.top) / static_cast<float>(pixels.height));
    const float w = pixels.width * zoom, h = pixels.height * zoom, cx = (room.left + room.right) * 0.5f, cy = (room.top + room.bottom) * 0.5f;
    fillImage(art, D2D1::RectF(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f), logo ? 0.0f : radius, 1.0f, false, nullptr, logo);
}

void Renderer::bindCustomPoster() {
    if (custom_poster_.pixels != context_->custom_poster) { custom_poster_ = {}; custom_poster_.pixels = context_->custom_poster; }
    if (custom_poster_.loaded() && !custom_poster_.bitmap) createBitmap(custom_poster_); // Uploaded once decoded.
    for (size_t i = 0; i < props_art_.size(); ++i) {
        if (props_art_[i].pixels != context_->props_art[i]) { props_art_[i] = {}; props_art_[i].pixels = context_->props_art[i]; }
        if (props_art_[i].loaded() && !props_art_[i].bitmap) createBitmap(props_art_[i]);
    }
}

void Renderer::drawLimitRing(D2D1_RECT_F r, int which, const custom_game_ui::Option& option, bool open, bool hovered, IDWriteTextFormat* font) {
    using palette::gray;
    using namespace custom_game_ui;
    const bool own = which == own_ring, able = option.blocked.empty(), chosen = able && !open && ringOf(option.limit) == which;
    hovered = hovered && able;
    const auto accent = uiAccent();
    const float light = 0.2126f * accent.r + 0.7152f * accent.g + 0.0722f * accent.b;
    const auto ink = chosen ? (light > 0.45f ? D2D1::ColorF(0x101014) : D2D1::ColorF(0xffffff)) : gray(!able ? 0.36f : hovered ? 0.95f : 0.72f);
    const float x = (r.left + r.right) * 0.5f, y = (r.top + r.bottom) * 0.5f, size = r.bottom - r.top;
    brush(chosen ? accent : gray(1, !able ? 0.04f : hovered ? 0.14f : 0.08f));
    target_->FillRoundedRectangle(D2D1::RoundedRect(r, size * 0.5f, size * 0.5f), solid_.Get());
    if (which == 1) { // No limit: ∞, drawn (not every interface font has the sign).
        D2D1_POINT_2F last{};
        for (int i = 0; i <= 40; ++i) {
            const float t = static_cast<float>(i) * 6.2831853f / 40.0f, by = 1 + std::sin(t) * std::sin(t), reach = size * 0.27f;
            const auto at = D2D1::Point2F(x + reach * std::cos(t) / by, y + reach * 1.25f * std::sin(t) * std::cos(t) / by);
            if (i) line(last.x, last.y, at.x, at.y, ink, std::max(1.8f, size * 0.05f));
            last = at;
        }
    } else if (own && !option.own) desktopGlyph(0xE70F, x, y, size * 0.36f, ink);
    else labelLine(which == 0 ? std::wstring(tr(L"Jak globalny")) : std::to_wstring(own ? option.own : limit_presets[static_cast<size_t>(which - 1)]),
                   r.left + 4, y, r.right - r.left - 8, font, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
}

// The game's picture across the top of its properties: whole at the right, thinning out to the left (the title stands
// there) and downwards, so it goes into the panel whatever its glass.
void Renderer::drawPropsBand(D2D1_RECT_F band, float radius) {
    auto& art = props_art_[3].bitmap ? props_art_[3] : props_art_[2].bitmap ? props_art_[2] : props_art_[0];
    if (!art.bitmap) return;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> fade;
    const D2D1_GRADIENT_STOP thin[] = {{0, D2D1::ColorF(0, 0, 0, 0.62f)}, {0.45f, D2D1::ColorF(0, 0, 0, 0.42f)}, {1, D2D1::ColorF(0, 0, 0, 0)}};
    auto* stops = gradientStops(thin, 3);
    if (!stops || FAILED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, band.top), D2D1::Point2F(0, band.bottom)), stops, fade.GetAddressOf()))) return;
    target_->PushLayer(D2D1::LayerParameters(band, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1.0f, fade.Get()), nullptr);
    // Its top corners are the panel's; the rounded foot lies under the band.
    target_->PushAxisAlignedClip(band, D2D1_ANTIALIAS_MODE_ALIASED);
    fillImage(art, D2D1::RectF(band.left, band.top, band.right, band.bottom + radius), radius, 1.0f, false, nullptr, false);
    target_->PopAxisAlignedClip();
    target_->PopLayer();
}

namespace custom_game_ui {
// One name and icon for a tab in both windows.
std::wstring tabLabel(const State& ui, Tab tab) {
    if (!ui.flags) return tab == Tab::scripts ? tr(L"Dla zaawansowanych") : tr(L"Uruchamianie");
    switch (groupOf(tab)) {
    case Group::game: return tr(L"Gra");
    case Group::media: return tr(L"Media");
    case Group::launch: return tr(L"Uruchamianie");
    case Group::mods: return tr(L"Mody");
    default: return tr(L"Zapisy i dodatki");
    }
}
wchar_t tabIcon(const State& ui, Tab tab) {
    namespace glyph = desktop_ui::glyph;
    if (!ui.flags) return tab == Tab::scripts ? glyph::settings : glyph::play;
    switch (groupOf(tab)) {
    case Group::game: return glyph::info;
    case Group::media: return glyph::picture;
    case Group::launch: return glyph::play;
    case Group::mods: return wchar_t{0xEA86}; // A puzzle piece.
    default: return wchar_t{0xE74E}; // Save: floppy disk for Zapisy i dodatki.
    }
}
std::wstring pageTitle(const State& ui) {
    return !ui.subpage() ? std::wstring{} : ui.variables() ? ui.vars_title : ui.changes() ? std::wstring(tr(L"Co ta gra ma inaczej")) : ui.music() ? std::wstring(tr(L"Muzyka")) : std::wstring(tr(L"Dla zaawansowanych"));
}
// A link's row: its icon, what it opens, what is there now.
LinkText linkText(const State& ui, Link link) {
    namespace glyph = desktop_ui::glyph;
    switch (link) {
    case Link::collections: return {glyph::library, tr(L"Kolekcje"), ui.collections.empty() ? std::wstring(tr(L"W żadnej kolekcji")) : ui.collections, tr(L"Zmień")};
    case Link::versions: return {wchar_t{0xE8AB}, tr(L"Wersje"), ui.sets_text.empty() ? std::wstring(tr(L"Np. online i z modami, każda z własnymi opcjami")) : ui.sets_text,
                                 ui.sets_text.empty() ? tr(L"Dodaj") : tr(L"Zmień")};
    case Link::music: return {glyph::music, tr(L"Muzyka"), ui.music_title, tr(L"Zmień")};
    case Link::variables: { // The options themselves say the most.
        const auto& text = ui.fields[static_cast<size_t>(wine_field)];
        return {wchar_t{0xE90F}, ui.vars_title, text.empty() || text == L"%command%" ? ui.vars_about : text, tr(L"Pokaż")};
    }
    case Link::changes: return {wchar_t{0xE8FD}, tr(L"Co ta gra ma inaczej"),
        ui.changes_count ? tr(L"Każde cofniesz jednym przyciskiem") : tr(L"Nic, wszystko jak w ogólnych"),
        ui.changes_count ? tr(L"Ustawione: ") + std::to_wstring(ui.changes_count) : std::wstring(tr(L"Pokaż"))};
    case Link::screenshots: return {glyph::picture, tr(L"Zrzuty i klipy"), tr(L"Z tej gry"), tr(L"Pokaż")};
    default: {
        std::wstring what = tr(L"Folder roboczy, DLL, skrypty, logi");
        int set = 0;
        for (const int index : {directory_field, dll_field, before_field, started_field, exited_field}) set += !ui.fields[static_cast<size_t>(index)].empty();
        for (const auto& option : ui.options) set += pageOf(option.kind) == Tab::scripts && option.on;
        return {glyph::settings, tr(L"Dla zaawansowanych"), std::move(what), set ? tr(L"Ustawione: ") + std::to_wstring(set) : std::wstring(tr(L"Pokaż"))};
    }
    }
}
} // namespace custom_game_ui

void Renderer::drawCustomGameEditor() {
    if (!context_->custom_editor || !context_->custom_editor->open) {
        tab_slide_ = {};
        flow_page_ = -1;
        if (custom_poster_.loaded()) custom_poster_ = {};
        for (auto& slot : props_art_) if (slot.loaded()) slot = {};
        return;
    }
    if (desktopDialogs()) { drawDesktopCustomEditor(); return; } // Desktop mode: desktop_dialogs_renderer.cpp.
    using namespace custom_game_ui;
    using Rect = settings_ui::Rect;
    const auto& ui = *context_->custom_editor;
    auto layout = Layout::of(ui, viewport_.width, viewport_.height);
    if (layout.flows()) layout.flow_scroll = smoothFlow(static_cast<int>(ui.tab), layout.flow_scroll);
    const auto accent = uiAccent();
    const auto gray = [](float value, float alpha = 1.0f) { return D2D1::ColorF(value, value, value, alpha); };
    const auto rect = [](Rect r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); };
    const auto middle = [](Rect r) { return (r.top + r.bottom) * 0.5f; };
    const auto fill = [&](Rect r, D2D1_COLOR_F ink, float radius) {
        brush(ink);
        target_->FillRoundedRectangle(corners::rect(rect(r), radius, radius), solid_.Get());
    };
    const auto outline = [&](Rect r, D2D1_COLOR_F ink, float thickness, float radius) {
        brush(ink);
        target_->DrawRoundedRectangle(corners::rect(rect(r), radius, radius), solid_.Get(), thickness);
    };
    auto* const title_font = category_font_.Get();
    auto* const body = settings_body_font_.Get();
    auto* const control_font = menu_font_.Get(); // Same size and weight as the tabs, including long labels.
    const auto focused_rect = layout.focusRect(ui);
    const auto captionLine = [&](Rect r, const std::wstring& label, float pad, float end, D2D1_COLOR_F ink, DWRITE_TEXT_ALIGNMENT align) {
        const bool active = focused_rect && focused_rect->contains((r.left + r.right) * 0.5f, middle(r));
        fadingLine(label, r.left + pad, middle(r), r.right - r.left - pad - end, control_font, ink, active, align);
    };
    auto* const value_font = details_body_font_.Get();
    const auto measure = [&](const std::wstring& value) { return textAdvance(value, value_font); };
    // The moving focus ring is the only accent around a button.
    const auto button = [&](Rect r, const std::wstring& label, bool enabled = true, bool danger = false) {
        const auto ink = drawButton(rect(r), 0, 1, false, false, enabled);
        captionLine(r, label, 10, 10, danger && enabled ? palette::danger() : ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    const auto chevronDown = [&](float x, float y, D2D1_COLOR_F ink) {
        line(x - 6, y - 3, x, y + 3, ink, 1.8f);
        line(x, y + 3, x + 6, y - 3, ink, 1.8f);
    };
    // A list's control: its value on a glass pill, a chevron pointing down (A or a click opens the list).
    const auto picker = [&](Rect r, const std::wstring& value, bool enabled = true) {
        const auto ink = drawButton(rect(r), 0, 1, false, false, enabled);
        captionLine(r, value, 18, 38, ink, DWRITE_TEXT_ALIGNMENT_LEADING);
        chevronDown(r.right - 26, middle(r), ink);
    };
    // Settings' switch, its state written before it.
    const auto toggle = [&](float right, float y, bool on, bool worded = true) {
        fill({right - 52, y - 14, right, y + 14}, on ? accent : gray(0.23f), 14);
        brush(gray(on ? 0.08f : 0.67f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(on ? right - 14 : right - 38, y), 10, 10), solid_.Get());
        if (worded) textLine(on ? tr(L"Włączone") : tr(L"Wyłączone"), right - 66 - 148, y, 148, body, palette::stateLabel(false), DWRITE_TEXT_ALIGNMENT_TRAILING);
    };
    const auto card = [&](Rect r) { fill(r, cardLift(0.04f), 16); };

    const auto rowIcon = [&](Rect r, wchar_t icon, float ink) { desktopGlyph(icon, r.left + 37, middle(r), 22, gray(ink)); }; // Before its name.

    dialogScrim(gray(0, 0.80f));
    const auto panel = layout.panel();
    const DialogMotion motion(*this, panel); // Its entrance and exit (ViewContext::editor_motion).
    // The heading as Settings' pages: small square cover beside the game title (when tabbed), or "Dodaj grę".
    const std::wstring heading = ui.launchOptions() ? ui.title : ui.editing() ? ui.art_name : std::wstring(tr(L"Dodaj grę"));
    std::wstring subtitle = ui.managed;
    if (subtitle.empty() && (ui.launchOptions() || ui.editing())) subtitle = tr(L"Właściwości gry");
    if (layout.tabs) {
        bindCustomPoster();
        tvDialogFrame(panel, L"", L"");
        const float left = layout.headerLeft();
        if (layout.band) {
            drawPropsBand(rect(layout.bandBox()), 22);
            const auto cov = layout.headerCover();
            fill(cov, gray(0.03f), 12);
            auto& poster = props_art_[1].bitmap ? props_art_[1] : props_art_[0].bitmap ? props_art_[0] : custom_poster_;
            if (poster.bitmap) fillPoster(poster, rect(cov), 12, 1.0f, false, nullptr);
            outline(cov, gray(1, 0.14f), 1.0f, 12);
            textGroup(heading, subtitle, left, cov.top + 34, panel.right - left - Layout::pad, settings_heading_font_.Get(), gray(0.98f), settings_body_font_.Get(), gray(0.72f), 1);
        } else {
            textGroup(heading, subtitle, left, panel.top + 52, panel.right - left - Layout::pad, settings_heading_font_.Get(), gray(0.96f), settings_body_font_.Get(), gray(0.58f), 1);
        }
        int chosen = -1;
        for (int which = 0; which < layout.tab_count; ++which) if (layout.tab_order[static_cast<size_t>(which)] == ui.tab) chosen = which;
        auto& slide = tab_slide_;
        if (!moves() || chosen < 0 || slide.tab < 0 || slide.count != layout.tab_count || slide.last_frame + 2 < frame_seq_) slide = {chosen, layout.tab_count};
        else if (slide.tab != chosen) {
            slide.way = chosen > slide.tab ? 24.0f : -24.0f;
            slide.tab = chosen; slide.from_left = slide.left; slide.from_right = slide.right; slide.started = std::chrono::steady_clock::now();
        }
        slide.last_frame = frame_seq_;
        const float slid = slide.way == 0 ? 1.0f : std::min(1.0f, motionAge(slide.started) / 0.18f), eased = 1 - std::pow(1 - slid, 3.0f);
        if (slid >= 1) slide.way = 0;
        if (chosen >= 0) { slide.left = std::lerp(slide.from_left, layout.tab(chosen).left, eased); slide.right = std::lerp(slide.from_right, layout.tab(chosen).right, eased); }
        if (slid < 1) { // The lit one on its way, the names it passes turning dark under it.
            ui_animating_ = true;
            const auto to = layout.tab(chosen);
            drawButtonFocus(D2D1::RectF(slide.left, to.top, slide.right, to.bottom), 1);
        }
        for (int which = 0; which < layout.tab_count; ++which) {
            const auto r = layout.tab(which);
            const auto tab = layout.tab_order[static_cast<size_t>(which)];
            const bool on = ui.tab == tab;
            auto ink = on && slid >= 1 ? drawButton(rect(r), 1, 1, false) : gray(0.80f);
            if (slid < 1) {
                const float under = std::clamp(1 - std::abs(slide.left + slide.right - r.left - r.right) * 0.5f / 90, 0.0f, 1.0f);
                const auto lit = buttonInk(1);
                ink = D2D1::ColorF(std::lerp(ink.r, lit.r, under), std::lerp(ink.g, lit.g, under), std::lerp(ink.b, lit.b, under), ink.a);
            }
            const auto name = tabLabel(ui, tab);
            const float text = std::min(textAdvance(name, control_font), r.right - r.left - 62), x = (r.left + r.right - text - 30) * 0.5f;
            desktopGlyph(tabIcon(ui, tab), x + 10, middle(r), 19, ink);
            fadingLine(name, x + 30, middle(r), text + 2, control_font, ink, on);
        }
        if (const auto page = custom_game_ui::pageTitle(ui); !page.empty()) { // A page of its own: its name at the end of the tabs' line.
            const auto last = layout.tab(layout.tab_count - 1);
            textLine(page, last.right + 20, middle(last), layout.rowsRight() - last.right - 20, category_font_.Get(), gray(0.92f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
    } else {
        tvDialogFrame(panel, heading, subtitle);
    }
    std::optional<Moved> page_in; // Another tab: its page comes from the side the tab lies on.
    if (layout.tabs && tab_slide_.way != 0) {
        const float left = std::pow(1 - std::min(1.0f, motionAge(tab_slide_.started) / 0.17f), 3.0f);
        page_in.emplace(*this, D2D1::Matrix3x2F::Translation(tab_slide_.way * left, 0), 1 - left);
    }

    const auto flowBegin = [&] {
        const auto view = layout.flowView();
        target_->PushAxisAlignedClip(D2D1::RectF(view.left - 6, view.top - 1, view.right + 6, view.bottom + 1), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    };
    const auto flowEnd = [&] {
        target_->PopAxisAlignedClip();
        const auto view = layout.flowView();
        draw(ui::Scrollbar{.x = view.right + 18, .top = view.top, .bottom = view.bottom, .offset = layout.flow_scroll, .range = layout.flowOver(), .page = view.bottom - view.top});
    };
    if (layout.page_units > 0) flowBegin();
    if (layout.pills) {
        // A new game: what to point at, a file, a folder, or an installer (.exe / .msi).
        button(layout.pill(0), tr(L"Wskaż plik"));
        button(layout.pill(1), tr(L"Wskaż folder"));
        button(layout.pill(2), tr(L"Uruchom instalator"));
    }
    const std::array<const wchar_t*, field_count> labels{
        tr(L"Tytuł"), tr(L"Plik"), tr(L"Opcje uruchamiania"), tr(L"Folder roboczy"),
        tr(L"Własne DLL (WINEDLLOVERRIDES)"), tr(L"Opcje Protona i Wine (jak w Steamie)"), tr(L"Platforma"),
        tr(L"Przed grą (Launchme czeka)"), tr(L"Po starcie gry"), tr(L"Po wyjściu z gry"),
        tr(L"Tytuł"), tr(L"Opis"), tr(L"Developer"), tr(L"Wydawca"), tr(L"Premiera"), tr(L"Gatunek"), tr(L"Czas gry"),
        tr(L"Szukaj na YouTube")};
    for (int index = 0; index < field_count; ++index) {
        if (!ui.shows(index)) continue;
        card(layout.fieldRow(index));
        if (metaField(index)) { // Gra: its caption over what it says; the description over as many lines as fit.
            const auto r = layout.fieldRow(index);
            const auto& value = ui.fields[static_cast<size_t>(index)];
            const bool editing = field(ui.focus) == index && ui.field_editing;
            const float left = r.left + 20, width = r.right - r.left - 40;
            const bool tall = index == meta_desc_field;
            const float high = r.bottom - r.top, line_y = tall ? r.top + 50 : r.top + high * 0.68f;
            textLine(labels[static_cast<size_t>(index)], left, tall ? r.top + 24 : r.top + high * 0.29f, width, body, gray(0.55f));
            if (editing) {
                const float full = measure(value), caret = measure(value.substr(0, std::min(ui.caret, value.size()))), offset = std::max(0.0f, caret - width + 2);
                target_->PushAxisAlignedClip(D2D1::RectF(left - 4, r.top, left + width + 4, r.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
                if (ui.selected) fill({left - offset - 3, line_y - 13, left - offset + full + 3, line_y + 13}, uiAccent(0.32f), 4);
                textLine(value, left - offset, line_y, full + 40, value_font, gray(0.96f));
                target_->PopAxisAlignedClip();
                if (!ui.selected) line(left + caret - offset, line_y - 13, left + caret - offset, line_y + 13, accent, 2);
            } else if (value.empty()) {
                const std::wstring hint = index == meta_release_field ? std::wstring(L"RRRR-MM-DD") : index == meta_desc_field ? std::wstring(tr(L"Krótki opis gry…")) :
                                          index != meta_playtime_field ? std::wstring(L"–") : ui.meta_playtime_note.empty() ? std::wstring(tr(L"Np. 12,5 albo 12:30")) : ui.meta_playtime_note;
                textLine(hint, left, line_y, width, body, gray(0.42f));
            } else if (tall) {
                paragraph(value, left, line_y - 10, width, value_font, gray(0.88f), std::max(1, static_cast<int>((r.bottom - 14 - line_y + 10) / 25.0f)));
            } else textLine(value, left, line_y, width, title_font, gray(0.95f));
            continue;
        }
        // Its label; a note in brackets goes under it ("Launchme czeka").
        std::wstring title = index == wine_field && !ui.vars_label.empty() ? ui.vars_label : std::wstring(emulatedLabel(ui, index, labels[index])), note;
        if (const auto open = title.find(L" ("); open != std::wstring::npos && title.back() == L')') {
            note = title.substr(open + 2, title.size() - open - 3);
            title.resize(open);
        }
        const auto label = layout.label(index);
        if (ui.lined()) rowIcon(layout.fieldPart(index), fieldIcon(index), 0.94f);
        if (note.empty()) labelLine(title, label.left, middle(label), label.right - label.left - 12, title_font, gray(0.93f));
        else textGroup(title, note, label.left, middle(label), label.right - label.left - 12, title_font, gray(0.93f), body, gray(0.55f), 1);
        const auto input = layout.input(index);
        const bool focused = field(ui.focus) == index;
        const bool editing = focused && ui.field_editing && index != platform_field;
        const float field_radius = (input.bottom - input.top) * 0.5f;
        fill(input, gray(0.025f), field_radius);
        const auto& value = ui.fields[index];
        const float left = input.left + 18, visible = input.right - input.left - 36, y = middle(input);
        // Active text editing scrolls to keep the caret visible. Otherwise, a long path keeps its end (the file
        // name) behind a leading ellipsis; other text ends with one.
        const float full = measure(value);
        const float caret = editing ? measure(value.substr(0, std::min(ui.caret, value.size()))) : 0.0f;
        const bool path = index == file_field || index == directory_field;
        const float offset = editing ? std::max(0.0f, caret - visible + 2) : 0.0f;
        std::wstring shown = value;
        if (!editing && path && full > visible) {
            size_t low = 1, high = value.size(); // Characters dropped from the start.
            while (low < high) {
                const size_t mid = (low + high) / 2;
                if (measure(L"…" + value.substr(mid)) <= visible) high = mid; else low = mid + 1;
            }
            shown = L"…" + value.substr(low);
        }
        if (value.empty()) {
            const wchar_t* hint = emulatedHint(ui, index);
            if (!hint) {
                if (index == directory_field) hint = tr(L"Domyślnie: folder pliku");
                else if (index == arguments_field && ui.launchOptions()) hint = tr(L"Np. -windowed -skipintro");
                else if (index == dll_field) hint = tr(L"Np. dinput8=n,b;winhttp=n,b");
                else if (index == wine_field) hint = !ui.vars_hint.empty() ? ui.vars_hint.c_str() : tr(L"Np. PROTON_USE_WINED3D=1 gamemoderun %command% -dx11");
                else if (index == meta_release_field) hint = L"RRRR-MM-DD";
                else if (index == meta_playtime_field) hint = ui.meta_playtime_note.empty() ? tr(L"Np. 12,5 albo 12:30") : ui.meta_playtime_note.c_str();
                else if (scriptField(index)) hint = scriptHint(index);
                else if (index == music_query_field) hint = tr(L"Tytuł i „soundtrack” albo link z YouTube");
            }
            if (hint) textLine(hint, left, y, visible, body, gray(0.40f));
        } else {
            target_->PushAxisAlignedClip(D2D1::RectF(left - 4, input.top + 2, left + visible + 4, input.bottom - 2), D2D1_ANTIALIAS_MODE_ALIASED);
            if (editing && ui.selected) fill({left - offset - 3, input.top + 10, left - offset + full + 3, input.bottom - 10}, uiAccent(0.32f), 4);
            textLine(shown, left - offset, y, editing ? full + 40 : visible, value_font, gray(0.92f));
            target_->PopAxisAlignedClip();
        }
        if (editing && !ui.selected) line(left + caret - offset, input.top + 12, left + caret - offset, input.bottom - 12, accent, 2);
        if (layout.browses(index))
            button(layout.browse(index), index == wine_field ? std::wstring(tr(L"Proton / Wine")) + L"…" :
                   scriptField(index) ? std::wstring(ui.testing ? tr(L"Testowanie…") : tr(L"Testuj")) :
                   index == music_query_field ? std::wstring(ui.music_searching ? tr(L"Szukanie…") : tr(L"Szukaj")) : std::wstring(tr(L"Wybierz…")));
    }

    if (layout.chips_shown) {
        for (int index = 0; index < static_cast<int>(chips.size()); ++index) {
            const auto r = layout.chip(index);
            const bool on = ui.chipOn(index);
            const auto ink = drawButton(rect(r), on ? 1.0f : 0.0f, 1, false);
            captionLine(r, tr(chips[static_cast<size_t>(index)].label), 8, 8, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    for (int index = 0; index < static_cast<int>(layout.link_list.size()); ++index) {
        const auto r = layout.link(index);
        const auto text = linkText(ui, layout.link_list[static_cast<size_t>(index)]);
        card(r);
        const float y = middle(r), size = std::min(46.0f, r.bottom - r.top - 14);
        Rect disc{r.left + 14, y - size * 0.5f, r.left + 14 + size, y + size * 0.5f};
        if (ui.lined()) { rowIcon(r, text.icon, 0.94f); disc.right = r.left + layout.labelInset() - 16; }
        else {
            fill(disc, uiAccent(0.16f), 12);
            desktopGlyph(text.icon, (disc.left + disc.right) * 0.5f, y, size * 0.48f, gray(0.96f));
        }
        const float action = textAdvance(text.action, control_font);
        labelLine(text.action, r.right - 48 - action, y, action + 2, control_font, gray(0.80f));
        desktopGlyph(0xE76C, r.right - 26, y, 14, gray(0.70f));
        textGroup(text.title, text.detail, disc.right + 16, y, r.right - 64 - action - disc.right - 16, title_font, gray(0.95f), body, gray(0.55f), 1);
    }

    for (int index = 0; index < static_cast<int>(ui.options.size()); ++index) {
        if (!ui.optionOn(index)) continue;
        // An option's card: its title, then a choice's list or a switch (and Aurelia's "…").
        const auto& option = ui.options[static_cast<size_t>(index)];
        const auto r = layout.option(index);
        card(r);
        const float y = middle(r);
        float right = r.right - 24;
        if (option.location()) {
            const bool lined = ui.lined();
            if (lined) rowIcon(r, optionIcon(option.kind), 0.94f);
            const float left = r.left + (lined ? layout.labelInset() : 24.0f);
            const bool active = ui.focus == Item::option && ui.option == index;
            const float apart = std::min(14.0f, (r.bottom - r.top) * 0.22f);
            if (option.editable) {
                float btn_right = 0.0f;
                if (option.overridden) {
                    const auto reset = layout.optionReset(index);
                    drawButton(rect(reset), 0, 1, false);
                    desktopGlyph(0xE72C, (reset.left + reset.right) * 0.5f, middle(reset), 17.0f, gray(0.86f));
                    btn_right = Layout::more_width + Layout::gap;
                }
                if (option.more) {
                    const auto open = layout.optionMore(index);
                    button(open, tr(L"Otwórz"));
                    btn_right += 130.0f + Layout::gap;
                }
                const auto change = layout.control(r, btn_right, 150.0f);
                const float width = change.left - left - 16.0f;
                const std::wstring shown = option.value.empty() ? std::wstring(tr(L"Domyślny (klient sklepu)")) : option.value;
                const float lbl_w = std::min(width, textAdvance(option.label, title_font) + 4.0f);
                textLine(option.label, left, y - apart, lbl_w, title_font, gray(0.95f));
                if (option.overridden && width - lbl_w > 78.0f) {
                    const std::wstring tag = tr(L"Własny");
                    const float tw = textAdvance(tag, body) + 16.0f;
                    const Rect badge{left + lbl_w + 10.0f, y - apart - 10.0f, left + lbl_w + 10.0f + tw, y - apart + 10.0f};
                    fill(badge, uiAccent(0.22f), 7.0f);
                    textLine(tag, badge.left + 4.0f, y - apart, tw - 8.0f, body, gray(0.96f), DWRITE_TEXT_ALIGNMENT_CENTER);
                }
                const auto value_ink = option.value.empty() ? gray(0.45f) : active ? gray(0.90f) : gray(0.58f);
                if (active && !option.value.empty()) fadingLine(shown, left, y + apart, width, body, value_ink, true);
                else textLine(option.value.empty() ? shown : elideStart(shown, width, body), left, y + apart, width, body, value_ink);
                button(change, tr(L"Zmień…"));
            } else {
                const auto open = layout.control(r, 0, layout.extras ? 160 : 204);
                const float width = open.left - left - 16;
                textLine(option.label, left, y - apart, width, title_font, gray(0.95f));
                if (active) fadingLine(option.value, left, y + apart, width, body, gray(0.90f), true);
                else textLine(elideStart(option.value, width, body), left, y + apart, width, body, gray(0.55f));
                button(open, layout.extras ? tr(L"Otwórz") : tr(L"Otwórz folder"));
            }
            continue;
        }
        if (option.kind == Option::Kind::fps_limit) {
            const bool able = option.blocked.empty();
            const float left = r.left + layout.labelInset(), room = layout.ring(0).left - left - 16;
            rowIcon(r, optionIcon(option.kind), able ? 0.94f : 0.42f);
            for (int which = 0; which < limit_rings; ++which) drawLimitRing(rect(layout.ring(which)), which, option, false, false, which ? title_font : control_font);
            textGroup(option.label, able ? option.value : option.blocked, left, y, room, title_font, gray(able ? 0.95f : 0.50f), body, gray(0.55f), able ? 1 : 2);
            continue;
        }
        const bool lined = ui.lined();
        if (lined) rowIcon(r, optionIcon(option.kind), 0.94f);
        if (option.choice()) {
            const auto value = layout.optionValue(index);
            picker(value, option.value);
            right = value.left - 16;
        } else {
            if (option.more) {
                const auto more = layout.optionMore(index);
                drawButton(rect(more), 0, 1, false);
                brush(gray(0.86f));
                for (int dot = -1; dot <= 1; ++dot)
                    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F((more.left + more.right) * 0.5f + 7.0f * static_cast<float>(dot), middle(more)), 2.2f, 2.2f), solid_.Get());
                right = more.left - 18;
            }
            if (option.kind == Option::Kind::lossless_get) { desktopGlyph(0xE8A7, right - 14, y, 19, gray(0.80f)); right -= 44; } // Opens its page.
            else { toggle(right, y, option.on, true); right -= 66.0f + 148 + 12; }
        }
        const float left = r.left + (lined ? layout.labelInset() : 24.0f);
        const auto dot = option.label.find(L" · "); // Whose it is, under it.
        if (dot == std::wstring::npos) textLine(option.label, left, y, right - left, title_font, gray(0.93f));
        else textGroup(option.label.substr(0, dot), option.label.substr(dot + 3), left, y, right - left, title_font, gray(0.93f), body, gray(0.55f), 1);
    }

    const auto sectionLine = [&](Rect r, const std::wstring& title) { // A section: its name.
        textLine(title, r.left + 4, middle(r), r.right - r.left, menu_font_.Get(), gray(0.80f));
    };
    for (const auto& line : layout.lines)
        if (line.kind == PageLine::Kind::heading) sectionLine(layout.lineRect(line), line.index ? tr(L"Więcej") : tr(L"Obraz i wydajność"));
    if (!layout.lines.empty()) flowEnd();

    const auto flowHeading = [&](Rect r, const std::wstring& text) { textLine(text, r.left + 4, middle(r), r.right - r.left - 8, menu_font_.Get(), gray(0.80f)); };
    const auto flowSeen = [&](Rect r) { const auto view = layout.flowView(); return r.bottom > view.top && r.top < view.bottom; };
    const auto disc = [&](Rect r, wchar_t icon, float ink, bool on) {
        const Rect box{r.left + 12, middle(r) - 20, r.left + 52, middle(r) + 20};
        fill(box, on ? uiAccent(0.20f) : gray(1, 0.05f), 11);
        desktopGlyph(icon, (box.left + box.right) * 0.5f, middle(box), 19, gray(ink));
    };
    if (layout.variables) {
        const auto tool = layout.card(0);
        card(tool);
        const auto value = layout.varTool();
        textGroup(ui.vars_tool_title, ui.vars_tool_note, tool.left + 24, middle(tool), value.left - tool.left - 40, title_font, gray(0.93f), body, gray(0.58f), 1);
        picker(value, ui.vars_tool, ui.vars_ready);
        flowBegin();
        for (const auto& item : layout.flow_lines) {
            const auto r = layout.flowLine(item);
            if (!flowSeen(r)) continue;
            const auto& row = ui.var_rows[static_cast<size_t>(item.row)];
            if (item.heading) { flowHeading(r, row.heading); continue; }
            card(r);
            const bool able = ui.vars_ready && (row.known || row.on);
            disc(r, row.icon, able ? 0.94f : 0.42f, row.on);
            float right = r.right - 24;
            if (row.list) {
                const auto box = layout.varControl(item.row);
                picker(box, row.value, able);
                right = box.left;
            } else {
                toggle(right, middle(r), row.on, false);
                right -= 52;
                if (!row.value.empty()) { // A value of the user's own.
                    const float w = std::min(150.0f, textAdvance(row.value, body) + 28);
                    const Rect pill{right - 14 - w, middle(r) - 16, right - 14, middle(r) + 16};
                    fill(pill, uiAccent(0.16f), 16);
                    labelLine(row.value, pill.left + 6, middle(r), w - 12, body, gray(0.94f), DWRITE_TEXT_ALIGNMENT_CENTER);
                    right = pill.left;
                }
            }
            const float name_w = std::min(330.0f, textAdvance(row.variable, body) + 2);
            textLine(row.variable, right - 18 - name_w, middle(r), name_w, body, gray(able ? 0.46f : 0.34f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            textGroup(row.title, row.detail, r.left + 68, middle(r), right - 34 - name_w - r.left - 68, title_font, gray(able ? 0.95f : 0.50f), body, gray(able ? 0.58f : 0.42f), 1);
        }
        flowEnd();
    }

    if (layout.changes) {
        // "Co ta gra ma inaczej": the set as a whole (copied, or another game's put on this one), then a row per thing.
        const auto top = layout.card(0);
        card(top);
        const auto left_button = ui.changes_from.empty() ? layout.changesCopy() : layout.changesPaste();
        const bool any = ui.changes_count > 0;
        const float room = (any || !ui.changes_from.empty() ? left_button.left - 20 : top.right - 24) - top.left - 24;
        textGroup(any ? tr(L"Własne ustawienia: ") + std::to_wstring(ui.changes_count) : std::wstring(tr(L"Wszystko jak w ustawieniach ogólnych")),
                  any ? tr(L"Reszta jest jak w ustawieniach ogólnych.") : tr(L"To, co zmienisz tylko dla tej gry, pojawi się tutaj."), top.left + 24, middle(top), room, title_font, gray(0.93f), body, gray(0.58f), 1);
        if (any) button(layout.changesCopy(), tr(L"Kopiuj ustawienia"));
        if (!ui.changes_from.empty()) button(layout.changesPaste(), tr(L"Wklej z: ") + ui.changes_from);
        flowBegin();
        for (const auto& item : layout.flow_lines) {
            const auto r = layout.flowLine(item);
            if (!flowSeen(r)) continue;
            const auto& row = ui.change_rows[static_cast<size_t>(item.row)];
            if (item.heading) { flowHeading(r, row.heading); continue; }
            card(r);
            disc(r, row.icon, row.undone ? 0.50f : 0.94f, !row.undone);
            const auto undo = layout.changeUndo(item.row);
            button(undo, row.undone ? tr(L"Przywróć") : tr(L"Cofnij"));
            const float left = r.left + 68, room_w = undo.left - 20 - left, title_w = std::min(room_w * 0.5f, textAdvance(row.title, title_font) + 2);
            textLine(row.title, left, middle(r), title_w, title_font, gray(row.undone ? 0.55f : 0.95f));
            const float value_x = left + std::max(title_w + 20, room_w * 0.36f);
            textGroup(row.undone ? row.general : row.value, row.undone ? std::wstring(tr(L"Jak w ustawieniach ogólnych")) : tr(L"W ogólnych: ") + row.general,
                      value_x, middle(r), undo.left - 20 - value_x, title_font, gray(row.undone ? 0.55f : 0.95f), body, gray(0.55f), 1);
        }
        flowEnd();
    }

    if (layout.mods) {
        // Mody: where they go (an emulator's folder is its own), then a card per mod.
        const auto folder = layout.modsFolderRow();
        card(folder);
        const bool emulator = !ui.mod_target.empty();
        const float text_right = (emulator ? layout.modsFolderButton() : layout.modsOpenButton()).left - 20;
        textGroup(emulator ? ui.mod_target : std::wstring(tr(L"Folder programu gry")), elideStart(ui.mod_folder, text_right - folder.left - 24, body),
                  folder.left + 24, middle(folder), text_right - folder.left - 24, title_font, gray(0.93f), body, gray(0.58f), 1);
        button(layout.modsFolderButton(), emulator ? tr(L"Otwórz folder") : tr(L"Zmień…"), !ui.mod_busy);
        if (!emulator) button(layout.modsOpenButton(), tr(L"Otwórz folder"));
        if (layout.mod_warning) { // Its anti-cheat: before anything is installed.
            const auto strip = layout.warningRow();
            const D2D1_COLOR_F amber = D2D1::ColorF(0xffcf82);
            fill(strip, {amber.r, amber.g, amber.b, 0.13f}, 12);
            desktopGlyph(wchar_t{0xE946}, strip.left + 24, middle(strip), 17, amber);
            textLine(ui.mod_warning, strip.left + 46, middle(strip), strip.right - strip.left - 60, body, amber);
        }
        flowBegin();
        for (const auto& item : layout.flow_lines) {
            const int row = item.row;
            const auto at = layout.flowLine(item);
            if (!flowSeen(at)) continue;
            if (item.heading) { flowHeading(at, ui.mod_rows[static_cast<size_t>(row)].heading); continue; }
            const D2D1_COLOR_F featured = D2D1::ColorF(0xffcf82);
            const D2D1_COLOR_F detected = D2D1::ColorF(0x7fe0c3);
            const auto& mod = ui.mod_rows[static_cast<size_t>(row)];
            const auto r = layout.modRow(row);
            card(r);
            auto name = layout.modName(row);
            if (mod.icon) { // A game's mod: what it is, where it stands beside its name, what it does under it.
                const bool able = mod.available || mod.installed || mod.recommended;
                disc(r, mod.icon, able ? 0.94f : 0.42f, mod.installed);
                const auto method = layout.modMethod(row);
                const float left = r.left + 68, end = mod.methods ? method.left - 16 : mod.removable ? layout.modRemove(row).left - 16 : mod.action.empty() ? r.right - 24 : layout.modAction(row).left - 16;
                const float title_w = std::min(end - left, textAdvance(mod.name, title_font) + 2);
                textLine(mod.name, left, middle(r) - 11, title_w, title_font, gray(able ? 0.95f : 0.50f));
                float x = left + title_w + 14;
                if (mod.current && end - x > 40) { desktopGlyph(wchar_t{0xE73E}, x + 7, middle(r) - 11, 14, detected); x += 22; }
                if (!mod.state.empty() && end - x > 40) textLine(mod.state, x, middle(r) - 11, end - x, body, mod.installed ? detected : gray(0.55f));
                textLine(mod.detail, left, middle(r) + 14, end - left, body, gray(able ? 0.58f : 0.42f));
                if (mod.methods) picker(method, mod.method, !ui.mod_busy);
                if (!mod.action.empty()) button(layout.modAction(row), mod.action, mod.available && !ui.mod_busy);
                if (mod.removable) button(layout.modRemove(row), mod.confirm_remove ? tr(L"Potwierdź") : tr(L"Usuń"), !ui.mod_busy, true);
                continue;
            }
            if (mod.group != custom_game_ui::ModGroup::none || mod.recommended) {
                const auto color = mod.recommended ? D2D1_COLOR_F{featured.r, featured.g, featured.b, .085f} : gray(1, .055f);
                brush(color);
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(r.left, r.top, r.right, r.bottom), 14, 14), solid_.Get());
                const auto icon = mod.recommended ? 0xE734 : ui.modOpen(mod.group) ? 0xE70D : 0xE76C;
                desktopGlyph(static_cast<wchar_t>(icon), name.left + 8, middle(name), 17, mod.recommended ? featured : gray(.88f));
                name.left += 34;
                if (!mod.recommended) name.right = layout.modAction(row).left - 16;
            } else name.left += 34;
            if (mod.profile_index >= 0) name.right = layout.modMethod(row).right - 162;
            textLine(mod.name, name.left, middle(name) - 11, name.right - name.left, title_font,
                     mod.recommended ? featured : mod.installed ? gray(0.96f) : gray(mod.available ? 0.88f : 0.48f));
            textLine(mod.status, name.left, middle(name) + 14, name.right - name.left, body, mod.installed ? detected : gray(mod.available ? 0.56f : 0.40f));
            const auto method = layout.modMethod(row);
            if (mod.profile_index >= 0) {
                const auto badge = D2D1::RectF(method.right - 150, middle(method) - 16, method.right - 10, middle(method) + 16);
                brush(mod.installed ? D2D1_COLOR_F{detected.r, detected.g, detected.b, .12f} : gray(1, .05f));
                target_->FillRoundedRectangle(corners::rect(badge, 16, 16), solid_.Get());
                textLine(mod.method, badge.left, middle(method), 140, body, mod.installed ? detected : gray(.65f), DWRITE_TEXT_ALIGNMENT_CENTER);
            } else if (mod.methods) picker(method, mod.method, !ui.mod_busy);
            else if (!mod.method.empty()) textLine(mod.method, method.left, middle(method), method.right - method.left - 16, body, mod.recommended ? featured : gray(0.55f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            button(layout.modAction(row), mod.action, mod.available && !ui.mod_busy);
            if (mod.removable) button(layout.modRemove(row), mod.confirm_remove ? tr(L"Potwierdź") : tr(L"Usuń"), !ui.mod_busy, true);
        }
        flowEnd();
    }

    if (layout.general && (layout.meta_identify || layout.meta_overridden)) {
        if (layout.meta_identify) button(layout.metaIdentifyButton(), ui.meta_identified ? tr(L"Zidentyfikuj ponownie…") : tr(L"Zidentyfikuj grę…"));
        if (layout.meta_overridden)
            button(layout.metaRestoreButton(), ui.meta_confirm_restore ? tr(L"Potwierdź przywrócenie") : tr(L"Przywróć automatyczne"), true, ui.meta_confirm_restore);
        if (!ui.meta_identity.empty()) {
            const auto row = layout.metaActionsRow();
            const float x = (layout.meta_overridden ? layout.metaRestoreButton() : layout.metaIdentifyButton()).right + 16;
            if (row.right - x > 80) textLine(ui.meta_identity, x, middle(row), row.right - x - 4, body, gray(0.55f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
    }

    if (layout.artwork) {
        bindCustomPoster();
        const std::array<const wchar_t*, 7> slot_names{tr(L"Kwadrat"), tr(L"Plakat"), tr(L"Kafel poziomy"), tr(L"Tło"), tr(L"Logo"), tr(L"Płyta"), tr(L"Skan")};
        constexpr Item slot_items[7] = {Item::art_cover, Item::art_poster, Item::art_landscape, Item::art_hero, Item::art_logo, Item::art_disc, Item::art_scan};
        for (int i = 0; i < 7; ++i) {
            const auto r = layout.artSlot(i);
            const float hv = smoothHover(0x7400u + static_cast<uint32_t>(i),
                                         context_->custom_editor_hover == slot_items[i] && ui.focus != slot_items[i]);
            card(r);
            if (hv > 0.003f) {
                fill(r, gray(1, 0.055f * hv), 16);
                outline(r, uiAccent(0.65f * hv), 1.5f, 16);
            }
            const auto preview = D2D1::RectF(r.left + 8, r.top + 8, r.right - 8, r.bottom - 34);
            auto& art = props_art_[static_cast<size_t>(i)];
            if (art.bitmap) drawPropsPicture(art, preview, 10, i == 4);
            else {
                fill({preview.left, preview.top, preview.right, preview.bottom}, gray(0.025f), 10);
                textLine(i == 6 ? tr(L"Pobierz") : tr(L"Brak"), preview.left + 8, (preview.top + preview.bottom) * 0.5f, preview.right - preview.left - 16, body, gray(0.45f), DWRITE_TEXT_ALIGNMENT_CENTER);
                outline({preview.left, preview.top, preview.right, preview.bottom}, gray(1, 0.08f + 0.14f * hv), 1.0f, 10);
            }
            textLine(slot_names[static_cast<size_t>(i)], r.left + 12, r.bottom - 17, r.right - r.left - 24, body, gray(0.94f + 0.04f * hv), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        button(layout.artAction(0), tr(L"Kadruj okładkę"));
        button(layout.artAction(1), tr(L"Kadruj tło"));
        button(layout.artAction(2), tr(L"Pobierz grafiki ponownie"));
    }

    if (layout.music) {
        // Muzyka: the game's track (Odsłuchaj, Bez muzyki), then a card per YouTube result (its row listens, Użyj picks).
        const auto current = layout.musicCurrentRow();
        card(current);
        float right = current.right - 24;
        if (layout.music_forget) {
            const auto forget = layout.musicForget();
            button(forget, ui.music_silenced ? tr(L"Automatycznie") : ui.music_confirm_forget ? tr(L"Potwierdź") : tr(L"Bez muzyki"), true,
                   !ui.music_silenced);
            right = forget.left - 16;
        }
        if (layout.music_has) {
            const auto play = layout.musicPlay();
            button(play, ui.music_loading == "@current" ? tr(L"Wczytywanie…") : ui.music_playing == "@current" ? tr(L"Zatrzymaj") : tr(L"Odsłuchaj"));
            right = play.left - 16;
        }
        textGroup(ui.music_title, ui.music_origin, current.left + 24, middle(current), right - current.left - 24, title_font,
                  gray(ui.music_has ? 0.96f : 0.70f), body, ui.music_picked.empty() ? gray(0.55f) : uiAccent(0.95f), 1);
        for (int row = 0; row < layout.music_count; ++row) {
            const auto& item = ui.music_rows[static_cast<size_t>(row)];
            const auto r = layout.musicRow(row);
            card(r);
            const bool playing = ui.music_playing == item.id, loading = ui.music_loading == item.id || ui.music_loading == "@use:" + item.id;
            const bool picked = !ui.music_picked.empty() && ui.music_picked == item.id;
            const auto use = layout.musicUse(row);
            button(use, picked ? tr(L"Wybrana") : ui.music_loading == "@use:" + item.id ? tr(L"Pobieranie…") : tr(L"Użyj"), !picked && ui.music_loading.empty());
            // Its state before the title: ▶ playing, … fetched.
            const float x = r.left + 24, y = middle(r);
            const auto mark = playing ? accent : gray(0.55f);
            if (playing) {
                for (int bar = 0; bar < 3; ++bar) fill({x + bar * 7.0f, y - 8 + bar * 3.0f, x + bar * 7.0f + 4, y + 8}, mark, 1.5f);
            } else if (loading) {
                textLine(L"…", x, y, 24, title_font, mark);
            } else {
                brush(mark);
                Microsoft::WRL::ComPtr<ID2D1PathGeometry> triangle;
                if (SUCCEEDED(factory_->CreatePathGeometry(&triangle))) {
                    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
                    if (SUCCEEDED(triangle->Open(&sink))) {
                        sink->BeginFigure(D2D1::Point2F(x + 2, y - 8), D2D1_FIGURE_BEGIN_FILLED);
                        sink->AddLine(D2D1::Point2F(x + 16, y)); sink->AddLine(D2D1::Point2F(x + 2, y + 8));
                        sink->EndFigure(D2D1_FIGURE_END_CLOSED); sink->Close();
                        target_->FillGeometry(triangle.Get(), solid_.Get());
                    }
                }
            }
            textGroup(item.title, item.detail, x + 36, y, use.left - 20 - x - 36, title_font, gray(playing ? 0.98f : 0.90f), body, gray(0.55f), 1);
        }
        if (layout.music_count == 0 && !ui.music_searching && ui.note.empty() && ui.error.empty()) {
            const auto first = layout.musicRow(0);
            textLine(tr(L"Wyniki pojawią się tutaj: odsłuchaj je, zanim wybierzesz."), first.left + 24, middle(first), first.right - first.left - 48, body, gray(0.45f));
        }
    }

    if (layout.extras) {
        for (int i = 0; i < static_cast<int>(layout.section_list.size()); ++i) sectionLine(layout.sectionHeading(i), layout.section_list[static_cast<size_t>(i)].title);
        if (layout.saves) { // The saves in one row: when the last copy was made, what can be done.
            const auto r = layout.extraRow(0);
            card(r);
            for (int i = 0; i < layout.saves; ++i) { const auto& ex = ui.extra_rows[static_cast<size_t>(i)]; button(layout.extraAction(i), ex.action, ex.enabled); }
            textGroup(ui.saves_title, ui.saves_status, r.left + 24, middle(r), layout.extraAction(0).left - 20 - r.left - 24, title_font, gray(0.93f), body, gray(0.55f), 1);
        }
        for (int i = layout.saves; i < ui.extraCount(); ++i) {
            const auto& ex = ui.extra_rows[static_cast<size_t>(i)];
            const auto r = layout.extraRow(i);
            card(r);
            const float cy = middle(r);
            if (ex.toggle) {
                const float right = r.right - 24;
                toggle(right, cy, ex.on, false);
                textGroup(ex.label, ex.status, r.left + 24, cy, right - 66 - 12 - r.left - 24, title_font, gray(0.93f), body, gray(0.55f), 1);
            } else {
                const auto btn = layout.extraAction(i);
                button(btn, ex.action, ex.enabled);
                textGroup(ex.label, ex.status, r.left + 24, cy, btn.left - 20 - r.left - 24, title_font, gray(ex.enabled ? 0.93f : 0.48f), body, gray(0.55f), 1);
            }
        }
        if (layout.nfc) {
            const auto tag = layout.nfcCardRow();
            card(tag);
            const bool bound = !ui.nfc_uid.empty();
            const float buttons_left = bound && !ui.nfc_pairing ? layout.nfcUnbindButton().left : layout.nfcBindButton().left;
            const std::wstring reader_info = ui.nfc_reader.empty() ? std::wstring(tr(L"Brak czytnika PC/SC")) : ui.nfc_reader;
            const std::wstring tag_status = ui.nfc_pairing ? std::wstring(tr(L"Przyłóż kartę NFC do czytnika…")) :
                                            bound ? (L"UID: " + ui.nfc_uid + L" · " + reader_info) : reader_info;
            textGroup(tr(L"Powiązana karta NFC"), tag_status, tag.left + 24, middle(tag), buttons_left - tag.left - 36, title_font,
                      gray(0.93f), body, (ui.nfc_pairing || bound) ? uiAccent(0.95f) : gray(0.55f), 1);
            if (bound && !ui.nfc_pairing) button(layout.nfcUnbindButton(), tr(L"Odepnij"), true, true);
            button(layout.nfcBindButton(), ui.nfc_pairing ? tr(L"Anuluj") : bound ? tr(L"Zmień kartę") : tr(L"Powiąż kartę"));

            if (bound) {
                const auto suspend = layout.nfcSuspendRow();
                card(suspend);
                const float suspend_right = suspend.right - 24;
                toggle(suspend_right, middle(suspend), ui.nfc_suspend, false);
                const std::wstring suspend_hint = ui.nfc_quick_resume
                    ? tr(L"Zdejmij kartę NFC z czytnika, a gra stanie. Przyłóż, a ruszy dalej.")
                    : tr(L"Wymaga Szybkiego wznawiania (Ustawienia → Tryb gry)");
                textGroup(tr(L"Zabranie karty wstrzymuje grę"), suspend_hint, suspend.left + 24, middle(suspend),
                          suspend_right - 66 - 12 - suspend.left - 24, title_font, gray(0.93f), body, gray(0.55f), 1);
            }
        }
        flowEnd();
    }

    if (ui.posterVisible()) {
        // The poster the typed name finds (or the game's own), "Zidentyfikuj grę" under it.
        bindCustomPoster();
        const auto box = layout.posterBox();
        const float radius = 14;
        fill(box, gray(0.03f), radius);
        const bool loading = ui.poster == Poster::loading;
        if (custom_poster_.bitmap) fillPoster(custom_poster_, rect(box), radius, loading ? 0.45f : 1.0f, false, nullptr);
        const wchar_t* caption = loading ? tr(L"Szukanie okładki…") : ui.poster == Poster::missing ? tr(L"Nie znaleziono okładki") :
                                 ui.poster == Poster::none ? tr(L"Okładka według nazwy") : nullptr;
        if (caption && (!custom_poster_.bitmap || loading)) {
            const auto alignment = body->GetTextAlignment();
            body->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            const float width = box.right - box.left - 32, height = paragraph(caption, box.left + 16, 0, width, body, gray(0), 3, false);
            paragraph(caption, box.left + 16, (box.top + box.bottom - height) * 0.5f, width, body, gray(custom_poster_.bitmap ? 0.92f : 0.46f), 3);
            body->SetTextAlignment(alignment);
        }
        outline(box, gray(1, 0.10f), 1.0f, radius);
        button(layout.identify(), tr(L"Zidentyfikuj grę"));
    }
    page_in.reset();
    if (layout.flowOver() > 0) {
        const auto view = layout.flowView();
        line(view.left, view.bottom + 14, view.right, view.bottom + 14, gray(1, 0.10f), 1.0f);
    }
    if (!ui.error.empty() || !ui.note.empty()) {
        // An error, else a script test's or a mod's outcome (red when it failed).
        const auto error = layout.error();
        textLine(ui.error.empty() ? ui.note : ui.error, error.left, middle(error), error.right - error.left, body, ui.error.empty() && !ui.note_failed ? gray(0.70f) : palette::danger());
    }
    if (ui.subpage()) {
        const auto r = layout.button(Item::page_back);
        const auto ink = drawButton(rect(r), 0, 1, false, false, true);
        const auto name = tabLabel(ui, ui.tab);
        const float width = std::min(textAdvance(name, control_font), r.right - r.left - 60), x = (r.left + r.right - width - 24) * 0.5f;
        desktopGlyph(0xE72B, x + 7, middle(r), 15, ink);
        fadingLine(name, x + 24, middle(r), width + 2, control_font, ink, ui.focus == Item::page_back);
    } else if (ui.editing()) // Only the entry goes; the game's file stays (red: it cannot be undone).
        button(layout.button(Item::remove), ui.confirm_remove ? tr(L"Potwierdź") : tr(L"Usuń z biblioteki"), true, true);
    if (!ui.instantTab()) button(layout.button(Item::cancel), ui.flags ? tr(L"Cofnij zmiany") : tr(L"Anuluj"));
    button(layout.button(Item::save), ui.saved ? tr(L"Zapisane") : ui.flags ? tr(L"Gotowe") : tr(L"Zapisz"));

    if (ui.dropdown.open && !ui.dropdown.items.empty()) {
        // The list a choice or a method opened, over everything: the chosen value ticked.
        const auto box = layout.dropdownBox();
        for (int ring = 3; ring >= 1; --ring) { // A soft shadow.
            const float spread = 4.0f * static_cast<float>(ring);
            fill({box.left - spread, box.top - spread + 6, box.right + spread, box.bottom + spread + 6}, gray(0, 0.10f), 16 + spread);
        }
        fill(box, gray(0.12f), 16);
        outline(box, gray(1, 0.10f), 1.0f, 16);
        const int count = static_cast<int>(ui.dropdown.items.size()), first = layout.dropdownFirst();
        const int shown = std::min(count, Layout::drop_visible);
        for (int item = first; item < std::min(count, first + Layout::drop_visible); ++item) {
            const auto r = layout.dropdownRow(item);
            if (ui.dropdown.isDivider(item)) {
                line(r.left + 16, middle(r), r.right - 16, middle(r), gray(1, 0.14f), 1.0f);
                continue;
            }
            if (item == ui.dropdown.focus) fill(r, gray(1, 0.08f), 12);
            const bool chosen = item == ui.dropdown.chosen;
            fadingLine(ui.dropdown.items[static_cast<size_t>(item)], r.left + 18, middle(r), r.right - r.left - 58, control_font, chosen ? gray(0.98f) : gray(0.80f), item == ui.dropdown.focus);
            if (chosen) { // A tick.
                const float x = r.right - 28, y = middle(r);
                line(x - 7, y, x - 2, y + 5, accent, 2.2f);
                line(x - 2, y + 5, x + 7, y - 5, accent, 2.2f);
            }
        }
        draw(ui::Scrollbar{.x = box.right - 7, .top = box.top + 10, .bottom = box.bottom - 10, .offset = static_cast<float>(first), .range = static_cast<float>(count - shown), .page = static_cast<float>(shown)});
    }

    // Autocomplete popup under wine_field / dll_field when typing without the on-screen keyboard.
    if (!ui.suggestions.empty() && !ui.dropdown.open && !(context_->keyboard && context_->keyboard->open) && ui.suggestion_field >= 0) {
        const int count = std::min(6, static_cast<int>(ui.suggestions.size()));
        const auto box = layout.suggestBox(ui.suggestion_field, count);
        for (int ring = 3; ring >= 1; --ring) {
            const float spread = 4.0f * static_cast<float>(ring);
            fill({box.left - spread, box.top - spread + 6.0f, box.right + spread, box.bottom + spread + 6.0f}, gray(0, 0.12f), 14.0f + spread);
        }
        fill(box, gray(0.11f), 14.0f);
        outline(box, gray(1, 0.14f), 1.0f, 14.0f);
        for (int i = 0; i < count; ++i) {
            const auto& item = ui.suggestions[static_cast<size_t>(i)];
            const auto r = layout.suggestRow(ui.suggestion_field, count, i);
            const bool active = i == ui.suggestion;
            if (active) fill(r, uiAccent(0.22f), 10.0f);
            float right = r.right - 14.0f;
            if (!item.tag.empty()) {
                const float tw = std::min(120.0f, textAdvance(item.tag, body) + 18.0f);
                const Rect badge{right - tw, middle(r) - 11.0f, right, middle(r) + 11.0f};
                fill(badge, uiAccent(0.18f), 8.0f);
                textLine(item.tag, badge.left + 4.0f, middle(r), tw - 8.0f, body, gray(0.92f), DWRITE_TEXT_ALIGNMENT_CENTER);
                right = badge.left - 12.0f;
            }
            const float label_w = std::min((right - r.left - 24.0f) * 0.56f, textAdvance(item.label, control_font) + 6.0f);
            textLine(item.label, r.left + 14.0f, middle(r), label_w, control_font, active ? gray(0.99f) : gray(0.90f));
            const float detail_x = r.left + 14.0f + label_w + 12.0f;
            if (right - detail_x > 40.0f)
                textLine(item.detail, detail_x, middle(r), right - detail_x, body, gray(active ? 0.80f : 0.58f));
        }
        line(box.left + 12.0f, box.bottom - 24.0f, box.right - 12.0f, box.bottom - 24.0f, gray(1, 0.08f), 1.0f);
        textLine(tr(L"Tab: wstaw  ·  ↑↓: wybierz  ·  Esc: zamknij"), box.left + 14.0f, box.bottom - 12.0f, box.right - box.left - 28.0f, body, gray(0.50f));
    }

    // One's own frame limit: the number large, a step to each side.
    if (ui.limit_open && layout.limit_row >= 0) {
        const auto box = layout.limitBox();
        const float x = (box.left + box.right) * 0.5f, y = box.top + 128, width = box.right - box.left;
        for (int ring = 3; ring >= 1; --ring) { // A soft shadow.
            const float spread = 5.0f * static_cast<float>(ring);
            fill({box.left - spread, box.top - spread + 8, box.right + spread, box.bottom + spread + 8}, gray(0, 0.12f), 24 + spread);
        }
        fill(box, gray(0.12f), 24);
        outline(box, gray(1, 0.10f), 1.0f, 24);
        textLine(tr(L"Własny limit"), box.left + 28, box.top + 36, 260, title_font, gray(0.96f));
        if (ui.limit_hz) textLine(std::wstring(tr(L"Ten ekran")) + L": " + std::to_wstring(ui.limit_hz) + L" Hz", box.right - 28 - 220, box.top + 36, 220, body, gray(0.60f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        labelLine(ui.limit_value ? std::to_wstring(ui.limit_value) : std::wstring(L"0"), x - 110, y, 220, clock_font_.Get(), accent, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (ui.limit_value > min_limit) labelLine(std::to_wstring(ui.limit_value - 1), box.left + 56, y, 110, title_font, gray(0.42f), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (ui.limit_value < max_limit) labelLine(std::to_wstring(ui.limit_value + 1), box.right - 166, y, 110, title_font, gray(0.42f), DWRITE_TEXT_ALIGNMENT_CENTER);
        for (const float side : {-1.0f, 1.0f}) {
            const float tip = x + side * (width * 0.5f - 28);
            line(tip - side * 7, y - 9, tip, y, gray(0.75f), 2.2f);
            line(tip, y, tip - side * 7, y + 9, gray(0.75f), 2.2f);
        }
        labelLine(tr(L"klatek na sekundę, od 10 do 1000"), box.left + 24, box.top + 192, width - 48, body, gray(0.66f), DWRITE_TEXT_ALIGNMENT_CENTER);
        labelLine(tr(L"Lewo i prawo o 1, góra i dół o 10"), box.left + 24, box.top + 226, width - 48, body, gray(0.50f), DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // The focus: one outline that springs from item to item (no fill, so nothing behind it flickers).
    std::optional<Rect> ring;
    if (const auto& glide = context_->editor_glide) ring = Rect{glide->left, glide->top, glide->right, glide->bottom};
    else ring = focused_rect;
    if (ring) {
        // Round by focused control kind (never by oscillating spring height) so the corner radius never flickers.
        const bool card_focus = !ui.dropdown.open && (
            (ui.focus == Item::option && !ui.onLimit()) || ui.focus == Item::extra_row || ui.focus == Item::music_row ||
            ui.focus == Item::nfc_suspend || ui.focus == Item::page_link || ui.focus == Item::var_card || metaField(field(ui.focus)) || custom_game_ui::artSlotItem(ui.focus));
        const bool text_focus = !ui.dropdown.open && ui.fieldEditable();
        const float h = ring->bottom - ring->top;
        const bool inside = !ui.dropdown.open && layout.flows() && layout.scrolls(ui.focus); // Scrolled away by the wheel, it goes with its row.
        if (inside) { const auto view = layout.flowView(); target_->PushAxisAlignedClip(D2D1::RectF(view.left - 7, view.top - 7, view.right + 7, view.bottom + 7), D2D1_ANTIALIAS_MODE_ALIASED); }
        const float radius = ui.dropdown.open ? 12.0f : card_focus ? std::min(16.0f, h * 0.5f) : h * 0.5f;
        if (text_focus && !ui.field_editing) {
            outline({ring->left - 3, ring->top - 3, ring->right + 3, ring->bottom + 3}, gray(0.96f, 0.75f), 1.6f, radius + 3);
        } else if (text_focus && ui.field_editing) {
            outline({ring->left - 4, ring->top - 4, ring->right + 4, ring->bottom + 4}, gray(1.0f), 3.2f, radius + 4);
        } else {
            outline({ring->left - 4, ring->top - 4, ring->right + 4, ring->bottom + 4}, gray(0.96f), 2.5f, radius + 4);
        }
        if (inside) target_->PopAxisAlignedClip();
    }
}
