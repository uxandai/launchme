// The pressed disc of Big Box and Coverflow: a metal rim, the printed surface,
// a sweep of rainbow light, the clear hub. Cartridges and diskettes: medium_renderer.cpp.
#include "renderer.hpp"
#include <cmath>
#include <functional>
#include <initializer_list>
#include <vector>

namespace {
using palette::gray;
// A ring (outer minus inner circle): the disc's body and its printed surface.
Microsoft::WRL::ComPtr<ID2D1PathGeometry> ring(ID2D1Factory* factory, float cx, float cy, float outer, float inner) {
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(path.GetAddressOf())) || FAILED(path->Open(sink.GetAddressOf()))) return {};
    sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
    for (const float r : {outer, inner}) {
        if (r <= 0) continue;
        sink->BeginFigure({cx + r, cy}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddArc(D2D1::ArcSegment({cx - r, cy}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment({cx + r, cy}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    return SUCCEEDED(sink->Close()) ? path : Microsoft::WRL::ComPtr<ID2D1PathGeometry>{};
}
}

void Renderer::createMediaMaterials() {
    const auto gradient = [&](Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush>& brush, std::initializer_list<D2D1_GRADIENT_STOP> stops) {
        if (brush) return;
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> colors;
        if (SUCCEEDED(createStops(stops.begin(), static_cast<UINT32>(stops.size()), colors.GetAddressOf())))
            target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(1, 1)), colors.Get(), brush.GetAddressOf());
    };
    gradient(media_edge_, {{0, gray(1, 0.22f)}, {0.45f, gray(1, 0.055f)}, {0.55f, gray(0, 0.25f)}, {1, gray(0, 0.48f)}});
    // The disc's pressed metal: a cool silver with darker bands, turned with the disc.
    gradient(disc_metal_, {{0, D2D1::ColorF(0.86f, 0.89f, 0.93f)}, {0.18f, D2D1::ColorF(0.46f, 0.49f, 0.58f)}, {0.40f, D2D1::ColorF(0.91f, 0.94f, 0.95f)},
                           {0.60f, D2D1::ColorF(0.69f, 0.76f, 0.82f)}, {0.80f, D2D1::ColorF(0.45f, 0.49f, 0.58f)}, {1, D2D1::ColorF(0.88f, 0.90f, 0.93f)}});
    if (!disc_wedge_) {
        // One slice of the unit circle (6°, from the centre): the rainbow sweep is drawn slice by slice.
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory_->CreatePathGeometry(disc_wedge_.GetAddressOf())) && SUCCEEDED(disc_wedge_->Open(sink.GetAddressOf()))) {
            constexpr float slice = 6.2f * 3.14159265f / 180; // A hair wider than 6°: no seams between slices.
            sink->BeginFigure({0, 0}, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine({1, 0});
            sink->AddArc(D2D1::ArcSegment({std::cos(slice), std::sin(slice)}, {1, 1}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) disc_wedge_.Reset();
        } else disc_wedge_.Reset();
    }
}

// A pressed disc, label side up, as a DVD is built: the clear centre with its hole (15 of 120 mm) and
// stacking ring, the mirror band of the data layer around it, the printed label from 0.34 to 0.975 of
// its radius (the poster, or a scan of the real disc instead), the clear outer edge. The print turns
// (`spin`, degrees); the light does not: a bow-tie sheen on the lacquer, the lamp's falloff towards the
// foot, and a narrow rainbow only where the mirror shows.
void Renderer::drawGameDisc(float cx, float cy, float radius, float alpha, float spin, Cover* art, Cover* scan, bool frozen, const std::wstring& name) {
    const OwnColours own(*this);
    if (radius < 2 || alpha < 0.003f) return;
    createMediaMaterials();
    const float scanned = scan ? reveal(*scan) : 0;
    const float hole = radius * 0.125f, clamp = radius * 0.275f, mirror = radius * 0.335f, edge = radius * 0.975f;
    D2D1_MATRIX_3X2_F base; target_->GetTransform(&base);
    const auto bounds = D2D1::RectF(cx - radius, cy - radius, cx + radius, cy + radius);
    // Its shadow: soft, a little below (the lamp is above).
    for (int layer = 3; layer >= 1; --layer) {
        const float spread = radius * 0.025f * layer;
        brush(gray(0, 0.11f * alpha));
        target_->FillEllipse(D2D1::Ellipse({cx + radius * 0.015f, cy + radius * 0.045f}, radius + spread, radius + spread), solid_.Get());
    }
    const auto body = ring(factory_.Get(), cx, cy, radius, hole);
    const auto label = ring(factory_.Get(), cx, cy, edge, mirror);
    const auto band = ring(factory_.Get(), cx, cy, mirror, clamp);
    const auto centre = ring(factory_.Get(), cx, cy, clamp, hole);
    if (!body || !label || !band || !centre) return;
    // The clear polycarbonate: the outer edge and the centre, the floor faintly through them.
    brush(D2D1::ColorF(0.70f, 0.73f, 0.77f, 0.42f * alpha)); target_->FillGeometry(body.Get(), solid_.Get());
    brush(D2D1::ColorF(0.86f, 0.88f, 0.91f, 0.30f * alpha)); target_->FillGeometry(centre.Get(), solid_.Get());
    // The mirror band: the data layer's silver, lit from above.
    if (disc_metal_) {
        disc_metal_->SetStartPoint({cx - radius * 0.4f, cy - radius * 0.4f}); disc_metal_->SetEndPoint({cx + radius * 0.4f, cy + radius * 0.4f});
        disc_metal_->SetOpacity(alpha); target_->FillGeometry(band.Get(), disc_metal_.Get());
    } else { brush(gray(0.78f, alpha)); target_->FillGeometry(band.Get(), solid_.Get()); }
    // The print, turning with the disc.
    target_->SetTransform(D2D1::Matrix3x2F::Rotation(spin, {cx, cy}) * base);
    if (scan && scanned > 0.001f) fillImage(*scan, bounds, 0, alpha * scanned, frozen, body.Get(), true);
    if (scanned < 0.999f) {
        target_->PushLayer(D2D1::LayerParameters(bounds, label.Get()), nullptr);
        brush(gray(0.94f, alpha * (1 - scanned))); target_->FillRectangle(bounds, solid_.Get()); // The white base coat.
        if (art) fillImage(*art, bounds, 0, alpha * (1 - scanned) * reveal(*art), frozen);
        else {
            brush(D2D1::ColorF(0.16f, 0.22f, 0.34f, alpha * (1 - scanned))); target_->FillRectangle(bounds, solid_.Get());
            textLine(name, cx - radius * 0.7f, cy - radius * 0.62f, radius * 1.4f, menu_font_.Get(), gray(0.92f, alpha * (1 - scanned)), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        target_->PopLayer();
    }
    target_->SetTransform(base);
    // The light, still while the disc turns under it.
    if (disc_wedge_) {
        constexpr int slices = 60;
        constexpr float pi = 3.14159265f;
        const float lamp = -0.62f; // The sheen's axis: from the upper left to the lower right.
        const auto wedge = [&](ID2D1Geometry* clip, float reach, const std::function<D2D1_COLOR_F(float)>& colour) {
            target_->PushLayer(D2D1::LayerParameters(bounds, clip), nullptr);
            for (int i = 0; i < slices; ++i) {
                const float a = (i + 0.5f) * 2 * pi / slices;
                auto ink = colour(a);
                if (ink.a < 0.004f) continue;
                ink.a *= alpha;
                target_->SetTransform(D2D1::Matrix3x2F::Scale(reach, reach) * D2D1::Matrix3x2F::Rotation(i * 6.0f) * D2D1::Matrix3x2F::Translation(cx, cy) * base);
                brush(ink); target_->FillGeometry(disc_wedge_.Get(), solid_.Get());
            }
            target_->SetTransform(base);
            target_->PopLayer();
        };
        // The lacquer's sheen: two opposite lobes along the lamp's axis.
        wedge(label.Get(), edge, [&](float a) {
            const float c = std::abs(std::cos(a - lamp));
            return gray(1, 0.20f * std::pow(c, 14.0f) + 0.035f * c * c);
        });
        // The mirror band and the clear edge split the light into colours across the same axis.
        const auto rainbow = [&](float a, float strength) {
            const float across = a - lamp + pi * 0.5f;
            const float c = std::pow(std::abs(std::cos(a - lamp)), 3.0f);
            const float hue = std::fmod(std::abs(across) * 3 / pi * 2 + 6, 6.0f);
            const auto channel = [&](float offset) { return std::clamp(std::abs(std::fmod(hue + offset, 6.0f) - 3) - 1, 0.0f, 1.0f); };
            return D2D1::ColorF(channel(0), channel(4), channel(2), strength * c);
        };
        wedge(band.Get(), mirror, [&](float a) { return rainbow(a, 0.38f); });
        if (const auto rim = ring(factory_.Get(), cx, cy, radius, edge)) wedge(rim.Get(), radius, [&](float a) { return rainbow(a, 0.30f); });
    }
    // The lamp above: the disc's lower half a little in shade.
    if (media_edge_) {
        media_edge_->SetStartPoint({cx, cy - radius}); media_edge_->SetEndPoint({cx, cy + radius});
        media_edge_->SetOpacity(0.35f * alpha); target_->FillGeometry(body.Get(), media_edge_.Get());
    }
    // The moulded centre: the stacking ring, the label's inner edge, the hole's lip.
    brush(gray(1, 0.35f * alpha)); target_->DrawEllipse(D2D1::Ellipse({cx, cy - 0.5f}, radius * 0.215f, radius * 0.215f), solid_.Get(), std::max(0.8f, radius * 0.012f));
    brush(gray(0, 0.20f * alpha)); target_->DrawEllipse(D2D1::Ellipse({cx, cy + 0.5f}, radius * 0.215f, radius * 0.215f), solid_.Get(), std::max(0.8f, radius * 0.008f));
    brush(gray(0, 0.25f * alpha)); target_->DrawEllipse(D2D1::Ellipse({cx, cy}, mirror, mirror), solid_.Get(), 0.8f);
    brush(gray(1, 0.18f * alpha)); target_->DrawEllipse(D2D1::Ellipse({cx, cy}, clamp, clamp), solid_.Get(), 0.8f);
    brush(gray(1, 0.55f * alpha)); target_->DrawEllipse(D2D1::Ellipse({cx, cy - 0.4f}, hole + 0.5f, hole + 0.5f), solid_.Get(), 1);
    brush(gray(0, 0.35f * alpha)); target_->DrawEllipse(D2D1::Ellipse({cx, cy + 0.6f}, hole + 1.2f, hole + 1.2f), solid_.Get(), 0.8f);
    // The rim: a lit edge, darker below.
    brush(gray(1, 0.55f * alpha)); target_->DrawEllipse(D2D1::Ellipse({cx, cy - 0.4f}, radius - 0.6f, radius - 0.6f), solid_.Get(), 1.0f);
    brush(gray(0, 0.30f * alpha)); target_->DrawEllipse(D2D1::Ellipse({cx, cy}, edge, edge), solid_.Get(), 0.8f);
}
