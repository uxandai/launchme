// Controller pictures in two flat tones: ready icons (controller_icons.cpp), and shapes built here from
// Direct2D path geometry for the families without one. Coordinates are in the controller_art design
// canvas (440 x 300, centre line x = 220); see controller_art.hpp for the layers.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "brand_icons.hpp"
#include "controller_icons.hpp"

#include <d2d1helper.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
using namespace controller_art;
constexpr float cx = width * 0.5f;
constexpr float pi = std::numbers::pi_v<float>;

// One cubic segment of a right-half outline; x is relative to the centre line.
struct Seg { float x1, y1, x2, y2, x, y; };
constexpr Seg L(float x, float y) { return {x, y, x, y, x, y}; } // Straight segment.

class Builder {
public:
    explicit Builder(ID2D1Factory* factory) : factory_(factory) {
        for (int i = 0; i < layer_count && ok_; ++i) {
            ok_ = SUCCEEDED(factory->CreatePathGeometry(geometry_[i].GetAddressOf())) &&
                  SUCCEEDED(geometry_[i]->Open(sinks_[i].GetAddressOf()));
            if (ok_) sinks_[i]->SetFillMode(D2D1_FILL_MODE_WINDING);
        }
    }
    // Symmetric outline: `right` runs clockwise from (cx, top) down the right side
    // and ends on the centre line; the left half is its mirror image.
    void mirrored(Layer layer, float top, std::initializer_list<Seg> right) {
        auto* sink = sinks_[layer].Get();
        if (!sink) return;
        const std::vector<Seg> segments(right);
        sink->BeginFigure({cx, top}, D2D1_FIGURE_BEGIN_FILLED);
        for (const auto& s : segments) sink->AddBezier(D2D1::BezierSegment({cx + s.x1, s.y1}, {cx + s.x2, s.y2}, {cx + s.x, s.y}));
        for (size_t i = segments.size(); i-- > 0;) {
            const auto& s = segments[i];
            const float x = i ? segments[i - 1].x : 0, y = i ? segments[i - 1].y : top;
            sink->AddBezier(D2D1::BezierSegment({cx - s.x2, s.y2}, {cx - s.x1, s.y1}, {cx - x, y}));
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    void circle(Layer layer, float x, float y, float r) {
        auto* sink = sinks_[layer].Get();
        if (!sink) return;
        sink->BeginFigure({x + r, y}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddArc(D2D1::ArcSegment({x - r, y}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment({x + r, y}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    // Open arc, degrees clockwise from +x.
    void arc(Layer layer, float x, float y, float r, float from, float to) {
        auto* sink = sinks_[layer].Get();
        if (!sink) return;
        const auto at = [&](float degrees) {
            const float a = degrees * pi / 180;
            return D2D1::Point2F(x + r * std::cos(a), y + r * std::sin(a));
        };
        sink->BeginFigure(at(from), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(at(to), {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                      to - from > 180 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    void rect(Layer layer, float l, float t, float r, float b, float tl, float tr, float br, float bl) {
        auto* sink = sinks_[layer].Get();
        if (!sink) return;
        const auto corner = [&](D2D1_POINT_2F to, float radius) {
            if (radius > 0) sink->AddArc(D2D1::ArcSegment(to, {radius, radius}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            else sink->AddLine(to);
        };
        sink->BeginFigure({l + tl, t}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine({r - tr, t}); corner({r, t + tr}, tr);
        sink->AddLine({r, b - br}); corner({r - br, b}, br);
        sink->AddLine({l + bl, b}); corner({l, b - bl}, bl);
        sink->AddLine({l, t + tl}); corner({l + tl, t}, tl);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    void rect(Layer layer, float l, float t, float r, float b, float radius) { rect(layer, l, t, r, b, radius, radius, radius, radius); }
    // Stadium of `length` x `thickness`, turned by `degrees` (clockwise on screen).
    void pill(Layer layer, float x, float y, float length, float thickness, float degrees = 0) {
        auto* sink = sinks_[layer].Get();
        if (!sink) return;
        const float a = degrees * pi / 180, ux = std::cos(a), uy = std::sin(a), nx = -uy, ny = ux;
        const float r = thickness * 0.5f, half = std::max(0.0f, length * 0.5f - r);
        const auto p = [&](float along, float side) { return D2D1::Point2F(x + ux * along + nx * side, y + uy * along + ny * side); };
        sink->BeginFigure(p(-half, r), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(p(half, r));
        sink->AddArc(D2D1::ArcSegment(p(half, -r), {r, r}, 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddLine(p(-half, -r));
        sink->AddArc(D2D1::ArcSegment(p(-half, r), {r, r}, 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    void polygon(Layer layer, std::initializer_list<D2D1_POINT_2F> points, bool closed = true) {
        auto* sink = sinks_[layer].Get();
        if (!sink || points.size() < 2) return;
        auto it = points.begin();
        sink->BeginFigure(*it, closed ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        for (++it; it != points.end(); ++it) sink->AddLine(*it);
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    }
    void line(Layer layer, float x1, float y1, float x2, float y2) { polygon(layer, {{x1, y1}, {x2, y2}}, false); }
    void cross(Layer layer, float x, float y, float arm, float half) {
        polygon(layer, {{x - half, y - arm}, {x + half, y - arm}, {x + half, y - half}, {x + arm, y - half},
                        {x + arm, y + half}, {x + half, y + half}, {x + half, y + arm}, {x - half, y + arm},
                        {x - half, y + half}, {x - arm, y + half}, {x - arm, y - half}, {x - half, y - half}});
    }
    void star(Layer layer, float x, float y, float outer, float inner) {
        auto* sink = sinks_[layer].Get();
        if (!sink) return;
        for (int i = 0; i < 10; ++i) {
            const float a = -pi / 2 + i * pi / 5, r = i % 2 ? inner : outer;
            const D2D1_POINT_2F point{x + r * std::cos(a), y + r * std::sin(a)};
            if (!i) sink->BeginFigure(point, D2D1_FIGURE_BEGIN_FILLED); else sink->AddLine(point);
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    // Four separate direction keys pointing at the centre (PlayStation style).
    void arrows(Layer layer, float x, float y, float inner, float outer, float half) {
        for (int k = 0; k < 4; ++k) {
            const float a = k * pi / 2, ux = std::cos(a), uy = std::sin(a), nx = -uy, ny = ux;
            const auto p = [&](float along, float side) { return D2D1::Point2F(x + ux * along + nx * side, y + uy * along + ny * side); };
            polygon(layer, {p(outer, -half), p(outer, half), p(inner + half, half), p(inner, 0), p(inner + half, -half)});
        }
    }
    // Shared compound parts.
    void stick(float x, float y, float well_radius, float cap_radius) {
        if (well_radius > 0) circle(well, x, y, well_radius);
        circle(key_dark, x, y, cap_radius);
        circle(cap, x, y, cap_radius * 0.66f);
    }
    void diamond(Layer layer, float x, float y, float spacing, float r) {
        circle(layer, x, y - spacing, r); circle(layer, x + spacing, y, r);
        circle(layer, x, y + spacing, r); circle(layer, x - spacing, y, r);
    }
    // Triangle, circle, cross and square engraved on a light diamond.
    void playstation(float x, float y, float spacing, float t) {
        polygon(mark, {{x, y - spacing - t}, {x + t * 0.95f, y - spacing + t * 0.62f}, {x - t * 0.95f, y - spacing + t * 0.62f}});
        circle(mark, x + spacing, y, t * 0.82f);
        line(mark, x - t * 0.7f, y + spacing - t * 0.7f, x + t * 0.7f, y + spacing + t * 0.7f);
        line(mark, x + t * 0.7f, y + spacing - t * 0.7f, x - t * 0.7f, y + spacing + t * 0.7f);
        rect(mark, x - spacing - t * 0.72f, y - t * 0.72f, x - spacing + t * 0.72f, y + t * 0.72f, 0.6f);
    }
    // Round guide button with a crossed sphere, the generic reading of the Xbox mark.
    void guide(float x, float y, float r) {
        circle(key_light, x, y, r);
        circle(mark, x, y, r * 0.62f);
        const float d = r * 0.4f;
        line(mark, x - d, y - d, x + d, y + d); line(mark, x + d, y - d, x - d, y + d);
    }
    bool finish(std::array<ComPtr<ID2D1PathGeometry>, layer_count>& out) {
        for (auto& sink : sinks_) if (sink) { ok_ = SUCCEEDED(sink->Close()) && ok_; sink.Reset(); }
        if (!ok_) return false;
        // Face plates follow the shell edge exactly.
        ComPtr<ID2D1PathGeometry> clipped;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory_->CreatePathGeometry(clipped.GetAddressOf())) || FAILED(clipped->Open(sink.GetAddressOf())) ||
            FAILED(geometry_[inlay]->CombineWithGeometry(geometry_[body].Get(), D2D1_COMBINE_MODE_INTERSECT, nullptr, sink.Get())) ||
            FAILED(sink->Close())) return false;
        geometry_[inlay] = clipped;
        out = geometry_;
        return true;
    }

private:
    ID2D1Factory* factory_;
    bool ok_ = true;
    std::array<ComPtr<ID2D1PathGeometry>, layer_count> geometry_;
    std::array<ComPtr<ID2D1GeometrySink>, layer_count> sinks_;
};

// --- Families ---------------------------------------------------------------

void adaptive(Builder& a) {
    a.rect(body, cx - 212, 62, cx + 212, 238, 38);
    a.rect(plate, cx - 186, 70, cx + 186, 92, 10); // Jack edge.
    for (int i = 0; i < 19; ++i) a.circle(dot, cx - 162 + i * 18.0f, 81, 3.4f);
    for (float x : {cx + 72, cx + 158}) { a.circle(well, x, 166, 44); a.circle(key_dark, x, 166, 38); a.circle(cap, x, 166, 27); }
    a.circle(well, cx - 140, 166, 50); a.cross(key_dark, cx - 140, 166, 36, 13);
    a.guide(cx - 52, 126, 13);
    a.circle(key_light, cx - 52, 166, 7); a.circle(key_light, cx - 52, 200, 7); // View / Menu
}

void steamController(Builder& a) {
    a.mirrored(body, 40, {{40, 40, 80, 26, 116, 26}, {172, 26, 211, 58, 213, 110}, {215, 160, 213, 236, 197, 266},
                          {187, 288, 159, 292, 147, 270}, {137, 250, 120, 222, 92, 214}, {60, 206, 30, 212, 0, 212}});
    for (float s : {-1.0f, 1.0f}) { // Two large round trackpads.
        a.circle(well, cx + s * 104, 104, 56);
        a.circle(plate, cx + s * 104, 104, 49);
        a.circle(mark, cx + s * 104, 104, 31);
    }
    a.cross(mark, cx - 104, 104, 17, 5.5f);
    a.circle(dot, cx + 104, 104, 3);
    a.circle(key_light, cx, 110, 15); a.circle(mark, cx, 110, 8.5f);
    a.circle(key_light, cx - 34, 110, 6); a.polygon(mark, {{cx - 32, 107.5f}, {cx - 32, 112.5f}, {cx - 37, 110}});
    a.circle(key_light, cx + 34, 110, 6); a.polygon(mark, {{cx + 32, 107.5f}, {cx + 32, 112.5f}, {cx + 37, 110}});
    a.stick(cx - 44, 180, 23, 17);
    a.diamond(key_dark, cx + 44, 180, 16, 7.5f);
}

void steamController2(Builder& a) {
    // Triton: two sticks and two square trackpads below them, D-pad and ABXY above.
    a.mirrored(body, 22, {{50, 22, 100, 16, 140, 16}, {180, 16, 202, 44, 208, 86}, {214, 140, 216, 212, 208, 258},
                          {204, 284, 180, 294, 162, 280}, {148, 270, 132, 232, 108, 224}, {76, 216, 36, 222, 0, 222}});
    a.cross(key_dark, cx - 134, 70, 27, 10);
    a.diamond(key_dark, cx + 134, 70, 25, 12);
    a.stick(cx - 62, 106, 32, 24); a.stick(cx + 62, 106, 32, 24);
    for (float side : {-1.0f, 1.0f}) {
        const float x = cx + side * 86;
        a.rect(inlay, x - 52, 148, x + 52, 234, 17);
        a.rect(mark, x - 52, 148, x + 52, 234, 17);
        a.pill(key_dark, cx + side * 72, 36, 26, 12);
    }
    a.circle(key_dark, cx, 65, 14); a.circle(mark_light, cx, 65, 7);
    a.circle(glint, cx, 34, 2.5f);
    a.pill(key_dark, cx, 188, 33, 16);
    for (int i = -1; i <= 1; ++i) a.circle(mark_light, cx + i * 7.0f, 188, 1.7f);
}

void steamDeck(Builder& a) {
    a.mirrored(body, 68, {{60, 68, 120, 66, 160, 66}, {196, 66, 214, 82, 216, 110}, {218, 152, 218, 214, 206, 240},
                          {196, 262, 166, 264, 152, 248}, {144, 238, 130, 228, 110, 228}, L(0, 228)});
    a.rect(inlay, cx - 104, 74, cx + 104, 212, 10); // Bezel.
    a.rect(screen, cx - 92, 82, cx + 92, 197, 3);   // 16:10 display.
    for (float s : {-1.0f, 1.0f}) {
        a.stick(cx + s * 134, 102, 20, 15);
        a.rect(well, cx + s * 150 - 24, 150, cx + s * 150 + 24, 198, 9); // Square trackpads.
        a.pill(key_dark, cx + s * 180, 84, 10, 5);                       // View / Menu
    }
    a.cross(key_dark, cx - 180, 114, 14, 5);
    a.diamond(key_dark, cx + 180, 114, 13, 6);
    a.pill(key_dark, cx - 150, 216, 16, 6); // STEAM
    for (int i = -1; i <= 1; ++i) a.circle(dot, cx + 150 + i * 5.0f, 216, 1.8f); // Quick access
}

void build(Builder& a, devices::Picture picture) {
    using devices::Picture;
    switch (picture) {
    case Picture::xbox_adaptive: adaptive(a); break;
    case Picture::steam_controller: steamController(a); break;
    case Picture::steam_controller2: steamController2(a); break;
    case Picture::rog_ally: case Picture::rog_ally_x: case Picture::steam_deck: steamDeck(a); break;
    default: break; // A ready icon draws it.
    }
}
} // namespace

const Renderer::ControllerArt* Renderer::controllerArt(devices::Picture picture) {
    // Unknown and unclassified devices share the neutral pad.
    if (picture == devices::Picture::none || picture >= devices::Picture::count) picture = devices::Picture::generic;
    const int key = static_cast<int>(picture);
    auto found = controller_art_.find(key);
    if (found == controller_art_.end()) {
        ControllerArt art{};
        if (factory_) {
            Builder builder(factory_.Get());
            build(builder, picture);
            if (!builder.finish(art)) art = {};
        }
        found = controller_art_.emplace(key, std::move(art)).first; // A failed build is not retried every frame.
    }
    return found->second[controller_art::body] ? &found->second : nullptr;
}

bool Renderer::drawReadyController(devices::Picture picture, D2D1_RECT_F box, D2D1_COLOR_F ink, D2D1_COLOR_F second) {
    if (picture == devices::Picture::none || picture >= devices::Picture::count) picture = devices::Picture::generic;
    auto found = controller_icons_.find(static_cast<int>(picture));
    if (found == controller_icons_.end()) {
        std::array<ComPtr<ID2D1Geometry>, 2> tones;
        if (const auto* icon = controller_icons::find(picture); icon && factory_) {
            brand_icons::build(factory_.Get(), {"", icon->primary, false, 0, 0, controller_icons::box}, tones[0].GetAddressOf());
            brand_icons::build(factory_.Get(), {"", icon->secondary, false, 0, 0, controller_icons::box}, tones[1].GetAddressOf());
        }
        found = controller_icons_.emplace(static_cast<int>(picture), std::move(tones)).first;
    }
    const auto& tones = found->second;
    D2D1_RECT_F a{}, b{};
    if (!tones[0] || !tones[1] || FAILED(tones[0]->GetBounds(nullptr, &a)) || FAILED(tones[1]->GetBounds(nullptr, &b))) return false;
    a = {std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom)};
    const float w = a.right - a.left, h = a.bottom - a.top;
    if (w <= 0 || h <= 0) return false;
    const float s = std::min((box.right - box.left) / w, (box.bottom - box.top) / h);
    if (s <= 0) return true;
    D2D1_MATRIX_3X2_F previous;
    target_->GetTransform(&previous);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(s, s) *
                          D2D1::Matrix3x2F::Translation((box.left + box.right - (a.left + a.right) * s) * 0.5f,
                                                        (box.top + box.bottom - (a.top + a.bottom) * s) * 0.5f) * previous);
    brush(second); target_->FillGeometry(tones[1].Get(), solid_.Get());
    brush(ink); target_->FillGeometry(tones[0].Get(), solid_.Get());
    target_->SetTransform(previous);
    return true;
}

bool Renderer::drawControllerArt(devices::Picture picture, D2D1_RECT_F box) {
    namespace art = controller_art;
    // Two flat tones in the colour of the text, as the ready icons are.
    const auto ink = palette::gray(0.94f), second = palette::gray(0.46f);
    const float inset = std::min(box.right - box.left, box.bottom - box.top) * 0.06f;
    if (drawReadyController(picture, {box.left + inset, box.top + inset, box.right - inset, box.bottom - inset}, ink, second)) return true;
    const float s = std::min((box.right - box.left) / art::width, (box.bottom - box.top) / art::height);
    const auto* layers = s > 0 ? controllerArt(picture) : nullptr;
    if (!layers) return false;
    D2D1_MATRIX_3X2_F previous;
    target_->GetTransform(&previous);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(s, s) *
                          D2D1::Matrix3x2F::Translation((box.left + box.right - art::width * s) * 0.5f,
                                                        (box.top + box.bottom - art::height * s) * 0.5f) * previous);
    const auto fill = [&](art::Layer layer, D2D1_COLOR_F color) {
        if (!(*layers)[layer]) return;
        brush(color); target_->FillGeometry((*layers)[layer].Get(), solid_.Get());
    };
    fill(art::under, second);
    fill(art::body, ink);
    for (const auto layer : {art::inlay, art::screen, art::plate, art::key_light, art::key_dark}) fill(layer, second);
    target_->SetTransform(previous);
    return true;
}

#ifdef LAUNCHME_UI_TEST
bool Renderer::paintControllerGalleryForTest() {
    if (!target_) return false;
    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
    target_->Clear(D2D1::ColorF(0.015f, 0.019f, 0.025f));
    const auto size = target_->GetSize();
    constexpr int columns = 5;
    const int count = static_cast<int>(devices::Picture::count) - 1; // Every family; `none` draws as generic.
    const int rows = (count + columns - 1) / columns;
    const float cell_w = size.width / columns, cell_h = size.height / rows;
    bool built = true;
    for (int i = 0; i < count; ++i) {
        const auto picture = static_cast<devices::Picture>(i + 1);
        const float x = (i % columns) * cell_w, y = (i / columns) * cell_h;
        built = drawControllerArt(picture, D2D1::RectF(x + 14, y + 14, x + cell_w - 14, y + cell_h - 14)) && built;
    }
    return SUCCEEDED(target_->EndDraw()) && built;
}
#endif
