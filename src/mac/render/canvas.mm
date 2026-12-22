// Canvas on macOS: records drawing as a list of commands, which the Metal renderer runs.
#include "internal.hpp"

#include <cmath>

namespace lm_impeller {
namespace {
void drop(ImpellerDisplayList list) { if (list && --list->references == 0) delete list; }

// At most half the side, as Direct2D draws them.
void clampRadii(const Rect& r, float& rx, float& ry) {
    rx = std::min(std::abs(rx), r.width() * 0.5f);
    ry = std::min(std::abs(ry), r.height() * 0.5f);
}
} // namespace

Canvas::Canvas(int width, int height) : builder_(new ImpellerDisplayListBuilder_), width_(width), height_(height) {}
Canvas::~Canvas() {
    drop(captured_);
    drop(finished_);
    delete builder_;
}

namespace {
Command& add(ImpellerDisplayListBuilder builder, Command::Op op, const Matrix& matrix) {
    auto& command = builder->commands.emplace_back();
    command.op = op;
    command.matrix = matrix;
    return command;
}
// The pictures a brush samples count as used by this frame (Image::replace must not change them now).
const Paint& used(const Paint& paint) {
    if (paint.shader) {
        if (paint.shader->image) paint.shader->image->texture();
        for (const auto& image : paint.shader->samplers) if (image) image->texture();
    }
    return paint;
}
} // namespace

void Canvas::applyMatrix() {} // Every command carries its own.
void Canvas::setMatrix(const Matrix& m) { matrix_ = m; }

void Canvas::save() {
    stack_.push_back({matrix_});
    add(builder_, Command::Op::save, matrix_);
}

void Canvas::saveLayer(const Rect* bounds, float alpha) {
    stack_.push_back({matrix_, true});
    ++layers_;
    auto& command = add(builder_, Command::Op::layer, matrix_);
    command.value = std::clamp(alpha, 0.0f, 1.0f);
    if (bounds) { command.rect = bounds->sorted(); command.bounded = true; }
}

void Canvas::restore() {
    if (stack_.empty()) return;
    matrix_ = stack_.back().matrix;
    if (stack_.back().layer) --layers_;
    stack_.pop_back();
    add(builder_, Command::Op::restore, matrix_);
}

void Canvas::restoreToCount(int count) {
    while (saveCount() > std::max(1, count)) restore();
}

void Canvas::clipRect(const Rect& r) { add(builder_, Command::Op::clip_rect, matrix_).rect = r.sorted(); }

void Canvas::clipPath(const Path& p) {
    const auto& shape = p.primitive;
    if (shape.kind == Path::Primitive::Kind::rect) { clipRect(shape.rect); return; }
    if (shape.kind == Path::Primitive::Kind::none) {
        add(builder_, Command::Op::clip_path, matrix_).path = std::make_shared<const Path>(p);
        return;
    }
    auto& command = add(builder_, Command::Op::clip_round, matrix_);
    command.rect = shape.rect.sorted();
    command.rx = shape.kind == Path::Primitive::Kind::oval ? command.rect.width() * 0.5f : shape.rx;
    command.ry = shape.kind == Path::Primitive::Kind::oval ? command.rect.height() * 0.5f : shape.ry;
    clampRadii(command.rect, command.rx, command.ry);
    if (command.rx <= 0 || command.ry <= 0) command.op = Command::Op::clip_rect;
}

void Canvas::drawPaint(const Paint& paint) {
    ++drawn_;
    add(builder_, Command::Op::paint, matrix_).paint = used(paint);
}

void Canvas::drawRect(const Rect& r, const Paint& paint) {
    // Dashes, and corners that are not mitred, need the outline itself.
    if (paint.stroke && (!paint.dashes.empty() || paint.join != kImpellerStrokeJoinMiter)) {
        Path outline;
        outline.addRect(r.sorted());
        outline.primitive = {};
        drawPath(outline, paint);
        return;
    }
    ++drawn_;
    auto& command = add(builder_, Command::Op::rect, matrix_);
    command.rect = r.sorted();
    command.paint = used(paint);
}

void Canvas::drawRoundRect(const Rect& r, float rx, float ry, const Paint& paint) {
    const Rect box = r.sorted();
    clampRadii(box, rx, ry);
    if (rx <= 0 || ry <= 0) { drawRect(box, paint); return; }
    if (paint.stroke && !paint.dashes.empty()) {
        Path outline = Path::RoundRect(box, rx, ry);
        outline.primitive = {};
        drawPath(outline, paint);
        return;
    }
    ++drawn_;
    auto& command = add(builder_, Command::Op::round_rect, matrix_);
    command.rect = box;
    command.rx = rx;
    command.ry = ry;
    command.paint = used(paint);
}

void Canvas::drawOval(const Rect& r, const Paint& paint) {
    const Rect box = r.sorted();
    if (box.empty()) return;
    drawRoundRect(box, box.width() * 0.5f, box.height() * 0.5f, paint);
}

void Canvas::drawPath(const Path& p, const Paint& paint) {
    if (p.empty()) return;
    if (paint.stroke && !paint.dashes.empty()) {
        Paint solid = paint;
        solid.dashes.clear();
        const Path pieces = p.dashed(paint.dashes, paint.dash_phase);
        if (!pieces.empty()) drawPath(pieces, solid);
        return;
    }
    switch (p.primitive.kind) {
    case Path::Primitive::Kind::rect:
        if (!paint.stroke || paint.join == kImpellerStrokeJoinMiter) { drawRect(p.primitive.rect, paint); return; }
        break;
    case Path::Primitive::Kind::round_rect: drawRoundRect(p.primitive.rect, p.primitive.rx, p.primitive.ry, paint); return;
    case Path::Primitive::Kind::oval: drawOval(p.primitive.rect, paint); return;
    case Path::Primitive::Kind::none: break;
    }
    ++drawn_;
    // The renderer keeps the shape's mask by this identity while the path is unchanged.
    if (!p.native) p.native = std::make_shared<char>();
    auto& command = add(builder_, Command::Op::path, matrix_);
    command.path = std::make_shared<const Path>(p);
    command.paint = used(paint);
}

void Canvas::drawLine(Point a, Point b, const Paint& paint) {
    const float dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
    if (!paint.dashes.empty() || length <= 0) {
        Path line;
        line.addLine(a, b);
        drawPath(line, paint);
        return;
    }
    // The line as a filled box in its own direction.
    const Matrix keep = matrix_;
    const float c = dx / length, s = dy / length, half = paint.width * 0.5f;
    const Matrix along = Matrix::MakeAll(c, -s, a.x, s, c, a.y, 0, 0, 1);
    Paint fill = paint;
    fill.stroke = false;
    if (fill.shader && fill.shader->kind != Shader::Kind::program) {
        Matrix inverse;
        if (along.invert(&inverse)) {
            auto moved = std::make_shared<Shader>(*fill.shader);
            moved->local = inverse * moved->local; // The brush stays where it was.
            fill.shader = moved;
        }
    }
    setMatrix(matrix_ * along);
    const float end = paint.cap == kImpellerStrokeCapButt ? 0 : half;
    const Rect box = Rect::LTRB(-end, -half, length + end, half);
    if (paint.cap == kImpellerStrokeCapRound) drawRoundRect(box, half, half, fill);
    else drawRect(box, fill);
    setMatrix(keep);
}

void Canvas::drawImageRect(const std::shared_ptr<Image>& image, const Rect& source, const Rect& dest, Sampling sampling, const Paint* paint,
                           bool reduce) {
    if (!image || source.empty() || dest.empty()) return;
    std::shared_ptr<Image> use = image;
    Rect from = source;
    // Drawn much smaller than it is: pictures from memory have mipmaps; render results a reduction.
    if (reduce && !sampling.nearest) {
        const float across = dest.width() * matrix_.maxScale();
        if (across > 0 && source.width() / across >= 2) {
            const int level = std::min(8, static_cast<int>(std::floor(std::log2(source.width() / across))));
            if (auto reduced = image->reduced(level); reduced && reduced != image) {
                const float sx = static_cast<float>(reduced->width()) / image->width(), sy = static_cast<float>(reduced->height()) / image->height();
                use = std::move(reduced);
                from = {source.left * sx, source.top * sy, source.right * sx, source.bottom * sy};
            }
        }
    }
    ++drawn_;
    if (!use->texture()) { healthy_ = false; return; }
    auto& command = add(builder_, Command::Op::image, matrix_);
    command.image = std::move(use);
    command.source = from;
    command.rect = dest;
    command.nearest = sampling.nearest;
    if (paint) command.paint = *paint;
    command.paint.shader = nullptr;
}

void Canvas::drawParagraph(ImpellerParagraph paragraph, Point origin) {
    if (!paragraph || !paragraph->data) return;
    ++drawn_;
    auto& command = add(builder_, Command::Op::text, matrix_);
    command.text = paragraph->data;
    command.rect = Rect::XYWH(origin.x, origin.y, 0, 0);
}

void Canvas::clear(Color color) {
    Paint paint;
    paint.color = color;
    paint.blend = kImpellerBlendModeSource;
    drawPaint(paint);
}

ImpellerDisplayList Canvas::finish() {
    if (!healthy_ || !stack_.empty()) return nullptr;
    if (!builder_->commands.empty()) {
        builder_->before.push_back(std::make_shared<const Commands>(std::move(builder_->commands)));
        builder_->commands = {};
    }
    drop(finished_);
    finished_ = new ImpellerDisplayList_{1, width_, height_, builder_->before};
    return finished_;
}

// The scene so far is copied when the renderer comes to this point; every panel drawn over it shares the blurred copy.
bool Canvas::frostCapture() {
    if (!healthy_ || !stack_.empty()) return false;
    add(builder_, Command::Op::capture, {});
    captured_drawn_ = 1;
    return true;
}

bool Canvas::frostDraw(const Rect& bounds, float sigma, float opacity) {
    if (!captured_drawn_ || bounds.empty() || !(sigma > 0)) return false;
    if (opacity <= 0) return true;
    ++drawn_;
    auto& command = add(builder_, Command::Op::frost, {});
    command.rect = bounds.sorted();
    command.value = sigma;
    command.paint.color = {0, 0, 0, std::min(opacity, 1.0f)};
    return true;
}

bool Canvas::screenFilter(const float* constants) {
    if (!healthy_ || !stack_.empty()) return false;
    ++drawn_;
    auto values = std::make_shared<std::array<float, 16>>();
    std::copy(constants, constants + values->size(), values->begin());
    add(builder_, Command::Op::screen, {}).constants = std::move(values);
    return true;
}

std::shared_ptr<Image> Canvas::snapshot() {
    if (!active()) return nullptr;
    const auto list = finish();
    if (!list || width_ <= 0 || height_ <= 0) return nullptr;
    @autoreleasepool {
        auto& d = device();
        id<MTLTexture> texture = newTexture(MTLPixelFormatBGRA8Unorm, width_, height_, true);
        id<MTLCommandBuffer> commands = [d.queue commandBuffer];
        if (!texture || !commands || !render(commands, texture, width_, height_, list->chunks)) return nullptr;
        [commands commit];
        d.last = commands;
        return Image::fromTexture(reinterpret_cast<ImpellerTexture>(const_cast<void*>(CFBridgingRetain(texture))), width_, height_);
    }
}
} // namespace lm_impeller
