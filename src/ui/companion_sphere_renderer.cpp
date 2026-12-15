// The companion memory sphere. Return projected positions in node order for labels and the card connector.
#include "renderer.hpp"
#include "renderer_internal.hpp"

#include <array>
#include <cmath>
#include <initializer_list>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
using palette::gray;
using render_detail::box;
float clamp01(float t) { return std::clamp(t, 0.0f, 1.0f); }
float span(float t, float from, float to) { return clamp01((t - from) / (to - from)); }
float easeOut(float t) { const float u = 1 - clamp01(t); return 1 - u * u * u; }
float easeInOut(float t) { t = clamp01(t); return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.0f) * 0.5f; }
// A pop: past its size a little, then settled.
float easeBack(float t) {
    t = clamp01(t);
    constexpr float c1 = 1.70158f, c3 = c1 + 1;
    const float u = t - 1;
    return 1 + c3 * u * u * u + c1 * u * u;
}
float fract(float v) { return v - std::floor(v); }
float hash01(float v) { return fract(std::sin(v * 12.9898f) * 43758.5453f); }

// A fixed Fibonacci shell. Only its breathing, light and orientation change with time.
struct Ember {
    float x, y, z, shell, start, wave, heat, size;
    int index;
};
const std::vector<Ember>& embers() {
    static const auto cloud = [] {
        constexpr int count = 900;
        std::vector<Ember> result;
        result.reserve(count);
        for (int i = 0; i < count; ++i) {
            const float fi = static_cast<float>(i);
            const float y = 1 - 2 * (fi + 0.5f) / count;
            const float phi = std::acos(y), theta = 2.3999632f * fi;
            const float ridge = std::sin(phi * 3.5f + std::cos(theta * 2)) * std::cos(theta * 3 - phi * 2);
            if (ridge < -0.22f && i % 5 != 0) continue;
            const float shell = i % 9 == 0 ? 0.42f : i % 4 == 0 ? 0.78f : 0.97f;
            const float start = 0.07f + 0.3f * (shell - 0.42f) / 0.55f + 0.24f * hash01(fi);
            const float angle = theta + ridge * 0.18f, sp = std::sin(phi);
            result.push_back({sp * std::cos(angle), y, sp * std::sin(angle), shell + ridge * 0.04f, start,
                              phi * 2.8f + std::sin(theta), 0.45f + ridge * 0.4f, i % 17 == 0 ? 1.8f : i % 5 == 0 ? 1.25f : 0.9f, i});
        }
        return result;
    }();
    return cloud;
}
}

std::vector<Renderer::MindStar> Renderer::drawCompanionSphere(const companion_ui::Layout& layout, const companion_ui::Chat& chat,
                                                              float alpha, float build, int selected_idx) {
    using MindLayout = companion_ui::Layout;
    using Kind = CompanionView::MindNode::Kind;
    const auto* view = context_->companion;
    const auto tint = companion_ui::tint(view->look);
    const auto stage = [&](float from, float to) { return span(build, from, to); };
    // Her hologram's palette: a deep shade of her colour -> her colour -> a luminous pastel white at high heat.
    const auto holo = [&](float a, float heat = 0.5f) {
        const float h = clamp01(heat);
        float r = 0, g = 0, b = 0;
        if (h < 0.55f) {
            const float t = h / 0.55f;
            r = tint.r * (0.28f + 0.72f * t);
            g = tint.g * (0.24f + 0.76f * t);
            b = tint.b * (0.32f + 0.68f * t);
        } else {
            const float t = (h - 0.55f) / 0.45f;
            r = tint.r + (1.0f - tint.r) * (t * 0.88f);
            g = tint.g + (0.98f - tint.g) * (t * 0.85f);
            b = tint.b + (1.0f - tint.b) * (t * 0.88f);
        }
        return D2D1::ColorF(clamp01(r), clamp01(g), clamp01(b), a * alpha);
    };
    const auto radial = [&](D2D1_POINT_2F center, float r, std::initializer_list<D2D1_GRADIENT_STOP> stops) {
        ComPtr<ID2D1RadialGradientBrush> fill;
        auto* collection = gradientStops(stops.begin(), static_cast<UINT32>(stops.size()));
        if (r <= 0.5f || !collection || FAILED(target_->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(center, {}, r, r), collection, fill.GetAddressOf()))) return;
        target_->FillEllipse(D2D1::Ellipse(center, r, r), fill.Get());
    };
    const D2D1_COLOR_F clear = D2D1::ColorF(0, 0, 0, 0);
    const auto sphere_rect = box(layout.mindSphere());
    const auto panel_rect = box(layout.mindPanel());
    const float cx = (sphere_rect.left + sphere_rect.right) * 0.5f;
    const float cy = (sphere_rect.top + sphere_rect.bottom) * 0.5f;
    const float grow = easeOut(stage(0.0f, 0.5f));
    // The wheel's zoom (100–200%): the sphere grows about its centre and what is on it grows a little too.
    const float zoom = std::clamp(chat.mind_zoom_spring.value, 1.0f, MindLayout::mind_zoom_max);
    const float magnify = std::sqrt(zoom);
    const float radius = layout.mindRadius(zoom) * (0.94f + 0.06f * alpha) * (0.8f + 0.2f * grow);
    const bool zoomed = zoom > 1.002f;
    // Two masks fade the enlarged sphere before it reaches the cards or the controls.
    int faded_layers = 0;
    if (zoomed) {
        const auto fade = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, std::initializer_list<D2D1_GRADIENT_STOP> stops) {
            ComPtr<ID2D1LinearGradientBrush> mask;
            auto* collection = gradientStops(stops.begin(), static_cast<UINT32>(stops.size()));
            if (!collection || FAILED(target_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(from, to), collection, mask.GetAddressOf()))) return;
            const auto bounds = D2D1::RectF(0, MindLayout::mind_top - 14, panel_rect.left - 14, viewport_.height - 56);
            target_->PushLayer(D2D1::LayerParameters(bounds, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1.0f, mask.Get()), nullptr);
            ++faded_layers;
        };
        const D2D1_COLOR_F on = D2D1::ColorF(0, 0, 0, 1), off = D2D1::ColorF(0, 0, 0, 0);
        fade(D2D1::Point2F(panel_rect.left - 110, 0), D2D1::Point2F(panel_rect.left - 14, 0), {{0.0f, on}, {1.0f, off}});
        const float top = MindLayout::mind_top - 14, bottom = viewport_.height - 56, h = bottom - top;
        fade(D2D1::Point2F(0, top), D2D1::Point2F(0, bottom), {{0.0f, off}, {std::clamp(64.0f / h, 0.0f, 0.4f), on},
                                                                {std::clamp(1 - 96.0f / h, 0.6f, 1.0f), on}, {1.0f, off}});
    }

    // Eclipsed dark hemisphere behind the hologram, in her colour, swelling in with the build.
    radial(D2D1::Point2F(cx - radius * 0.06f, cy - radius * 0.05f), radius * 1.2f,
           {{0.0f, holo(0.22f * grow, 0.35f)}, {0.68f, holo(0.11f * grow, 0.15f)}, {0.93f, holo(0.036f * grow, 0.55f)}, {1.0f, clear}});

    const float yaw = chat.mind_yaw_spring.value;
    const float pitch = chat.mind_pitch_spring.value;
    const float cyaw = std::cos(yaw), syaw = std::sin(yaw);
    const float cpitch = std::cos(pitch), spitch = std::sin(pitch);
    const auto project = [&](float x, float y, float z, float& sx, float& sy, float& rz, float& scale) {
        const float rx = x * cyaw - z * syaw;
        const float rz0 = x * syaw + z * cyaw;
        const float ry = y * cpitch - rz0 * spitch;
        rz = y * spitch + rz0 * cpitch;
        const float perspective = 2.4f / (2.4f + rz * 0.65f);
        sx = cx + rx * radius * perspective;
        sy = cy - ry * radius * perspective;
        scale = perspective * magnify; // Sizes of what is drawn there.
    };

    // Additive light from here on: the particle cloud, ribbons, combs, threads and stars.
    ComPtr<ID2D1DeviceContext> context;
    target_.As(&context);
    if (context) context->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_ADD);

    // 0. Rim light: a soft halo just outside her sphere's edge.
    radial(D2D1::Point2F(cx, cy), radius * 1.34f,
           {{0.0f, clear}, {0.64f, clear}, {0.73f, holo(0.085f * grow, 0.62f)}, {0.8f, holo(0.05f * grow, 0.5f)}, {1.0f, clear}});

    // A precise, fine limb against the diffuse halo.
    const auto center = D2D1::Point2F(cx, cy);
    brush(holo(0.24f * grow, 0.7f));
    target_->DrawEllipse(D2D1::Ellipse(center, radius, radius), solid_.Get(), 1);
    brush(holo(0.09f * grow, 0.75f));
    target_->DrawEllipse(D2D1::Ellipse(center, radius * 1.035f, radius * 1.035f), solid_.Get(), 1);

    // 1. The core: it ignites with a flash first, then breathes.
    {
        const float ignite = stage(0.0f, 0.3f);
        const float flash = std::sin(3.14159265f * stage(0.02f, 0.42f));
        const float breathe = 1.0f + 0.05f * std::sin(elapsed_ * 2.2f);
        const float core_r = radius * 0.86f * breathe * (0.16f + 0.84f * easeBack(ignite));
        radial(D2D1::Point2F(cx, cy), core_r,
               {{0.0f, holo(0.55f, 0.86f)}, {0.16f, holo(0.28f, 0.65f)}, {0.52f, holo(0.08f, 0.46f)}, {1.0f, clear}});
        if (flash > 0.01f)
            radial(D2D1::Point2F(cx, cy), radius * (0.3f + 0.55f * ignite),
                   {{0.0f, D2D1::ColorF(1, 1, 1, 0.75f * flash * alpha)}, {0.35f, holo(0.4f * flash, 0.9f)}, {1.0f, clear}});
        brush(D2D1::ColorF(1, 1, 1, 0.9f * alpha * std::min(1.0f, ignite * 3)));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius * 0.03f, radius * 0.03f), solid_.Get());
    }

    // 2. Plasma ribbons around the nucleus: each draws itself in, then swirls (soft bloom and a bright filament).
    for (int rib = 0; rib < 4; ++rib) {
        const float drawn = easeInOut(stage(0.06f + rib * 0.05f, 0.5f + rib * 0.05f));
        if (drawn <= 0.001f) continue;
        const float r_base = rib < 2 ? 0.22f + rib * 0.09f : 0.48f + (rib - 2) * 0.16f;
        const float tilt_a = rib * 1.12f + elapsed_ * (rib % 2 == 0 ? 0.22f : -0.17f);
        const float tilt_b = rib * 0.74f - 0.4f;
        const float ca = std::cos(tilt_a), sa = std::sin(tilt_a);
        const float cb = std::cos(tilt_b), sb = std::sin(tilt_b);
        const bool inner = rib < 2;
        constexpr int steps = 72;
        D2D1_POINT_2F prev{};
        bool has_prev = false;
        float head_depth = 0;
        for (int s = 0; s <= steps; ++s) {
            const float t = static_cast<float>(s) / steps;
            if (t > drawn) break;
            if (std::sin(t * 6.2831853f * 2.0f + rib * 1.7f) < -0.35f) { has_prev = false; continue; }
            const float ang = t * 6.2831853f;
            const float wobble = 1.0f + 0.045f * std::sin(ang * 3.0f + elapsed_ * 1.2f);
            const float x0 = r_base * wobble * std::cos(ang);
            const float z0 = r_base * wobble * std::sin(ang);
            const float y0 = 0.08f * r_base * std::sin(ang * 2.0f);
            const float y1 = y0 * ca - z0 * sa, z1 = y0 * sa + z0 * ca;
            const float x2 = x0 * cb - y1 * sb, y2 = x0 * sb + y1 * cb;
            float sx = 0, sy = 0, rz = 0, sc = 1;
            project(x2, y2, z1, sx, sy, rz, sc);
            const D2D1_POINT_2F pt = D2D1::Point2F(sx, sy);
            const float depth = std::clamp(1.0f - (rz + 1.0f) * 0.38f, 0.15f, 1.0f);
            if (has_prev) {
                const float heat = inner ? 0.85f : 0.5f;
                brush(holo(0.05f * depth, heat * 0.7f));
                target_->DrawLine(prev, pt, solid_.Get(), (inner ? 10.0f : 7.0f) * sc);
                brush(holo(0.28f * depth, heat));
                target_->DrawLine(prev, pt, solid_.Get(), (inner ? 1.9f : 1.3f) * sc);
            }
            prev = pt;
            has_prev = true;
            head_depth = depth;
        }
        if (drawn < 1 && has_prev) { // The pen's bright head while it draws.
            radial(prev, 10.0f, {{0.0f, holo(0.8f * head_depth, 0.97f)}, {0.4f, holo(0.25f * head_depth, 0.8f)}, {1.0f, clear}});
        }
    }

    // 3. Telemetry comb sectors along the outer limb, ticking in one by one.
    for (int sec = 0; sec < 3; ++sec) {
        const float shown_ticks = easeOut(stage(0.3f + sec * 0.07f, 0.72f + sec * 0.07f)) * 28.0f;
        if (shown_ticks <= 0.01f) continue;
        const float tilt_x = 0.55f + sec * 1.05f;
        const float tilt_z = -0.35f + sec * 0.82f;
        const float ctx = std::cos(tilt_x), stx = std::sin(tilt_x);
        const float ctz = std::cos(tilt_z), stz = std::sin(tilt_z);
        const float start_a = sec * 2.1f + elapsed_ * (sec % 2 == 0 ? 0.05f : -0.04f);
        D2D1_POINT_2F prev_outer{};
        bool has_outer = false;
        for (int t = 0; t <= 28 && static_cast<float>(t) <= shown_ticks; ++t) {
            const float a = start_a + static_cast<float>(t) * 0.052f;
            const float r_in = 0.96f;
            const float tick_h = (t % 4 == 0 ? 0.095f : t % 2 == 0 ? 0.06f : 0.035f);
            const float r_out = r_in + tick_h;
            const float ca = std::cos(a), sa = std::sin(a);
            const auto rot3d = [&](float r, float& ox, float& oy, float& oz) {
                const float x0 = r * ca, z0 = r * sa;
                const float y1 = -z0 * stx, z1 = z0 * ctx;
                ox = x0 * ctz - y1 * stz;
                oy = x0 * stz + y1 * ctz;
                oz = z1;
            };
            float ix = 0, iy = 0, iz = 0, ox = 0, oy = 0, oz = 0;
            rot3d(r_in, ix, iy, iz);
            rot3d(r_out, ox, oy, oz);
            float six = 0, siy = 0, irz = 0, isc = 1;
            float sox = 0, soy = 0, orz = 0, osc = 1;
            project(ix, iy, iz, six, siy, irz, isc);
            project(ox, oy, oz, sox, soy, orz, osc);
            const float depth = std::clamp(1.05f - (orz + 1.0f) * 0.42f, 0.12f, 1.0f);
            brush(holo((t % 4 == 0 ? 0.4f : 0.22f) * depth, 0.6f));
            target_->DrawLine(D2D1::Point2F(six, siy), D2D1::Point2F(sox, soy), solid_.Get(), t % 4 == 0 ? 1.6f : 1.0f);
            if (t % 4 == 0) {
                const D2D1_POINT_2F cur_outer = D2D1::Point2F(sox, soy);
                if (has_outer) {
                    brush(holo(0.26f * depth, 0.48f));
                    target_->DrawLine(prev_outer, cur_outer, solid_.Get(), 1.1f);
                }
                prev_outer = cur_outer;
                has_outer = true;
            }
        }
    }

    // 4. Pinpoints drift along the shell, dimmer than the memories the player can select.
    {
        for (const auto& e : embers()) {
            const float out = build >= 1 ? 1 : easeOut(span(build, e.start, e.start + 0.3f));
            if (out <= 0.001f) continue;
            const float shell = (e.shell + 0.018f * std::sin(e.index * 0.19f + elapsed_ * 0.85f)) * (0.22f + 0.78f * out);
            float sx, sy, rz, sc;
            project(shell * e.x, shell * e.y, shell * e.z, sx, sy, rz, sc);
            if (zoomed && (sx < -4 || sx > panel_rect.left || sy < MindLayout::mind_top - 18 || sy > viewport_.height - 50)) continue;
            const float depth = std::clamp(0.64f - rz * 0.44f, 0.1f, 1.0f);
            const float shimmer = 0.5f + 0.5f * std::sin(elapsed_ * (1.4f + (e.index % 7) * 0.28f) + e.index * 0.91f);
            const float wave = std::max(0.0f, std::cos(e.wave - elapsed_ * 1.5f));
            const float flare = wave * wave * wave;
            const float size = e.size * sc * (0.85f + 0.28f * shimmer + 0.25f * flare);
            const float opacity = (0.2f + 0.17f * shimmer + 0.2f * flare) * depth * out;
            brush(holo(opacity, e.heat + flare * 0.35f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), size, size), solid_.Get());
        }
        // Sparks shooting out beyond the surface and fading into space, once the sphere stands.
        const float sparks = stage(0.72f, 1.0f);
        for (int j = 0; j < 28 && sparks > 0.001f; ++j) {
            const float fj = static_cast<float>(j);
            const float period = 2.8f + (j % 5) * 0.45f;
            const float phase = std::fmod(elapsed_ + fj * 0.67f, period) / period;
            if (phase > 0.65f) continue; // Rest between ejections.
            const float progress = phase / 0.65f;
            const float fade = std::sin(progress * 3.14159265f) * sparks;
            const float phi = std::acos(1.0f - 2.0f * ((j * 17 % 28) + 0.5f) / 28.0f);
            const float theta = 2.3999632f * fj * 3.0f + std::floor((elapsed_ + fj * 0.67f) / period) * 1.7f;
            const float r_head = 0.96f + progress * (0.28f + (j % 3) * 0.09f);
            const float r_tail = std::max(0.94f, r_head - 0.11f * (1.0f - progress * 0.5f));
            const float sp = std::sin(phi), cp = std::cos(phi);
            const float ux = sp * std::cos(theta), uy = cp, uz = sp * std::sin(theta);
            float hx = 0, hy = 0, hrz = 0, hsc = 1;
            float tx_pt = 0, ty_pt = 0, trz = 0, tsc = 1;
            project(ux * r_head, uy * r_head, uz * r_head, hx, hy, hrz, hsc);
            project(ux * r_tail, uy * r_tail, uz * r_tail, tx_pt, ty_pt, trz, tsc);
            const float depth = std::clamp(1.05f - (hrz + 1.0f) * 0.4f, 0.15f, 1.0f);
            brush(holo(0.34f * fade * depth, 0.78f));
            target_->DrawLine(D2D1::Point2F(tx_pt, ty_pt), D2D1::Point2F(hx, hy), solid_.Get(), 1.4f * hsc);
            brush(holo(0.22f * fade * depth, 0.85f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(hx, hy), 4.6f * hsc, 4.6f * hsc), solid_.Get());
            brush(holo(0.9f * fade * depth, 0.98f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(hx, hy), 1.6f * hsc, 1.6f * hsc), solid_.Get());
        }
    }

    // 5. Her memories as stars: each pops in shell by shell (the core first), a thread reaching it
    // from its parent just before.
    const auto& nodes = view->mind_nodes;
    std::vector<MindStar> projected(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i) {
        auto& p = projected[i];
        p.index = i;
        project(nodes[i].x, nodes[i].y, nodes[i].z, p.sx, p.sy, p.rz, p.scale);
        const float reach = std::sqrt(nodes[i].x * nodes[i].x + nodes[i].y * nodes[i].y + nodes[i].z * nodes[i].z);
        p.start = nodes[i].kind == Kind::core ? 0.04f : 0.3f + 0.34f * clamp01(reach) + 0.1f * fract(static_cast<float>(i) * 0.6180339f);
        p.appear = span(build, p.start, p.start + 0.22f);
    }
    // One multi-figure path per style, regardless of the number of memories.
    enum Thread { muted, distant, near_side, excited, selected, thread_count };
    struct Batch {
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
    };
    std::array<Batch, thread_count> batches{};
    const D2D1_GRADIENT_STOP pulse_stops[]{{0, holo(1, 0.98f)}, {0.4f, holo(0.36f, 0.85f)}, {1, clear}};
    ComPtr<ID2D1RadialGradientBrush> pulse;
    if (auto* stops = gradientStops(pulse_stops, 3))
        target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({}, {}, 1, 1), stops, pulse.GetAddressOf());
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].kind == Kind::core) continue;
        const size_t p = static_cast<size_t>(std::clamp(nodes[i].parent, 0, static_cast<int>(nodes.size()) - 1));
        if (p == i) continue;
        const auto& a = projected[p];
        const auto& b = projected[i];
        const float reach = easeInOut(span(build, b.start - 0.08f, b.start + 0.14f));
        if (reach <= 0.001f) continue;
        const bool matches = nodes[i].matches_filter && (nodes[p].matches_filter || nodes[p].kind == Kind::core);
        const bool focus = static_cast<int>(i) == selected_idx || static_cast<int>(i) == chat.mind_hover;
        const Thread style = !matches ? muted : focus ? selected : nodes[i].excited ? excited : b.rz > 0 ? distant : near_side;
        const bool active = style == selected || style == excited;
        const float depth = std::clamp(1.0f - (b.rz + 1.0f) * 0.36f, 0.18f, 1.0f);
        const float mx = (a.sx + b.sx) * 0.5f + (b.sy - cy) * 0.12f;
        const float my = (a.sy + b.sy) * 0.5f - (b.sx - cx) * 0.12f;
        // Only the part of the curve drawn so far (the quadratic split at `reach`).
        const float u = 1.0f - reach;
        const auto q1 = D2D1::Point2F(a.sx + (mx - a.sx) * reach, a.sy + (my - a.sy) * reach);
        const auto q2 = D2D1::Point2F(u * u * a.sx + 2.0f * u * reach * mx + reach * reach * b.sx, u * u * a.sy + 2.0f * u * reach * my + reach * reach * b.sy);
        auto& batch = batches[style];
        if (!batch.path && SUCCEEDED(factory_->CreatePathGeometry(batch.path.GetAddressOf())))
            batch.path->Open(batch.sink.GetAddressOf());
        if (batch.sink) {
            batch.sink->BeginFigure(D2D1::Point2F(a.sx, a.sy), D2D1_FIGURE_BEGIN_HOLLOW);
            batch.sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(q1, q2));
            batch.sink->EndFigure(D2D1_FIGURE_END_OPEN);
        }
        if (!pulse || !matches) continue;
        // A shared brush follows the growing tips, then just the active threads.
        if (reach >= 1 && !active) continue;
        auto at = q2;
        if (reach >= 1) {
            const float t = fract(elapsed_ * 0.65f + static_cast<float>(i) * 0.19f), w = 1 - t;
            at = D2D1::Point2F(w * w * a.sx + 2 * w * t * mx + t * t * b.sx, w * w * a.sy + 2 * w * t * my + t * t * b.sy);
        }
        const float r = focus ? 10.0f : 7.0f;
        pulse->SetCenter(at);
        pulse->SetRadiusX(r);
        pulse->SetRadiusY(r);
        pulse->SetOpacity(focus ? 1.0f : depth);
        target_->FillEllipse(D2D1::Ellipse(at, r, r), pulse.Get());
    }
    const auto threads = [&](Thread group, D2D1_COLOR_F color, float width) {
        auto& batch = batches[group];
        if (!batch.sink || FAILED(batch.sink->Close())) return;
        if (group == selected || group == excited) {
            brush(holo(group == selected ? 0.14f : 0.065f, 0.74f));
            target_->DrawGeometry(batch.path.Get(), solid_.Get(), width * 4, companion_stroke_.Get());
        }
        brush(color);
        target_->DrawGeometry(batch.path.Get(), solid_.Get(), width, companion_stroke_.Get());
    };
    threads(muted, gray(0.55f, 0.08f * alpha), 1);
    threads(distant, holo(0.17f, 0.55f), 1);
    threads(near_side, holo(0.32f, 0.7f), 1.2f);
    threads(excited, holo(0.52f, 0.78f), 1.5f);
    threads(selected, holo(0.97f, 0.98f), 2.2f);

    // 6. The stars, back to front: a wide soft glow (a radial gradient per heat), a body and a
    // white core; a masked thought is a veiled ring; the selection pulses with a ring and brackets.
    {
        const auto glow_brush = [&](float heat) {
            ComPtr<ID2D1RadialGradientBrush> fill;
            const D2D1_GRADIENT_STOP stops[4]{{0.0f, holo(1.0f, heat)}, {0.2f, holo(0.5f, heat * 0.92f)}, {0.55f, holo(0.13f, heat * 0.78f)}, {1.0f, clear}};
            if (auto* collection = gradientStops(stops, 4))
                target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({}, {}, 1, 1), collection, fill.GetAddressOf());
            return fill;
        };
        const std::array<ComPtr<ID2D1RadialGradientBrush>, 3> glows{glow_brush(0.66f), glow_brush(0.84f), glow_brush(0.97f)};
        auto sorted = projected;
        std::sort(sorted.begin(), sorted.end(), [](const MindStar& a, const MindStar& b) { return a.rz > b.rz; });
        for (const auto& item : sorted) {
            if (item.appear <= 0.001f) continue;
            const auto& node = nodes[item.index];
            const bool is_selected = static_cast<int>(item.index) == selected_idx;
            const bool is_hovered = static_cast<int>(item.index) == chat.mind_hover;
            const bool is_excited = node.excited;
            const bool is_core = node.kind == Kind::core;
            const float depth = std::clamp(1.06f - (item.rz + 1.0f) * 0.38f, 0.22f, 1.0f);
            const float pop = easeBack(item.appear), fade = std::min(1.0f, item.appear * 1.8f);
            const float node_pulse = 0.65f + 0.35f * std::sin(elapsed_ * 2.4f + static_cast<float>(item.index) * 1.13f);
            const float r = (is_core ? 6.5f : 3.3f * node.weight) * item.scale * pop *
                            (is_selected ? 1.35f : is_hovered || is_excited ? 1.22f : (0.92f + 0.18f * node_pulse));
            const int heat_level = is_core || is_selected || is_excited ? 2 : node.kind == Kind::note || node.kind == Kind::reflection || node.kind == Kind::thought ? 1 : 0;
            const float heat = heat_level == 2 ? 0.96f : heat_level == 1 ? 0.84f : 0.64f;
            const D2D1_POINT_2F at = D2D1::Point2F(item.sx, item.sy);
            if (!node.matches_filter) {
                brush(gray(0.58f, 0.26f * depth * fade * alpha));
                target_->FillEllipse(D2D1::Ellipse(at, r * 0.8f, r * 0.8f), solid_.Get());
                if (is_selected || is_hovered) target_->DrawEllipse(D2D1::Ellipse(at, r * 2, r * 2), solid_.Get(), 1);
                continue;
            }
            if (const auto& glow = glows[static_cast<size_t>(heat_level)]) {
                const float glow_r = r * (is_selected || is_excited ? 9.0f : is_core ? 8.0f : 6.5f) * (0.85f + 0.3f * node_pulse);
                glow->SetCenter(at);
                glow->SetRadiusX(glow_r);
                glow->SetRadiusY(glow_r);
                glow->SetOpacity(std::min(1.0f, (is_selected || is_excited ? 0.8f : 0.3f + 0.25f * node_pulse) * depth * fade));
                target_->FillEllipse(D2D1::Ellipse(at, glow_r, glow_r), glow.Get());
            }
            if (node.masked) {
                // Veiled: a ring and a dim heart instead of a bright core.
                brush(holo(0.85f * depth * fade, heat));
                target_->DrawEllipse(D2D1::Ellipse(at, r * 1.3f, r * 1.3f), solid_.Get(), 1.4f);
                brush(holo(0.5f * depth * fade, heat));
                target_->FillEllipse(D2D1::Ellipse(at, r * 0.42f, r * 0.42f), solid_.Get());
            } else {
                brush(holo((is_selected || is_excited ? 0.6f : 0.36f * node_pulse) * depth * fade, heat));
                target_->FillEllipse(D2D1::Ellipse(at, r * 1.6f, r * 1.6f), solid_.Get());
                brush(D2D1::ColorF(1.0f, 0.98f, 1.0f, (is_selected || is_excited ? 1.0f : (0.68f + 0.3f * node_pulse) * depth) * fade * alpha));
                target_->FillEllipse(D2D1::Ellipse(at, r * 0.72f, r * 0.72f), solid_.Get());
            }
            if (is_selected) { // A ring keeps rippling out of the chosen one.
                const float ripple = fract(elapsed_ * 0.6f);
                brush(holo(0.6f * (1 - ripple) * (1 - ripple) * fade, 0.95f));
                target_->DrawEllipse(D2D1::Ellipse(at, r * (2.2f + 5.0f * ripple), r * (2.2f + 5.0f * ripple)), solid_.Get(), 1.4f);
            }
            if (is_selected || is_hovered) {
                const float box_r = r * 2.5f + 4.0f;
                const float tick = 5.0f;
                brush(is_selected ? holo(0.95f * fade, 0.92f) : gray(1.0f, 0.65f * alpha * fade));
                for (const float dx : {-1.0f, 1.0f}) {
                    for (const float dy : {-1.0f, 1.0f}) {
                        const float px = item.sx + dx * box_r, py = item.sy + dy * box_r;
                        target_->DrawLine(D2D1::Point2F(px, py), D2D1::Point2F(px - dx * tick, py), solid_.Get(), 1.3f);
                        target_->DrawLine(D2D1::Point2F(px, py), D2D1::Point2F(px, py - dy * tick), solid_.Get(), 1.3f);
                    }
                }
            }
        }
    }

    if (context) context->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    while (faded_layers-- > 0) target_->PopLayer();

    return projected;
}
