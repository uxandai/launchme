// Kontrolery and Dźwięk as the compact menu over the bar (device_popup.hpp): in the language of the game's menu on a
// held tile, a frosted panel (over a game, a plain translucent one) with a soft highlight on the chosen row. Dźwięk:
// the output's volume as a slider, mute as a switch, the outputs with a check on the default one; Kontrolery: each
// pad with its picture, name and battery, Połącz / Rozłącz on the chosen one, then Sparuj kontroler.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "device_popup.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;

void Renderer::drawDevicePopup() {
    const auto* state = context_->device_popup;
    if (!state || state->rows.empty()) return;
    const float alpha = smoothFade(context_->quick_progress);
    if (alpha < 0.004f) return;
    namespace dp = device_popup;
    const auto& layout = context_->device_popup_layout;
    const auto p = layout.panel(*state);
    const auto rect = D2D1::RectF(p.left, p.top, p.right, p.bottom);
    const bool glass = context_->overlay_glass;
    const float radius = glass ? 24.0f : 16.0f;
    tvModalShadow(rect, radius, alpha * 0.8f);
    const auto panel = glassPanel(corners::rect(rect, radius, radius), 24);
    glassFill(panel, color(0.035f, 0.038f, 0.047f, panel.frosted ? 0.66f : 0.92f), alpha);
    if (!glass && panel_borders_) {
        brush(color(1, 1, 1, 0.16f * alpha));
        target_->DrawRoundedRectangle(corners::rect(rect, radius, radius), solid_.Get(), 1.0f);
    }
    const auto& output = state->data.audio[0];
    const auto white = [&](float a = 1.0f) { return color(0.96f, 0.96f, 0.96f, a * alpha); };
    const auto gray = [&](float a = 1.0f) { return color(0.66f, 0.66f, 0.69f, a * alpha); };
    // A speaker centred on (x, cy): its body one closed outline, then round waves by the level, or a cross when muted.
    const auto speaker = [&](float x, float cy, bool muted, float level, D2D1_COLOR_F ink) {
        brush(ink);
        const float left = x - 14;
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> body; Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory_->CreatePathGeometry(body.GetAddressOf())) && SUCCEEDED(body->Open(sink.GetAddressOf()))) {
            sink->BeginFigure(D2D1::Point2F(left, cy - 5), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(D2D1::Point2F(left + 6, cy - 5)); sink->AddLine(D2D1::Point2F(left + 13, cy - 11));
            sink->AddLine(D2D1::Point2F(left + 13, cy + 11)); sink->AddLine(D2D1::Point2F(left + 6, cy + 5));
            sink->AddLine(D2D1::Point2F(left, cy + 5));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) target_->DrawGeometry(body.Get(), solid_.Get(), 2.0f, roundStroke());
        }
        const float mouth = left + 13;
        if (muted) { line(mouth + 6, cy - 5, mouth + 15, cy + 5, ink, 2.0f); line(mouth + 6, cy + 5, mouth + 15, cy - 5, ink, 2.0f); return; }
        for (int wave = 0; wave < 2; ++wave) {
            if (level < wave * 0.5f + 0.01f) break;
            const float r = 6.0f + wave * 5.0f, a = 0.8f; // Radius; half the arc's angle (radians).
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> arc; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (FAILED(factory_->CreatePathGeometry(arc.GetAddressOf())) || FAILED(arc->Open(s.GetAddressOf()))) break;
            s->BeginFigure(D2D1::Point2F(mouth + std::cos(a) * r, cy - std::sin(a) * r), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddArc(D2D1::ArcSegment(D2D1::Point2F(mouth + std::cos(a) * r, cy + std::sin(a) * r), D2D1::SizeF(r, r), 0,
                                       D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            if (SUCCEEDED(s->Close())) target_->DrawGeometry(arc.Get(), solid_.Get(), 2.0f, roundStroke());
        }
    };
    // The highlight springs between the rows (ViewContext::device_popup_glide, a fractional row).
    {
        const auto h = layout.highlight(*state, context_->device_popup_glide.value_or(static_cast<float>(state->selected)));
        const bool editing = state->editing;
        brush(color(0.86f, 0.86f, 0.86f, (editing ? 0.2f : 0.14f) * alpha));
        const float corner = glass ? 16.0f : 12.0f;
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(h.left, h.top, h.right, h.bottom), corner, corner), solid_.Get());
    }
    for (int i = 0; i < static_cast<int>(state->rows.size()); ++i) {
        const auto& row = state->rows[static_cast<size_t>(i)];
        const auto box = layout.row(*state, i);
        const auto r = D2D1::RectF(box.left, box.top, box.right, box.bottom);
        const bool chosen = state->selected == i;
        const float mid = (r.top + r.bottom) * 0.5f;
        switch (row.kind) {
        case dp::Kind::volume: {
            const bool on = output.available, editing = chosen && state->editing;
            speaker(r.left + 30, mid, output.muted, output.volume, white(on ? 1.0f : 0.4f));
            const auto t = layout.track(*state, i);
            const float cy = (t.top + t.bottom) * 0.5f, level = on ? std::clamp(output.volume, 0.0f, 1.0f) : 0.0f;
            brush(color(1, 1, 1, 0.16f * alpha));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(t.left, cy - 3, t.right, cy + 3), 3, 3), solid_.Get());
            const float x = t.left + (t.right - t.left) * level;
            brush(white(output.muted ? 0.4f : 1.0f));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(t.left, cy - 3, std::max(t.left + 6, x), cy + 3), 3, 3), solid_.Get());
            // The knob: grows and gets a ring while Left / Right drive it (A on the row).
            if (on) {
                const float knob = editing ? 11.0f : chosen ? 9.0f : 7.5f;
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, cy), knob, knob), solid_.Get());
                if (editing) target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, cy), knob + 5, knob + 5), solid_.Get(), 2.0f);
            }
            textLine(on ? std::to_wstring(static_cast<int>(std::lround(output.volume * 100))) + L"%" : std::wstring(L"—"), t.right + 12, cy, 58,
                     toast_font_.Get(), white(output.muted ? 0.5f : 1.0f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            break;
        }
        case dp::Kind::mute: {
            textLine(row.title, r.left + 20, mid, r.right - r.left - 100, menu_font_.Get(), white(output.available ? 1.0f : 0.45f));
            // A switch: lit when muted.
            const auto track = D2D1::RectF(r.right - 66, mid - 13, r.right - 18, mid + 13);
            brush(row.checked ? white() : color(1, 1, 1, 0.18f * alpha));
            target_->FillRoundedRectangle(corners::rect(track, 13, 13), solid_.Get());
            brush(row.checked ? color(0.06f, 0.065f, 0.075f, alpha) : white());
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(row.checked ? track.right - 13 : track.left + 13, mid), 9.5f, 9.5f), solid_.Get());
            break;
        }
        case dp::Kind::output:
            textLine(row.title, r.left + 20, mid, r.right - r.left - 72, menu_font_.Get(), white(row.checked ? 1.0f : 0.86f));
            if (row.checked) { // The default output: a check.
                const float x = r.right - 34;
                line(x - 8, mid, x - 2, mid + 6, white(), 2.4f); line(x - 2, mid + 6, x + 9, mid - 6, white(), 2.4f);
            }
            break;
        case dp::Kind::pad: {
            // The pad's picture at the left (its photo once downloaded, else the drawn art).
            const auto art = D2D1::RectF(r.left + 10, r.top + 8, r.left + 106, r.bottom - 8);
            const bool fading = alpha < 0.999f;
            if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                                  D2D1::IdentityMatrix(), alpha), nullptr);
            drawControllerPicture(row.picture, art);
            if (fading) target_->PopLayer();
            const bool action = chosen && !row.target.empty();
            const float text_left = art.right + 16, text_right = r.right - (action ? 120 : 16);
            textLine(row.title, text_left, mid - 12, text_right - text_left, menu_font_.Get(), white(row.connected ? 1.0f : 0.6f));
            textLine(row.subtitle, text_left, mid + 14, text_right - text_left, toast_sub_font_.Get(), gray(row.connected ? 1.0f : 0.7f));
            if (action) { // Połącz / Rozłącz for a Bluetooth pad: A does it.
                const auto chip = D2D1::RectF(r.right - 112, mid - 18, r.right - 12, mid + 18);
                brush(white());
                target_->FillRoundedRectangle(corners::rect(chip, 18, 18), solid_.Get());
                textLine(row.connected ? tr(L"Rozłącz") : tr(L"Połącz"), chip.left, mid, chip.right - chip.left, toast_font_.Get(),
                         color(0.06f, 0.065f, 0.075f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            break;
        }
        case dp::Kind::person: {
            friendPicture(row.person, row.title, row.network, D2D1::RectF(r.left + 12, mid - 24, r.left + 60, mid + 24), alpha);
            const bool join = row.connected;
            const float text_left = r.left + 80, text_right = r.right - (join ? 124 : 16);
            textLine(row.title, text_left, mid - 12, text_right - text_left, menu_font_.Get(), white());
            textLine(row.subtitle, text_left, mid + 14, text_right - text_left, toast_sub_font_.Get(), row.playing ? white(0.82f) : gray());
            if (join) { // Into their game: X, or a click here.
                const auto c = layout.chip(*state, i);
                const auto chip = D2D1::RectF(c.left, c.top, c.right, c.bottom);
                brush(chosen ? white() : color(1, 1, 1, 0.16f * alpha));
                target_->FillRoundedRectangle(corners::rect(chip, 18, 18), solid_.Get());
                textLine(tr(L"Dołącz"), chip.left, mid, chip.right - chip.left, toast_font_.Get(),
                         chosen ? color(0.06f, 0.065f, 0.075f, alpha) : white(), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            break;
        }
        case dp::Kind::pair: {
            const float x = r.left + 32;
            line(x - 9, mid, x + 9, mid, white(), 2.4f); line(x, mid - 9, x, mid + 9, white(), 2.4f);
            textLine(row.title, r.left + 58, mid, r.right - r.left - 78, menu_font_.Get(), white());
            break;
        }
        case dp::Kind::more: {
            textLine(row.title, r.left + 20, mid, r.right - r.left - 64, toast_font_.Get(), gray());
            const float x = r.right - 28;
            line(x - 4, mid - 7, x + 3, mid, gray(), 2.2f); line(x + 3, mid, x - 4, mid + 7, gray(), 2.2f);
            break;
        }
        }
    }
}
