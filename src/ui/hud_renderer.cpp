// The counter over a game: a list or a strip in a corner of its screen, the frame-time curve, and the same counter over
// a made-up game at the head of Settings' Licznik wydajności. What it shows is decided in platform/hud_look.hpp.
#include "renderer.hpp"
#include "hud_internal.hpp"

#include <d2d1helper.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace hud_detail;
using palette::gray;

void Renderer::drawFrameGraph(float x, float y, float width, float height, const std::vector<float>& frame_ms) {
    if (frame_ms.size() < 2) return;
    // A fixed scale from the typical frame (2.5x its median, in steps of 5 ms): a spike runs to the top and is
    // clipped there, instead of the whole curve shrinking each time one comes.
    std::vector<float> sorted;
    for (const float value : frame_ms) if (value > 0) sorted.push_back(value);
    if (sorted.empty()) return;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
    const float median = sorted[sorted.size() / 2];
    const float top = std::clamp(std::ceil(median * 2.5f / 5.0f) * 5.0f, 20.0f, 100.0f);
    brush(gray(1, 0.06f));
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + width, y + height), 4, 4), solid_.Get());
    const float step = width / static_cast<float>(frame_ms.size() - 1);
    const auto point = [&](size_t i) {
        return D2D1::Point2F(x + step * static_cast<float>(i), y + height - height * std::min(frame_ms[i], top) / top);
    };
    for (size_t i = 1; i < frame_ms.size(); ++i) {
        if (frame_ms[i] <= 0 || frame_ms[i - 1] <= 0) continue;
        brush(std::max(frame_ms[i], frame_ms[i - 1]) > 33.3f ? palette::danger() : uiAccent(0.95f));
        target_->DrawLine(point(i - 1), point(i), solid_.Get(), 1.6f);
    }
}

IDWriteTextFormat* Renderer::hudFont(int index) {
    if (index <= 0 || index >= static_cast<int>(hud_fonts_.size())) return friend_status_font_.Get();
    auto& format = hud_fonts_[static_cast<size_t>(index)];
    if (!format) { // The same builder as the interface's fonts, for this family, at the size of the one it stands in for.
        const auto keep = font_family_;
        font_family_ = settings_ui::hud_fonts[static_cast<size_t>(index)];
        const bool made = font(format, friend_status_font_->GetFontSize(), DWRITE_FONT_WEIGHT_SEMI_BOLD);
        font_family_ = keep;
        if (!made) { format.Reset(); return friend_status_font_.Get(); }
    }
    return format.Get();
}

// The dark panel under the words.
void Renderer::hudGround(D2D1_RECT_F r, float solid, float radius) {
    if (solid <= 0) return;
    brush(D2D1::ColorF(0.04f, 0.045f, 0.05f, solid));
    if (radius > 0) target_->FillRoundedRectangle(corners::rect(r, radius, radius), solid_.Get());
    else target_->FillRectangle(r, solid_.Get());
}

bool Renderer::paintHud(const ViewContext& context) {
    PAINTSTRUCT ps{}; BeginPaint(hwnd_, &ps);
    bool painted = false;
    if (createTarget()) {
        updateViewport();
        context_ = &context;
        target_->BeginDraw();
        float scale = std::clamp(context.hud_scale, 0.5f, 1.5f); // AppSettings::hud_size.
        target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale * scale, viewport_.scale * scale));
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target_->Clear(D2D1::ColorF(0, 0, 0, 0));
#ifdef LAUNCHME_UI_TEST
        if (context.scene_for_test) if (auto* scene = placeImage(240, context.scene_for_test))
            fillImage(*scene, D2D1::RectF(0, 0, viewport_.width / scale, viewport_.height / scale), 0, 1);
#endif
        const auto size = hudPanel(context, std::nullopt);
        if (size.width > 0) {
            const bool docked = context.hud_layout == 2;
            if (docked && size.width * scale > viewport_.width) { // Everything on, at a large size: it has to fit the screen.
                scale = viewport_.width / size.width;
                target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale * scale, viewport_.scale * scale));
            }
            const float margin = docked ? 0.0f : 24 / scale;
            using Corner = AppSettings::HudCorner;
            const bool right = context.hud_corner == Corner::top_right || context.hud_corner == Corner::bottom_right;
            const bool bottom = context.hud_corner == Corner::bottom_left || context.hud_corner == Corner::bottom_right;
            if (docked) { // From edge to edge of the screen.
                const float top = bottom ? viewport_.height / scale - size.height : 0;
                hudGround(D2D1::RectF(0, top, viewport_.width / scale, top + size.height), std::clamp(context.hud_background, 0.0f, 1.0f), 0);
            }
            hudPanel(context, D2D1::Point2F(right ? viewport_.width / scale - margin - size.width : margin,
                                            bottom ? viewport_.height / scale - margin - size.height : margin));
        }
        const auto result = target_->EndDraw();
        context_ = nullptr;
        if (SUCCEEDED(result)) painted = layered_surface_.present(hwnd_);
        else discardTarget();
    }
    EndPaint(hwnd_, &ps);
    return painted;
}

// The counter itself, its top left corner at `at`; without a place only its size (empty: nothing to show).
D2D1_SIZE_F Renderer::hudPanel(const ViewContext& context, std::optional<D2D1_POINT_2F> at) {
    struct Line { std::wstring label, value; bool hot = false; bool graph = false; std::string id;
                  bool graph_ready = false; std::wstring reserve; }; // graph: the slot is kept; reserve: the widest value, so nothing moves.
    std::vector<Line> lines;
    const auto& sensors = context.dashboard.sensors;
    // A fixed order, whatever order they were switched on in.
    for (const char* id_text : {"fps", "cpu", "gpu", "ram", "vram"}) {
        const std::string id = id_text;
        const bool pinned = std::find(context.hud_pins.begin(), context.hud_pins.end(), id) != context.hud_pins.end();
        const bool loaded = id == "cpu" ? context.hud_cpu_load : id == "gpu" && context.hud_gpu_load;
        if (!pinned && !loaded) continue;
        if (id == "ram" || id == "vram") {
            const auto used = id == "ram" ? sensors.ram_used : sensors.vram_used, total = id == "ram" ? sensors.ram_total : sensors.vram_total;
            if (!context.hud_gaps && (!used || !total)) continue;
            lines.push_back({id == "ram" ? L"RAM" : L"VRAM", sensors::formatMemory(used, total), false, false, id, false, L"88 / 88 GB"});
        } else if (id == "fps" && context.fps_widget) {
            const auto& reading = context.game_fps;
            const bool ready = reading.status == game_fps::Status::ready;
            Line line{L"FPS", ready ? fpsNumber(reading.fps) : std::wstring(L"-")};
            if (ready && context.fps_low && reading.low > 0) line.value += L"   1% " + fpsNumber(reading.low);
            const bool graph_here = context.fps_graph && !context.fps_frametime;
            line.graph = graph_here; // The curve appears a few seconds into the game: its place is there from the start.
            line.graph_ready = graph_here && ready;
            line.reserve = context.fps_low ? L"888   1% 888" : L"888";
            line.id = id;
            lines.push_back(std::move(line));
            if (reading.shown > 0) lines.push_back({L"FG", fpsNumber(reading.shown), false, false, "fg", false, L"888"}); // What Lossless Scaling makes of it.
            if (context.fps_frametime) {
                const double ms = reading.frametime_ms > 0 ? reading.frametime_ms : (reading.fps > 0 ? 1000.0 / reading.fps : 0.0);
                std::wstring ft_val = ready && ms > 0 ? frametimeNumber(ms) + L" ms" : std::wstring(L"-");
                if (ready && context.fps_frametime_spike && reading.frametime_max_ms > 0)
                    ft_val += L"   max " + frametimeNumber(reading.frametime_max_ms);
                const bool hitch = ready && std::max(ms, context.fps_frametime_spike ? reading.frametime_max_ms : 0.0) > 33.3;
                lines.push_back({L"FT", std::move(ft_val), hitch, context.fps_graph, "ft",
                                 context.fps_graph && ready,
                                 context.fps_frametime_spike ? L"88.8 ms   max 88.8" : L"88.8 ms"});
            }
        } else if (id == "cpu" || id == "gpu") {
            const auto celsius = !pinned ? std::nullopt : id == "cpu" ? sensors.cpu : sensors.gpu;
            const auto load = !loaded ? std::nullopt : id == "cpu" ? sensors.cpu_load : sensors.gpu_load;
            if (!context.hud_gaps && !celsius && !load) continue;
            // The temperature, then the load, each only when it is known (the detailed settings' line keeps a dash).
            std::wstring value = celsius || (pinned && (context.hud_gaps || !load)) ? sensors::format(celsius) : std::wstring{};
            if (load || (loaded && context.hud_gaps)) value += (value.empty() ? L"" : L"   ") + sensors::formatLoad(load);
            lines.push_back({id == "cpu" ? L"CPU" : L"GPU", std::move(value), celsius && *celsius >= hot_celsius, false, id, false,
                             !loaded ? L"888 °C" : pinned ? L"888 °C   100%" : L"100%"});
        }
    }
    if (lines.empty() && context.hud_badges.empty()) return {};
    const float x = at ? at->x : 0, y = at ? at->y : 0;
    // Chips like the button prompts: a light pill with the label (LIMIT 60, SMOOTH).
    const auto chipWidth = [&](const std::wstring& badge) { return textAdvance(badge, friend_section_font_.Get()) + 18; };
    const auto drawChip = [&](const std::wstring& badge, float left, float center, float width) {
        drawKeyCap(D2D1::RectF(left, center - 11.5f, left + width, center + 11.5f), 1.0f);
        textLine(badge, left, center, width, friend_section_font_.Get(), keyCapInk(1.0f), DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    // The numbers in the chosen colour, the labels in the same one, quieter.
    const bool white = context.hud_text_rgb == AppSettings::hud_white;
    const auto ink = [&](float alpha) -> D2D1_COLOR_F {
        if (!context.hud_text_rgb) return uiAccent(alpha);
        return D2D1::ColorF(context.hud_text_rgb, alpha);
    };
    const auto valueInk = [&](const Line& line) -> D2D1_COLOR_F { return line.hot ? palette::danger() : white ? gray(0.97f) : ink(1); };
    const auto labelInk = [&](const Line& line) -> D2D1_COLOR_F {
        if (!context.hud_label_colors) return white ? gray(0.70f) : ink(0.72f);
        if (line.id == "fps") return D2D1::ColorF(0.46f, 0.88f, 0.56f);
        if (line.id == "fg") return D2D1::ColorF(0.72f, 0.90f, 0.42f);
        if (line.id == "ft") return D2D1::ColorF(0.38f, 0.86f, 0.88f);
        if (line.id == "cpu") return D2D1::ColorF(0.46f, 0.71f, 1.0f);
        if (line.id == "gpu") return D2D1::ColorF(0.74f, 0.58f, 1.0f);
        if (line.id == "ram") return D2D1::ColorF(1.0f, 0.75f, 0.38f);
        return D2D1::ColorF(1.0f, 0.56f, 0.76f);
    };
    const float solid = std::clamp(context.hud_background, 0.0f, 1.0f);
    const auto ground = [&](float width, float height) {
        if (context.hud_layout != 2) hudGround(D2D1::RectF(x, y, x + width, y + height), solid, 12); // Across the edge the caller draws it.
    };
    auto* const words_font = hudFont(context.hud_font);
    // With little or no panel under them the words get a shadow, or a bright game swallows them.
    const float shadow = solid < 0.4f ? 0.8f * (1 - solid / 0.4f) : 0.0f;
    const auto shaded = [&](const auto& words, D2D1_COLOR_F colour) {
        if (shadow > 0) for (const float by : {0.8f, 1.6f}) words(by, D2D1::ColorF(0, 0, 0, shadow * colour.a));
        words(0.0f, colour);
    };
    if (context.hud_layout) {
        // A strip: one line, the items apart by a wide gap, the chips last.
        constexpr float pad = 14, row = 30, gap = 24, label_gap = 8, graph_width = 120, graph_height = 24, chip_gap = 8;
        const float tall = context.hud_layout == 2 ? 36.0f : row + 14;
        struct Cell { float label, value; };
        std::vector<Cell> cells;
        float width = 2 * pad;
        for (size_t i = 0; i < lines.size(); ++i) {
            const auto& line = lines[i];
            cells.push_back({textAdvance(line.label, words_font) + 6, std::max(textAdvance(line.value, words_font), textAdvance(line.reserve, words_font)) + 6});
            width += cells.back().label + label_gap + cells.back().value + (line.graph ? 10 + graph_width : 0) + (i ? gap : 0);
        }
        for (size_t i = 0; i < context.hud_badges.size(); ++i)
            width += chipWidth(context.hud_badges[i]) + (i || !lines.empty() ? (i ? chip_gap : gap) : 0);
        if (!at) return {width, tall};
        ground(width, tall);
        const float center = y + tall * 0.5f;
        float left = x + pad;
        const auto word = [&](const std::wstring& value, float wide, D2D1_COLOR_F colour) {
            shaded([&](float by, D2D1_COLOR_F tone) { textLine(value, left + by, center + by, wide, words_font, tone); }, colour);
        };
        for (size_t i = 0; i < lines.size(); ++i) {
            const auto& line = lines[i];
            if (i) left += gap;
            word(line.label, cells[i].label, labelInk(line)); // Cap-centred on the strip's line, like the chips.
            left += cells[i].label + label_gap;
            word(line.value, cells[i].value, valueInk(line));
            left += cells[i].value;
            if (line.graph) { left += 10; if (line.graph_ready) drawFrameGraph(left, center - graph_height * 0.5f, graph_width, graph_height, context.game_fps.graph); left += graph_width; }
        }
        for (size_t i = 0; i < context.hud_badges.size(); ++i) {
            if (i || !lines.empty()) left += i ? chip_gap : gap;
            const float chip = chipWidth(context.hud_badges[i]);
            drawChip(context.hud_badges[i], left, center, chip);
            left += chip;
        }
        return {width, tall};
    }
    constexpr float row = 34, pad = 12;
    float width = 250;
    for (const auto& line : lines) {
        const float needed = 2 * pad + 66 + std::max(textAdvance(line.value, words_font),
                                                     textAdvance(line.reserve, words_font)) + 8;
        width = std::max(width, needed);
    }
    constexpr float graph_height = 44, chip_row = 34;
    float height = static_cast<float>(lines.size()) * row + 2 * pad;
    for (const auto& line : lines) if (line.graph) height += graph_height + 6;
    if (!context.hud_badges.empty()) height += chip_row - (lines.empty() ? 0.0f : 4.0f);
    if (!at) return {width, height};
    ground(width, height);
    float top = y + pad;
    for (const auto& line : lines) {
        shaded([&](float by, D2D1_COLOR_F tone) { text(line.label, x + pad + 2 + by, top + by, 64, row, words_font, tone); }, labelInk(line));
        shaded([&](float by, D2D1_COLOR_F tone) { text(line.value, x + pad + 66 + by, top + by, width - 2 * pad - 66, row, words_font, tone); }, valueInk(line));
        top += row;
        if (line.graph) { if (line.graph_ready) drawFrameGraph(x + pad, top + 2, width - 2 * pad, graph_height, context.game_fps.graph); top += graph_height + 6; }
    }
    float chip_x = x + pad;
    const float chip_cy = top + (lines.empty() ? 0.0f : -4.0f) + chip_row * 0.5f;
    for (const auto& badge : context.hud_badges) {
        const float chip_width = chipWidth(badge);
        if (chip_x + chip_width > x + width - pad) break;
        drawChip(badge, chip_x, chip_cy, chip_width);
        chip_x += chip_width + 8;
    }
    return {width, height};
}

// The head of Settings' Licznik wydajności: a piece of a game's screen with the counter in its corner, made-up numbers
// and the look being chosen. Smaller than over the game only where the largest size would not fit.
void Renderer::drawHudPreview(D2D1_RECT_F r, bool tv) {
    const OwnColours own(*this); // It stands on a game's picture in the light interface too.
    const float radius = tv ? 16.0f : 12.0f, width = r.right - r.left, height = r.bottom - r.top;
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(r, radius, radius), shape.GetAddressOf()))) return;
    target_->PushLayer(D2D1::LayerParameters(r, shape.Get()), nullptr);
    // A dusk over hills: bright at the top, dark at the foot, so the panel shows how solid it is on both.
    sceneShade(r, D2D1::ColorF(0.36f, 0.52f, 0.70f), D2D1::ColorF(0.86f, 0.62f, 0.44f));
    const auto hill = [&](float at, float middle, float wide, float high, D2D1_COLOR_F colour) {
        brush(colour);
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + width * at, r.top + height * middle), width * wide, height * high), solid_.Get());
    };
    hill(0.26f, 1.16f, 0.46f, 0.62f, D2D1::ColorF(0.34f, 0.35f, 0.46f));
    hill(0.80f, 1.20f, 0.48f, 0.72f, D2D1::ColorF(0.22f, 0.25f, 0.34f));
    hill(0.44f, 1.42f, 0.70f, 0.66f, D2D1::ColorF(0.12f, 0.15f, 0.20f));
    if (!context_->hud_shown) {
        const auto off = std::wstring(tr(L"Wyłączony"));
        const float size = tv ? 24.0f : 17.0f;
        sceneText(off, (r.left + r.right) * 0.5f + 1, (r.top + r.bottom) * 0.5f + 1, size, settings_heading_font_.Get(), gray(0, 0.6f), true, width - 40);
        sceneText(off, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, size, settings_heading_font_.Get(), gray(0.97f), true, width - 40);
        target_->PopLayer();
        return;
    }
    ViewContext sample;
    sample.fps_widget = context_->fps_widget; sample.fps_low = context_->fps_low; sample.fps_graph = context_->fps_graph;
    sample.fps_frametime = context_->fps_frametime; sample.fps_frametime_spike = context_->fps_frametime_spike;
    sample.hud_layout = context_->hud_layout; sample.hud_label_colors = context_->hud_label_colors;
    sample.hud_pins = context_->hud_pins; sample.hud_cpu_load = context_->hud_cpu_load; sample.hud_gpu_load = context_->hud_gpu_load; sample.hud_font = context_->hud_font; sample.hud_gaps = context_->hud_gaps;
    sample.hud_text_rgb = context_->hud_text_rgb; sample.hud_background = context_->hud_background;
    sample.game_fps.status = game_fps::Status::ready;
    sample.game_fps.fps = 118; sample.game_fps.low = 94; sample.game_fps.frametime_ms = 8.5; sample.game_fps.frametime_max_ms = 14.2;
    for (int i = 0; i < 120; ++i) sample.game_fps.graph.push_back(8.5f + 0.9f * std::sin(static_cast<float>(i) * 0.55f) + (i % 47 == 30 ? 5.0f : 0.0f));
    auto& sensors = sample.dashboard.sensors;
    sensors.sampled = true; sensors.cpu = 62; sensors.gpu = 71; sensors.cpu_load = 38; sensors.gpu_load = 96;
    sensors.ram_used = 14'540; sensors.ram_total = 32'768; sensors.vram_used = 7'270; sensors.vram_total = 12'288;
    const auto size = hudPanel(sample, std::nullopt);
    if (size.width > 0) {
        const bool docked = context_->hud_layout == 2;
        const float margin = docked ? 0.0f : tv ? 18.0f : 13.0f;
        const float zoom = std::min({tv ? 1.0f : 0.72f, (width - 2 * margin) / (size.width * 1.5f), (height - 2 * margin) / (size.height * 1.5f)}) *
            std::clamp(context_->hud_scale, 0.5f, 1.5f);
        using Corner = AppSettings::HudCorner;
        const auto corner = context_->hud_corner;
        const float x = corner == Corner::top_right || corner == Corner::bottom_right ? r.right - margin - size.width * zoom : r.left + margin;
        const float y = corner == Corner::bottom_left || corner == Corner::bottom_right ? r.bottom - margin - size.height * zoom : r.top + margin;
        if (docked) hudGround(D2D1::RectF(r.left, y, r.right, y + size.height * zoom), std::clamp(context_->hud_background, 0.0f, 1.0f), 0);
        D2D1_MATRIX_3X2_F previous{};
        target_->GetTransform(&previous);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(x, y) * previous);
        hudPanel(sample, D2D1::Point2F(0, 0));
        target_->SetTransform(previous);
    }
    target_->PopLayer();
}
