// The Metal renderer: runs a canvas's commands. Rectangles, rounded rectangles, ovals and their clips are
// computed in the shader; any other outline is a coverage mask drawn by Core Graphics once and kept while
// the shape and its place on the pixel grid stay the same; text comes from a glyph atlas.
#include "internal.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <simd/simd.h>
#include <unordered_map>

namespace lm_impeller {
namespace {
constexpr const char* shader_source =
#include "shaders.inc"
    ;

struct Clip { simd_float4 inverse[3], rect, radii; };
struct Uniforms {
    simd_float4 inverse[3], brush[3], color, rect, shape, target, mask, points, radii, image, sample, clip_rect, clip_mask[2];
    simd_int4 kinds, flags;
    simd_float4 matrix[5];
    Clip clips[4];
};
static_assert(sizeof(Uniforms) <= 4096, "setBytes takes at most 4 KB");
struct Stop { simd_float4 color, at; };
struct Vertex { float x = 0, y = 0, u = 0, v = 0; };
struct Blur { simd_float4 region, step, offset; };

constexpr int max_clips = 4, max_stops = 120;

simd_float4 box4(const Rect& r) { return {r.left, r.top, r.right, r.bottom}; }
void columns(const Matrix& m, simd_float4* out) { for (int c = 0; c < 3; ++c) out[c] = {m.v[c], m.v[3 + c], m.v[6 + c], 0}; }

// Whether rectangles stay upright rectangles under it.
bool upright(const Matrix& m) { return !m.hasPerspective() && m.v[1] == 0 && m.v[3] == 0 && m.v[0] > 0 && m.v[4] > 0; }

// The device area a rectangle covers; the whole target when it goes behind the viewer.
Rect mapped(const Matrix& m, const Rect& r, const Rect& all) {
    if (m.hasPerspective())
        for (const Point p : {Point{r.left, r.top}, Point{r.right, r.top}, Point{r.right, r.bottom}, Point{r.left, r.bottom}})
            if (m.v[6] * p.x + m.v[7] * p.y + m.v[8] <= 1e-4f) return all;
    return m.mapRect(r);
}

// ---- Pipelines -------------------------------------------------------------------------------

struct Pipelines {
    id<MTLRenderPipelineState> over = nil, blend = nil, halve = nil, gauss = nil, crt = nil;
    std::map<int, id<MTLRenderPipelineState>> fixed; // Without reading the target: approximations by fixed blending.
    id<MTLLibrary> library = nil;
    id<MTLTexture> white = nil;
    bool tried = false;
};
Pipelines& pipelines() { static Pipelines value; return value; }

id<MTLRenderPipelineState> pipeline(NSString* vertex, NSString* fragment, void (^setup)(MTLRenderPipelineColorAttachmentDescriptor*)) {
    MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction = [pipelines().library newFunctionWithName:vertex];
    descriptor.fragmentFunction = [pipelines().library newFunctionWithName:fragment];
    if (!descriptor.vertexFunction || !descriptor.fragmentFunction) return nil;
    descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    if (setup) setup(descriptor.colorAttachments[0]);
    NSError* error = nil;
    id<MTLRenderPipelineState> made = [device().device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!made) std::fprintf(stderr, "launchme gpu: %s\n", error.localizedDescription.UTF8String);
    return made;
}

bool ready() {
    auto& p = pipelines();
    if (p.tried) return p.over != nil;
    p.tried = true;
    auto& d = device();
    MTLCompileOptions* options = [MTLCompileOptions new];
    options.fastMathEnabled = YES;
    if (d.reads_target) options.preprocessorMacros = @{@"READS_TARGET": @1};
    NSError* error = nil;
    p.library = [d.device newLibraryWithSource:@(shader_source) options:options error:&error];
    if (!p.library) { std::fprintf(stderr, "launchme gpu: %s\n", error.localizedDescription.UTF8String); return false; }
    p.over = pipeline(@"quadVertex", @"paint", ^(MTLRenderPipelineColorAttachmentDescriptor* a) {
        a.blendingEnabled = YES;
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = MTLBlendFactorOne;
        a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    });
    if (d.reads_target) p.blend = pipeline(@"quadVertex", @"paint_blend", nil);
    p.halve = pipeline(@"cover", @"halve", nil);
    p.gauss = pipeline(@"cover", @"gauss", nil);
    p.crt = pipeline(@"cover", @"crt", nil);
    p.white = newTexture(MTLPixelFormatR8Unorm, 1, 1, false);
    const uint8_t full = 255;
    [p.white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&full bytesPerRow:1];
    return p.over && p.halve && p.gauss && (!d.reads_target || p.blend);
}

// Older GPUs cannot read the target in a shader: the factors that give the mode (its edges, at worst, plainly).
id<MTLRenderPipelineState> fixedBlend(ImpellerBlendMode mode) {
    auto& slot = pipelines().fixed[mode];
    if (slot) return slot;
    MTLBlendFactor from = MTLBlendFactorOne, to = MTLBlendFactorOneMinusSourceAlpha;
    MTLBlendOperation operation = MTLBlendOperationAdd;
    switch (mode) {
    case kImpellerBlendModeSource: to = MTLBlendFactorZero; break;
    case kImpellerBlendModeDestinationOver: from = MTLBlendFactorOneMinusDestinationAlpha; to = MTLBlendFactorOne; break;
    case kImpellerBlendModeSourceIn: from = MTLBlendFactorDestinationAlpha; to = MTLBlendFactorZero; break;
    case kImpellerBlendModeDestinationIn: from = MTLBlendFactorZero; to = MTLBlendFactorSourceAlpha; break;
    case kImpellerBlendModeSourceOut: from = MTLBlendFactorOneMinusDestinationAlpha; to = MTLBlendFactorZero; break;
    case kImpellerBlendModeDestinationOut: from = MTLBlendFactorZero; break;
    case kImpellerBlendModeSourceATop: from = MTLBlendFactorDestinationAlpha; break;
    case kImpellerBlendModeDestinationATop: from = MTLBlendFactorOneMinusDestinationAlpha; to = MTLBlendFactorSourceAlpha; break;
    case kImpellerBlendModeXor: from = MTLBlendFactorOneMinusDestinationAlpha; break;
    case kImpellerBlendModePlus: to = MTLBlendFactorOne; break;
    case kImpellerBlendModeMultiply: from = MTLBlendFactorDestinationColor; break;
    case kImpellerBlendModeScreen: to = MTLBlendFactorOneMinusSourceColor; break;
    case kImpellerBlendModeDarken: operation = MTLBlendOperationMin; break;
    case kImpellerBlendModeLighten: operation = MTLBlendOperationMax; break;
    default: break;
    }
    return slot = pipeline(@"quadVertex", @"paint", ^(MTLRenderPipelineColorAttachmentDescriptor* a) {
        a.blendingEnabled = YES;
        a.rgbBlendOperation = a.alphaBlendOperation = operation;
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = from;
        a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = to;
    });
}

// ---- Reused render targets -------------------------------------------------------------------

struct Pooled { id<MTLTexture> texture; uint64_t used; };
std::vector<Pooled>& pool() { static std::vector<Pooled> value; return value; }

id<MTLTexture> borrow(int width, int height) {
    width = (width + 63) & ~63;
    height = (height + 63) & ~63;
    auto& items = pool();
    for (auto it = items.begin(); it != items.end(); ++it)
        if (static_cast<int>(it->texture.width) == width && static_cast<int>(it->texture.height) == height) {
            id<MTLTexture> found = it->texture;
            items.erase(it);
            return found;
        }
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:width height:height mipmapped:NO];
    descriptor.storageMode = MTLStorageModePrivate;
    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    return [device().device newTextureWithDescriptor:descriptor];
}
void give(id<MTLTexture> texture) { if (texture) pool().push_back({texture, device().frame}); }

// ---- Coverage masks --------------------------------------------------------------------------

struct Mask { id<MTLTexture> texture = nil; Rect area; uint64_t used = 0; };
struct MaskKey {
    std::vector<uint64_t> parts;
    bool operator<(const MaskKey& other) const { return parts < other.parts; }
};
std::map<MaskKey, Mask>& masks() { static std::map<MaskKey, Mask> value; return value; }
size_t maskBytes(const Mask& mask) { return static_cast<size_t>(mask.texture.width) * mask.texture.height; }
constexpr size_t mask_budget = size_t{48} << 20; // Of the kept ones; a frame that needs more has it.

// A shape by what it looks like on the device's pixels, not by its object: the interface makes most of its paths
// anew for every frame, and a row of tiles draws one outline at many places.
void keyPath(MaskKey& key, const Path& path, const Matrix& m) {
    uint64_t a = 0xcbf29ce484222325ull, b = 0x9e3779b97f4a7c15ull;
    const auto mix = [&](uint64_t value) {
        a = (a ^ value) * 0x100000001b3ull;
        a ^= a >> 29;
        b = (b + value) * 0xbf58476d1ce4e5b9ull;
        b ^= b >> 31;
    };
    for (const Verb verb : path.verbs) mix(static_cast<uint64_t>(verb) + 1);
    for (const Point& point : path.points) {
        const Point at = m.map(point);
        // Points closer than 1/16 pixel look the same.
        mix(static_cast<uint64_t>(static_cast<uint32_t>(std::lround(at.x * 16))) << 32 | static_cast<uint32_t>(std::lround(at.y * 16)));
    }
    key.parts.push_back(a);
    key.parts.push_back(b);
    key.parts.push_back(static_cast<uint64_t>(path.points.size()) << 1 | path.even_odd);
}

CGPathRef cgPath(const Path& path, const Matrix& m) {
    CGMutablePathRef out = CGPathCreateMutable();
    if (m.hasPerspective()) {
        for (const auto& line : path.flatten(0.05f / std::max(0.01f, m.maxScale()))) {
            for (size_t i = 0; i < line.points.size(); ++i) {
                const Point p = m.map(line.points[i]);
                if (i) CGPathAddLineToPoint(out, nullptr, p.x, p.y);
                else CGPathMoveToPoint(out, nullptr, p.x, p.y);
            }
            if (line.closed) CGPathCloseSubpath(out);
        }
        return out;
    }
    const CGAffineTransform t = CGAffineTransformMake(m.v[0], m.v[3], m.v[1], m.v[4], m.v[2], m.v[5]);
    size_t at = 0;
    const auto& p = path.points;
    for (const Verb verb : path.verbs) {
        const bool open = !CGPathIsEmpty(out);
        switch (verb) {
        case Verb::move: CGPathMoveToPoint(out, &t, p[at].x, p[at].y); ++at; break;
        case Verb::line: if (open) CGPathAddLineToPoint(out, &t, p[at].x, p[at].y); ++at; break;
        case Verb::quad: if (open) CGPathAddQuadCurveToPoint(out, &t, p[at].x, p[at].y, p[at + 1].x, p[at + 1].y); at += 2; break;
        case Verb::cubic:
            if (open) CGPathAddCurveToPoint(out, &t, p[at].x, p[at].y, p[at + 1].x, p[at + 1].y, p[at + 2].x, p[at + 2].y);
            at += 3;
            break;
        case Verb::close: if (open) CGPathCloseSubpath(out); break;
        }
    }
    return out;
}

// The outline a stroke covers, in the path's own space first so that the pen follows the transform.
CGPathRef strokedPath(const Path& path, const Matrix& m, const Paint& paint) {
    const float scale = std::max(0.01f, m.maxScale());
    CGPathRef line = cgPath(path, Matrix::Scale(scale, scale)); // Curves are cut finely enough for the size on screen.
    const CGLineCap cap = paint.cap == kImpellerStrokeCapRound ? kCGLineCapRound : paint.cap == kImpellerStrokeCapSquare ? kCGLineCapSquare : kCGLineCapButt;
    const CGLineJoin join = paint.join == kImpellerStrokeJoinRound ? kCGLineJoinRound : paint.join == kImpellerStrokeJoinBevel ? kCGLineJoinBevel : kCGLineJoinMiter;
    const Matrix rest = m * Matrix::Scale(1 / scale, 1 / scale);
    const CGAffineTransform t = CGAffineTransformMake(rest.v[0], rest.v[3], rest.v[1], rest.v[4], rest.v[2], rest.v[5]);
    CGPathRef outline = CGPathCreateCopyByStrokingPath(line, nullptr, std::max(0.01f, paint.width * scale), cap, join, std::max(1.0f, paint.miter));
    CGPathRelease(line);
    CGPathRef placed = CGPathCreateCopyByTransformingPath(outline, &t);
    CGPathRelease(outline);
    return placed;
}

struct Filled { CGPathRef path; bool even_odd; };

// The coverage of all the paths' intersection within `limit` (device pixels).
std::optional<Mask> rasterize(const std::vector<Filled>& paths, const Rect& limit) {
    Rect area = limit;
    for (const auto& item : paths) {
        const CGRect bounds = CGPathGetPathBoundingBox(item.path);
        if (CGRectIsNull(bounds) || !area.intersect(Rect::XYWH(bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height).outset(1, 1))) return std::nullopt;
    }
    const IRect cells = roundOut(area);
    const int width = cells.width(), height = cells.height();
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) return std::nullopt;
    std::vector<uint8_t> bytes(static_cast<size_t>(width) * height);
    CGContextRef context = CGBitmapContextCreate(bytes.data(), width, height, 8, width, nullptr, kCGImageAlphaOnly);
    if (!context) return std::nullopt;
    CGContextTranslateCTM(context, 0, height);
    CGContextScaleCTM(context, 1, -1);
    CGContextTranslateCTM(context, -cells.left, -cells.top);
    for (size_t i = 0; i < paths.size(); ++i) {
        CGContextAddPath(context, paths[i].path);
        if (i + 1 < paths.size()) { if (paths[i].even_odd) CGContextEOClip(context); else CGContextClip(context); }
        else if (paths[i].even_odd) CGContextEOFillPath(context);
        else CGContextFillPath(context);
    }
    CGContextRelease(context);
    Mask mask;
    mask.texture = newTexture(MTLPixelFormatR8Unorm, width, height, false);
    if (!mask.texture) return std::nullopt;
    [mask.texture replaceRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0 withBytes:bytes.data() bytesPerRow:width];
    mask.area = cells.toRect();
    return mask;
}

uint64_t bits(float a, float b) { return static_cast<uint64_t>(static_cast<uint32_t>(std::lround(a * 256))) << 32 | static_cast<uint32_t>(std::lround(b * 256)); }
void keyMatrix(MaskKey& key, const Matrix& m) {
    for (int i = 0; i < 9; ++i) {
        uint32_t raw;
        // Places on the grid closer than 1/16 pixel look the same.
        const float cell = i == 2 || i == 5 ? std::round(m.v[i] * 16) / 16 : m.v[i];
        std::memcpy(&raw, &cell, 4);
        key.parts.push_back(raw);
    }
}

// ---- Glyphs ----------------------------------------------------------------------------------

constexpr int page_size = 2048;
struct Glyph { int page = -1; Rect box; Rect uv; }; // box: from the baseline origin, in raster pixels, y down.
struct Page { id<MTLTexture> texture = nil; int x = 1, y = 1, row = 0; bool color = false; uint64_t used = 0; };
struct FontKey { CTFontRef font; };
struct GlyphKey {
    uint32_t font; CGGlyph glyph; uint16_t shift; uint32_t scale;
    bool operator==(const GlyphKey&) const = default;
};
struct GlyphHash {
    size_t operator()(const GlyphKey& k) const { return (static_cast<size_t>(k.font) * 0x9E3779B97F4A7C15ull) ^ (static_cast<size_t>(k.scale) << 24) ^ (static_cast<size_t>(k.glyph) << 4) ^ k.shift; }
};
struct Atlas {
    std::vector<Page> pages;
    std::unordered_map<GlyphKey, Glyph, GlyphHash> glyphs;
    CFMutableDictionaryRef fonts = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, nullptr); // Equal fonts share a number.
    uint32_t next = 1;
};
Atlas& atlas() { static Atlas value; return value; }

uint32_t fontNumber(CTFontRef font) {
    auto& a = atlas();
    const auto found = reinterpret_cast<uintptr_t>(CFDictionaryGetValue(a.fonts, font));
    if (found) return static_cast<uint32_t>(found);
    CFDictionarySetValue(a.fonts, font, reinterpret_cast<const void*>(static_cast<uintptr_t>(a.next)));
    return a.next++;
}

const Glyph& glyphFor(CTFontRef font, uint32_t number, CGGlyph id, float scale, int shift, bool color) {
    auto& a = atlas();
    const GlyphKey key{number, id, static_cast<uint16_t>(shift), static_cast<uint32_t>(std::lround(scale * 1024))};
    if (const auto it = a.glyphs.find(key); it != a.glyphs.end()) return it->second;
    Glyph made;
    CGRect bounds;
    CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &id, &bounds, 1);
    const float dx = shift / 4.0f;
    const int left = static_cast<int>(std::floor(bounds.origin.x * scale + dx)) - 1, right = static_cast<int>(std::ceil((bounds.origin.x + bounds.size.width) * scale + dx)) + 1;
    const int bottom = static_cast<int>(std::floor(bounds.origin.y * scale)) - 1, top = static_cast<int>(std::ceil((bounds.origin.y + bounds.size.height) * scale)) + 1;
    const int width = right - left, height = top - bottom;
    if (bounds.size.width <= 0 || bounds.size.height <= 0 || width >= page_size - 2 || height >= page_size - 2) return a.glyphs.emplace(key, made).first->second;
    const int depth = color ? 4 : 1;
    std::vector<uint8_t> bytes(static_cast<size_t>(width) * height * depth);
    CGColorSpaceRef space = color ? CGColorSpaceCreateWithName(kCGColorSpaceSRGB) : nullptr;
    CGContextRef context = CGBitmapContextCreate(bytes.data(), width, height, 8, static_cast<size_t>(width) * depth, space,
        color ? static_cast<uint32_t>(kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Little : static_cast<uint32_t>(kCGImageAlphaOnly));
    if (space) CGColorSpaceRelease(space);
    if (!context) return a.glyphs.emplace(key, made).first->second;
    CGContextSetShouldSmoothFonts(context, false); // Grey edges, without the display's thickening.
    CGContextSetShouldSubpixelPositionFonts(context, true);
    CGContextSetShouldSubpixelQuantizeFonts(context, false);
    CGContextTranslateCTM(context, dx - left, -bottom);
    CGContextScaleCTM(context, scale, scale);
    const CGPoint zero = CGPointZero;
    CTFontDrawGlyphs(font, &id, &zero, 1, context);
    CGContextRelease(context);
    size_t index = 0;
    for (; index < a.pages.size(); ++index) {
        auto& page = a.pages[index];
        if (page.color != color) continue;
        if (page.x + width + 1 > page_size) { page.x = 1; page.y += page.row + 1; page.row = 0; }
        if (page.y + height + 1 <= page_size) break;
    }
    if (index == a.pages.size()) {
        Page page;
        page.color = color;
        page.texture = newTexture(color ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatR8Unorm, page_size, page_size, false);
        if (!page.texture) return a.glyphs.emplace(key, made).first->second;
        const std::vector<uint8_t> blank(static_cast<size_t>(page_size) * page_size * depth);
        [page.texture replaceRegion:MTLRegionMake2D(0, 0, page_size, page_size) mipmapLevel:0 withBytes:blank.data() bytesPerRow:page_size * depth];
        a.pages.push_back(page);
    }
    auto& page = a.pages[index];
    [page.texture replaceRegion:MTLRegionMake2D(page.x, page.y, width, height) mipmapLevel:0 withBytes:bytes.data() bytesPerRow:width * depth];
    made.page = static_cast<int>(index);
    made.box = Rect::LTRB(left, -top, right, -bottom).offset(-dx, 0);
    made.uv = Rect::XYWH(page.x, page.y, width, height);
    for (float* v : {&made.uv.left, &made.uv.top, &made.uv.right, &made.uv.bottom}) *v /= page_size;
    page.x += width + 1;
    page.row = std::max(page.row, height);
    return a.glyphs.emplace(key, made).first->second;
}

// ---- Running commands ------------------------------------------------------------------------

struct ClipState {
    Rect rect;                 // Device pixels, upright clips together.
    std::vector<Clip> shapes;  // Computed ones.
    std::vector<std::pair<std::shared_ptr<const Path>, Matrix>> paths; // The rest, as one mask.
    std::optional<Mask> mask;
    bool nothing = false;
};

// The last frame the CRT shader made, while its phosphor glows.
id<MTLTexture> __strong& afterglow() { static id<MTLTexture> value; return value; }

class Run {
public:
    Run(id<MTLCommandBuffer> commands, id<MTLTexture> target, int width, int height) : commands_(commands), width_(width), height_(height) {
        target_ = {target, Rect::XYWH(0, 0, static_cast<float>(width), static_cast<float>(height)), false};
        clip_.rect = target_.area;
    }

    bool go(const std::vector<std::shared_ptr<const Commands>>& chunks) {
        begin(true);
        for (const auto& chunk : chunks) for (const auto& command : *chunk) run(command);
        while (!saved_.empty()) restore();
        end();
        for (auto& [sigma, blurred] : frosted_) give(blurred.texture);
        give(captured_);
        return ok_;
    }

private:
    struct Target { id<MTLTexture> texture; Rect area; bool layer; };
    struct Saved { ClipState clip; bool layer = false, skipped = false; Target under; float opacity = 1; };
    struct Blurred { id<MTLTexture> texture = nil; float scale = 1; Rect region; }; // region: device area; texels are (device - corner) * scale.

    // ---- Passes ----
    void begin(bool clear) {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = target_.texture;
        pass.colorAttachments[0].loadAction = clear ? MTLLoadActionClear : MTLLoadActionLoad;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        encoder_ = [commands_ renderCommandEncoderWithDescriptor:pass];
        if (!encoder_) ok_ = false;
        current_ = nil;
    }
    void end() { [encoder_ endEncoding]; encoder_ = nil; }

    // ---- State ----
    void save() { saved_.push_back({clip_, false, false, {}, 1}); }

    void layer(const Command& c) {
        Rect area = target_.area;
        bool any = !clip_.nothing && area.intersect(clip_.rect);
        if (any && c.bounded) any = area.intersect(mapped(c.matrix, c.rect, target_.area));
        if (any) area = roundOut(area).toRect();
        Saved state{clip_, true, !any, target_, c.value};
        if (any) {
            id<MTLTexture> texture = borrow(static_cast<int>(area.width()), static_cast<int>(area.height()));
            if (!texture) { ok_ = false; state.skipped = true; any = false; }
            else {
                end();
                target_ = {texture, area, true};
                clip_ = {};
                clip_.rect = area;
                begin(true);
            }
        }
        saved_.push_back(std::move(state));
        if (!any) clip_.nothing = true;
    }

    void restore() {
        if (saved_.empty()) return;
        Saved state = std::move(saved_.back());
        saved_.pop_back();
        clip_ = std::move(state.clip);
        if (!state.layer || state.skipped) return;
        end();
        const Target layer = target_;
        target_ = state.under;
        begin(false);
        Uniforms u = base({}, layer.area);
        Paint paint;
        picture(u, layer.texture, layer.area, 1, layer.area);
        u.color = {0, 0, 0, state.opacity};
        draw(u, layer.area, paint, nil, layer.texture, nil);
        give(layer.texture);
    }

    // ---- Clips ----
    void clipShape(const Command& c) {
        if (clip_.nothing) return;
        const Rect area = mapped(c.matrix, c.rect, target_.area);
        if (c.op == Command::Op::clip_rect && upright(c.matrix)) {
            if (!clip_.rect.intersect(area)) clip_.nothing = true;
            return;
        }
        Matrix inverse;
        if (!c.matrix.invert(&inverse) || !clip_.rect.intersect(area.outset(1, 1))) { clip_.nothing = true; return; }
        if (static_cast<int>(clip_.shapes.size()) >= max_clips) {
            clipPath(std::make_shared<const Path>(c.op == Command::Op::clip_rect ? Path::Rect_(c.rect) : Path::RoundRect(c.rect, c.rx, c.ry)), c.matrix);
            return;
        }
        Clip shape{};
        columns(inverse, shape.inverse);
        shape.rect = box4(c.rect);
        if (c.op == Command::Op::clip_round) shape.radii = {c.rx, c.ry, 0, 0};
        clip_.shapes.push_back(shape);
    }
    void clipPath(const std::shared_ptr<const Path>& path, const Matrix& matrix) {
        if (clip_.nothing) return;
        clip_.paths.push_back({path, matrix});
        MaskKey key{{1}};
        for (const auto& [item, m] : clip_.paths) {
            keyPath(key, *item, m);
            if (m.hasPerspective()) keyMatrix(key, m); // Its curves bend between the points.
        }
        const Rect all = target_.layer ? Rect::XYWH(0, 0, static_cast<float>(width_), static_cast<float>(height_)) : target_.area;
        key.parts.push_back(bits(all.width(), all.height()));
        clip_.mask = kept(key, [&]() -> std::optional<Mask> {
            std::vector<Filled> shapes;
            for (const auto& [item, m] : clip_.paths) shapes.push_back({cgPath(*item, m), item->even_odd});
            auto mask = rasterize(shapes, all);
            for (auto& shape : shapes) CGPathRelease(shape.path);
            return mask;
        });
        if (!clip_.mask || !clip_.rect.intersect(clip_.mask->area)) clip_.nothing = true;
    }

    template <class Make> std::optional<Mask> kept(const MaskKey& key, Make make) {
        auto& all = masks();
        if (const auto it = all.find(key); it != all.end()) {
            it->second.used = device().frame;
            return it->second;
        }
        auto mask = make();
        if (!mask) return std::nullopt;
        mask->used = device().frame;
        all[key] = *mask;
        return mask;
    }

    // ---- Drawing ----
    Uniforms base(const Matrix& matrix, const Rect& rect) {
        Uniforms u{};
        Matrix inverse;
        if (!matrix.invert(&inverse)) inverse = {};
        columns(inverse, u.inverse);
        columns({}, u.brush);
        u.rect = box4(rect);
        u.target = {target_.area.left, target_.area.top, static_cast<float>(target_.texture.width), static_cast<float>(target_.texture.height)};
        return u;
    }

    // A texture laid on the device's pixels at `corner`, `scale` texels to a pixel, sampled inside `within`.
    static void picture(Uniforms& u, id<MTLTexture> texture, const Rect& corner, float scale, const Rect& within) {
        const float w = static_cast<float>(texture.width), h = static_cast<float>(texture.height);
        u.kinds.y = 5;
        u.points = {corner.left, corner.top, scale / w, scale / h};
        u.sample = {((within.left - corner.left) * scale + 0.5f) / w, ((within.top - corner.top) * scale + 0.5f) / h,
                    ((within.right - corner.left) * scale - 0.5f) / w, ((within.bottom - corner.top) * scale - 0.5f) / h};
    }

    // The paint's colour, brush and filters; false when there is nothing to draw with.
    bool brush(Uniforms& u, const Paint& paint, __strong id<MTLTexture>& image, __strong id<MTLTexture>& second) {
        u.color = {paint.color.r, paint.color.g, paint.color.b, paint.color.a};
        stops_ = 0;
        program_ = nullptr;
        if (paint.has_color_matrix) {
            u.flags.z |= 2;
            for (int c = 0; c < 5; ++c)
                u.matrix[c] = {paint.color_matrix[c], paint.color_matrix[5 + c], paint.color_matrix[10 + c], paint.color_matrix[15 + c]};
        }
        if (!paint.shader) return true;
        const Shader& s = *paint.shader;
        if (s.kind == Shader::Kind::program) {
            u.kinds.y = 6 + static_cast<int>(s.program);
            if (s.samplers.empty() || !s.samplers[0]) return false;
            image = native(s.samplers[0]->texture());
            if (s.samplers.size() > 1 && s.samplers[1]) second = native(s.samplers[1]->texture());
            program_ = &s.uniforms;
            return image != nil;
        }
        Matrix inverse;
        if (!s.local.invert(&inverse)) return false;
        columns(inverse, u.brush);
        u.kinds.z = s.tile_x;
        u.kinds.w = s.tile_y;
        if (s.kind == Shader::Kind::image) {
            image = s.image ? native(s.image->texture()) : nil;
            if (!image) return false;
            const float w = static_cast<float>(s.image->width()), h = static_cast<float>(s.image->height());
            u.kinds.y = 4;
            u.image = {1 / w, 1 / h, w, h};
            u.sample = {0.5f, 0.5f, w - 0.5f, h - 0.5f};
            if (s.nearest) u.flags.z |= 1;
            return true;
        }
        if (s.colors.empty()) return false;
        u.kinds.y = s.kind == Shader::Kind::linear ? 1 : s.kind == Shader::Kind::radial ? 2 : 3;
        u.points = {s.p0.x, s.p0.y, s.p1.x, s.p1.y};
        stops_ = static_cast<int>(std::min<size_t>(s.colors.size(), max_stops));
        u.radii = {s.r0, s.r1, static_cast<float>(stops_), 0};
        if (!s.premultiplied) u.flags.z |= 4;
        for (int i = 0; i < stops_; ++i) {
            const Color& c = s.colors[i];
            stop_[i] = {{c.r, c.g, c.b, c.a}, {i < static_cast<int>(s.positions.size()) ? s.positions[i] : 1, 0, 0, 0}};
        }
        return true;
    }

    void clips(Uniforms& u) {
        u.clip_rect = box4(clip_.rect);
        u.flags.x = static_cast<int>(clip_.shapes.size());
        for (size_t i = 0; i < clip_.shapes.size(); ++i) u.clips[i] = clip_.shapes[i];
        if (clip_.mask) {
            u.flags.y = 1;
            u.clip_mask[0] = {clip_.mask->area.left, clip_.mask->area.top, 1 / clip_.mask->area.width(), 1 / clip_.mask->area.height()};
        }
    }

    void emit(Uniforms& u, ImpellerBlendMode blend, id<MTLTexture> mask, id<MTLTexture> image, id<MTLTexture> second, const Vertex* vertices, size_t count) {
        auto& p = pipelines();
        u.flags.w = blend;
        id<MTLRenderPipelineState> state = blend == kImpellerBlendModeSourceOver ? p.over : p.blend ? p.blend : fixedBlend(blend);
        if (state != current_) { [encoder_ setRenderPipelineState:state]; current_ = state; }
        const NSUInteger bytes = count * sizeof(Vertex);
        if (bytes <= 4096) [encoder_ setVertexBytes:vertices length:bytes atIndex:0];
        else [encoder_ setVertexBuffer:[device().device newBufferWithBytes:vertices length:bytes options:MTLResourceStorageModeShared] offset:0 atIndex:0];
        [encoder_ setVertexBytes:&u length:sizeof(u) atIndex:1];
        [encoder_ setFragmentBytes:&u length:sizeof(u) atIndex:1];
        const Stop none{};
        [encoder_ setFragmentBytes:stops_ ? stop_ : &none length:sizeof(Stop) * std::max(1, stops_) atIndex:2];
        float values[32] = {};
        if (program_) std::copy_n(program_->begin(), std::min<size_t>(32, program_->size()), values);
        [encoder_ setFragmentBytes:values length:sizeof(values) atIndex:3];
        [encoder_ setFragmentTexture:mask ? mask : p.white atIndex:0];
        [encoder_ setFragmentTexture:image ? image : p.white atIndex:1];
        [encoder_ setFragmentTexture:clip_.mask ? clip_.mask->texture : p.white atIndex:2];
        [encoder_ setFragmentTexture:p.white atIndex:3];
        [encoder_ setFragmentTexture:second ? second : p.white atIndex:4];
        [encoder_ drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:count];
    }

    void draw(Uniforms& u, const Rect& device_area, const Paint& paint, id<MTLTexture> mask, id<MTLTexture> image, id<MTLTexture> second) {
        if (clip_.nothing || !encoder_) return;
        Rect area = device_area.outset(1, 1);
        if (!area.intersect(clip_.rect.outset(1, 1)) || !area.intersect(target_.area)) return;
        clips(u);
        const Vertex v[6] = {{area.left, area.top}, {area.right, area.top}, {area.left, area.bottom}, {area.right, area.top}, {area.right, area.bottom}, {area.left, area.bottom}};
        emit(u, paint.blend, mask, image, second, v, 6);
    }

    // What `shape` draws, blurred: into a layer of its own, then over the target.
    template <class Shape> bool blurred(const Command& c, const Rect& device_area, Shape shape) {
        if (!(c.paint.blur_sigma > 0)) return false;
        if (clip_.nothing || !encoder_) return true;
        const float sigma = c.paint.blur_sigma * c.matrix.maxScale();
        const bool open = c.paint.blur_tile == kImpellerTileModeDecal;
        const float reach = std::ceil(sigma * 3) + 1;
        Rect area = device_area, near = clip_.rect.outset(reach, reach);
        if (open) area = area.outset(reach, reach);
        if (!area.intersect(near)) return true;
        area = roundOut(area).toRect();
        id<MTLTexture> texture = borrow(static_cast<int>(area.width()), static_cast<int>(area.height()));
        if (!texture) { ok_ = false; return true; }
        end();
        const Target under = target_;
        const ClipState clip = clip_;
        target_ = {texture, area, true};
        clip_ = {};
        clip_.rect = area;
        begin(true);
        Command plain = c;
        plain.paint.blur_sigma = 0;
        plain.paint.blend = kImpellerBlendModeSourceOver;
        shape(plain);
        end();
        Blurred soft = blur(texture, area, area, sigma, open);
        give(texture);
        target_ = under;
        clip_ = clip;
        begin(false);
        if (!soft.texture) return true;
        Uniforms u = base({}, area);
        picture(u, soft.texture, area, soft.scale, area);
        u.kinds.x = open ? 0 : 1;
        u.color = {0, 0, 0, 1};
        Paint over;
        over.blend = c.paint.blend;
        stops_ = 0;
        program_ = nullptr;
        draw(u, area, over, nil, soft.texture, nil);
        give(soft.texture);
        return true;
    }

    void pass(id<MTLRenderPipelineState> state, id<MTLTexture> from, id<MTLTexture> to, const Blur& values, int width, int height) {
        MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        descriptor.colorAttachments[0].texture = to;
        descriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = [commands_ renderCommandEncoderWithDescriptor:descriptor];
        [encoder setRenderPipelineState:state];
        [encoder setScissorRect:MTLScissorRect{0, 0, std::min<NSUInteger>(width, to.width), std::min<NSUInteger>(height, to.height)}];
        [encoder setFragmentBytes:&values length:sizeof(values) atIndex:0];
        [encoder setFragmentTexture:from atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }

    // `region` (device pixels, on whole pixels) of a texture whose corner is at `corner`, blurred. No pass may be open.
    // Wide blurs work on a reduced copy: below 4 pixels of sigma nothing of the reduction is visible.
    Blurred blur(id<MTLTexture> source, const Rect& corner, const Rect& region, float sigma, bool open) {
        Blurred out;
        out.region = region;
        const float ox = region.left - corner.left, oy = region.top - corner.top;
        int width = static_cast<int>(region.width()), height = static_cast<int>(region.height());
        id<MTLTexture> current = source;
        simd_float4 within{ox, oy, ox + width, oy + height}, offset{ox, oy, 0, 0};
        bool own = false;
        while (sigma > 4 && width > 8 && height > 8) {
            const int w = (width + 1) / 2, h = (height + 1) / 2;
            id<MTLTexture> half = borrow(w, h);
            if (!half) break;
            Blur values{within, {}, {offset.x * 0.5f, offset.y * 0.5f, 0, 0}};
            pass(pipelines().halve, current, half, values, w, h);
            if (own) give(current);
            current = half;
            own = true;
            width = w; height = h;
            within = {0, 0, static_cast<float>(w), static_cast<float>(h)};
            offset = {};
            sigma *= 0.5f;
            out.scale *= 0.5f;
        }
        for (int axis = 0; axis < 2; ++axis) {
            id<MTLTexture> next = borrow(width, height);
            if (!next) break;
            Blur values{within, {axis ? 0.0f : 1.0f, axis ? 1.0f : 0.0f, std::max(0.3f, sigma), open ? 1.0f : 0.0f}, offset};
            pass(pipelines().gauss, current, next, values, width, height);
            if (own) give(current);
            current = next;
            own = true;
            within = {0, 0, static_cast<float>(width), static_cast<float>(height)};
            offset = {};
        }
        out.texture = own ? current : nil;
        return out;
    }

    void shape(const Command& c) {
        const float grow = c.paint.stroke ? c.paint.width * 0.5f : 0;
        const Rect area = mapped(c.matrix, c.rect.outset(grow, grow), target_.area);
        if (blurred(c, area, [&](const Command& plain) { shape(plain); })) return;
        if (c.rect.empty() && !grow) return;
        Uniforms u = base(c.matrix, c.rect);
        u.kinds.x = c.op == Command::Op::rect ? 1 : 2;
        u.shape = {c.rx, c.ry, c.paint.stroke ? c.paint.width : 0, 0};
        id<MTLTexture> image = nil, second = nil;
        if (brush(u, c.paint, image, second)) draw(u, area, c.paint, nil, image, second);
    }

    void path(const Command& c) {
        const float grow = c.paint.stroke ? c.paint.width * std::max(1.0f, c.paint.join == kImpellerStrokeJoinMiter ? c.paint.miter : 1.0f) : 0;
        if (blurred(c, mapped(c.matrix, c.path->bounds().outset(grow, grow), target_.area), [&](const Command& plain) { path(plain); })) return;
        if (clip_.nothing) return;
        if (c.path->points.empty()) return;
        MaskKey key{{2}};
        // Whole pixels moved: the same mask elsewhere.
        Matrix placed = c.matrix;
        float dx = 0, dy = 0;
        if (!placed.hasPerspective()) {
            const Point corner = placed.map(c.path->points.front());
            dx = std::floor(corner.x); dy = std::floor(corner.y);
            // Quarters of a pixel, like the letters: a list gliding by draws from the same few masks.
            placed.v[2] += std::round((corner.x - dx) * 4) / 4 - corner.x;
            placed.v[5] += std::round((corner.y - dy) * 4) / 4 - corner.y;
        }
        keyPath(key, *c.path, placed);
        if (c.paint.stroke || placed.hasPerspective()) { // The pen follows the transform.
            Matrix turned = placed;
            if (!placed.hasPerspective()) turned.v[2] = turned.v[5] = 0;
            keyMatrix(key, turned);
        }
        if (c.paint.stroke) {
            key.parts.push_back(bits(c.paint.width, c.paint.miter));
            key.parts.push_back(static_cast<uint64_t>(c.paint.cap) << 8 | c.paint.join);
        }
        CGPathRef outline = nullptr;
        const auto make = [&](const Rect& limit) -> std::optional<Mask> {
            if (!outline) outline = c.paint.stroke ? strokedPath(*c.path, placed, c.paint) : cgPath(*c.path, placed);
            return rasterize({{outline, !c.paint.stroke && c.path->even_odd}}, limit);
        };
        // Larger than the screen (a wave, a zoomed shape): only the part inside, not kept.
        const Rect screen = Rect::XYWH(0, 0, static_cast<float>(width_), static_cast<float>(height_)).offset(-dx, -dy);
        const Rect whole = mapped(placed, c.path->bounds().outset(grow, grow), screen);
        std::optional<Mask> mask;
        if (whole.width() <= width_ * 1.5f && whole.height() <= height_ * 1.5f) mask = kept(key, [&] { return make(whole.outset(2, 2)); });
        else mask = make(screen.outset(2, 2));
        if (outline) CGPathRelease(outline);
        if (!mask) return;
        const Rect area = mask->area.offset(dx, dy);
        Uniforms u = base(c.matrix, c.path->bounds());
        u.kinds.x = 3;
        u.mask = {area.left, area.top, 1 / area.width(), 1 / area.height()};
        id<MTLTexture> image = nil, second = nil;
        if (brush(u, c.paint, image, second)) draw(u, area.outset(-1, -1), c.paint, mask->texture, image, second);
    }

    void image(const Command& c) {
        const Rect area = mapped(c.matrix, c.rect, target_.area);
        if (blurred(c, area, [&](const Command& plain) { image(plain); })) return;
        id<MTLTexture> texture = native(c.image->texture()), none = nil, other = nil;
        if (!texture) { ok_ = false; return; }
        Uniforms u = base(c.matrix, c.rect);
        brush(u, c.paint, none, other);
        Matrix inverse;
        if (!Matrix::RectToRect(c.source, c.rect).invert(&inverse)) return;
        columns(inverse, u.brush);
        const float w = static_cast<float>(c.image->width()), h = static_cast<float>(c.image->height());
        u.kinds = {1, 4, 0, 0};
        u.image = {1 / w, 1 / h, w, h};
        const float inset = c.nearest ? 0.0f : 0.5f;
        u.sample = {std::min(c.source.left + inset, c.source.right - inset), std::min(c.source.top + inset, c.source.bottom - inset),
                    std::max(c.source.right - inset, c.source.left + inset), std::max(c.source.bottom - inset, c.source.top + inset)};
        if (c.nearest) u.flags.z |= 1;
        draw(u, area, c.paint, nil, texture, nil);
    }

    void text(const Command& c) {
        if (clip_.nothing || !encoder_) return;
        const auto& data = *c.text;
        const Matrix m = c.matrix * Matrix::Translate(c.rect.left, c.rect.top);
        const bool flat = upright(m) && std::abs(m.v[0] - m.v[4]) < 1e-4f;
        const float wanted = flat ? m.v[0] : std::max(0.01f, m.maxScale());
        for (const auto& run : data.runs) {
            const float em = static_cast<float>(CTFontGetSize(run.font));
            Paint paint = data.inks[run.style];
            paint.stroke = false;
            if (em * wanted > 220 && !run.color) { large(c, run, m, paint); continue; }
            // Many sizes in between while something grows: steps no eye tells apart keep the atlas small.
            const float scale = std::min(wanted, 512 / std::max(1.0f, em));
            const uint32_t number = fontNumber(run.font);
            std::map<int, std::vector<Vertex>> batches;
            for (size_t i = 0; i < run.glyphs.size(); ++i) {
                Point at = run.at[i];
                int shift = 0;
                Point origin{};
                if (flat && scale == wanted) {
                    origin = m.map(at);
                    const float fine = std::floor(origin.x * 4 + 0.5f) / 4, whole = std::floor(fine);
                    shift = static_cast<int>(std::lround((fine - whole) * 4)) & 3;
                    origin = {fine, std::round(origin.y)};
                    if (origin.x < clip_.rect.left - em * scale * 4 || origin.x > clip_.rect.right + em * scale * 2 ||
                        origin.y < clip_.rect.top - em * scale * 2 || origin.y > clip_.rect.bottom + em * scale * 3) continue;
                }
                const Glyph& g = glyphFor(run.font, number, run.glyphs[i], scale, shift, run.color);
                if (g.page < 0) continue;
                Point corner[4];
                if (flat && scale == wanted) {
                    const Rect b = g.box.offset(origin.x, origin.y);
                    corner[0] = {b.left, b.top}; corner[1] = {b.right, b.top}; corner[2] = {b.right, b.bottom}; corner[3] = {b.left, b.bottom};
                } else {
                    const Rect b{at.x + g.box.left / scale, at.y + g.box.top / scale, at.x + g.box.right / scale, at.y + g.box.bottom / scale};
                    corner[0] = m.map({b.left, b.top}); corner[1] = m.map({b.right, b.top}); corner[2] = m.map({b.right, b.bottom}); corner[3] = m.map({b.left, b.bottom});
                }
                const Vertex v[4] = {{corner[0].x, corner[0].y, g.uv.left, g.uv.top}, {corner[1].x, corner[1].y, g.uv.right, g.uv.top},
                                     {corner[2].x, corner[2].y, g.uv.right, g.uv.bottom}, {corner[3].x, corner[3].y, g.uv.left, g.uv.bottom}};
                auto& batch = batches[g.page];
                for (const int k : {0, 1, 3, 1, 2, 3}) batch.push_back(v[k]);
                atlas().pages[g.page].used = device().frame;
            }
            Uniforms u = base(c.matrix, {});
            id<MTLTexture> image = nil, second = nil;
            if (!brush(u, paint, image, second)) continue;
            u.kinds.x = run.color ? 5 : 4;
            clips(u);
            for (auto& [page, vertices] : batches) emit(u, paint.blend, atlas().pages[page].texture, image, second, vertices.data(), vertices.size());
        }
        for (const auto& rule : data.rules) {
            Command line;
            line.op = Command::Op::rect;
            line.matrix = c.matrix;
            line.rect = rule.rect.offset(c.rect.left, c.rect.top);
            line.paint = data.inks[rule.style];
            line.paint.stroke = false;
            shape(line);
        }
    }

    // Glyphs taller than a hand: their outlines.
    void large(const Command& c, const GlyphRun& run, const Matrix& m, const Paint& paint) {
        const CGAffineTransform down = CGAffineTransformMakeScale(1, -1);
        for (size_t i = 0; i < run.glyphs.size(); ++i) {
            CGPathRef glyph = CTFontCreatePathForGlyph(run.font, run.glyphs[i], &down);
            if (!glyph) continue;
            const Matrix at = m * Matrix::Translate(run.at[i].x, run.at[i].y);
            const CGAffineTransform t = CGAffineTransformMake(at.v[0], at.v[3], at.v[1], at.v[4], at.v[2], at.v[5]);
            CGPathRef placed = CGPathCreateCopyByTransformingPath(glyph, &t);
            CGPathRelease(glyph);
            MaskKey key{{3, fontNumber(run.font), run.glyphs[i]}};
            keyMatrix(key, at);
            const auto mask = kept(key, [&] { return rasterize({{placed, false}}, Rect::XYWH(0, 0, static_cast<float>(width_), static_cast<float>(height_)).outset(2, 2)); });
            CGPathRelease(placed);
            if (!mask) continue;
            Uniforms u = base(c.matrix, {});
            u.kinds.x = 3;
            u.mask = {mask->area.left, mask->area.top, 1 / mask->area.width(), 1 / mask->area.height()};
            id<MTLTexture> image = nil, second = nil;
            if (brush(u, paint, image, second)) draw(u, mask->area.outset(-1, -1), paint, mask->texture, image, second);
        }
    }

    void fill(const Command& c) {
        if (blurred(c, target_.area, [&](const Command& plain) { fill(plain); })) return;
        Uniforms u = base(c.matrix, {});
        id<MTLTexture> image = nil, second = nil;
        if (brush(u, c.paint, image, second)) draw(u, target_.area, c.paint, nil, image, second);
    }

    void capture() {
        for (auto& [sigma, soft] : frosted_) give(soft.texture);
        frosted_.clear();
        give(captured_);
        captured_ = borrow(static_cast<int>(target_.area.width()), static_cast<int>(target_.area.height()));
        captured_area_ = target_.area;
        if (!captured_) return;
        end();
        copy(target_.texture, captured_, static_cast<int>(captured_area_.width()), static_cast<int>(captured_area_.height()));
        begin(false);
    }

    void frost(const Command& c) {
        if (!captured_ || clip_.nothing) return;
        auto it = frosted_.find(c.value);
        if (it == frosted_.end()) {
            end();
            Blurred soft = blur(captured_, captured_area_, captured_area_, c.value, false);
            begin(false);
            if (!soft.texture) return;
            it = frosted_.emplace(c.value, soft).first;
        }
        Uniforms u = base({}, c.rect);
        picture(u, it->second.texture, captured_area_, it->second.scale, captured_area_);
        u.kinds.x = 1;
        u.color = {0, 0, 0, c.paint.color.a};
        Paint over;
        stops_ = 0;
        program_ = nullptr;
        draw(u, c.rect, over, nil, it->second.texture, nil);
    }

    // The finished frame through the CRT shader. With the phosphor the result is kept for the next frame.
    void screen(const Command& c) {
        if (!pipelines().crt || !c.constants) return;
        auto constants = *c.constants;
        const int width = static_cast<int>(target_.area.width()), height = static_cast<int>(target_.area.height());
        id<MTLTexture> scene = borrow(width, height);
        if (!scene) return;
        auto& kept = afterglow();
        const bool phosphor = constants[12] > 0;
        if (kept && (!phosphor || static_cast<int>(kept.width) != width || static_cast<int>(kept.height) != height)) kept = nil;
        if (!kept) constants[13] = 0;
        end();
        copy(target_.texture, scene, width, height);
        begin(true);
        [encoder_ setRenderPipelineState:pipelines().crt];
        [encoder_ setFragmentBytes:constants.data() length:sizeof(constants) atIndex:0];
        [encoder_ setFragmentTexture:scene atIndex:0];
        [encoder_ setFragmentTexture:kept ? kept : scene atIndex:1];
        [encoder_ drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        end();
        if (phosphor) {
            if (!kept) kept = newTexture(MTLPixelFormatBGRA8Unorm, width, height, false);
            if (kept) copy(target_.texture, kept, width, height);
        }
        give(scene);
        begin(false);
    }
    void copy(id<MTLTexture> from, id<MTLTexture> to, int width, int height) {
        id<MTLBlitCommandEncoder> blit = [commands_ blitCommandEncoder];
        [blit copyFromTexture:from sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(static_cast<NSUInteger>(width), static_cast<NSUInteger>(height), 1)
                    toTexture:to destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];
    }

    void run(const Command& c) {
        switch (c.op) {
        case Command::Op::save: this->save(); break;
        case Command::Op::layer: this->layer(c); break;
        case Command::Op::restore: this->restore(); break;
        case Command::Op::clip_rect: case Command::Op::clip_round: this->clipShape(c); break;
        case Command::Op::clip_path: this->clipPath(c.path, c.matrix); break;
        case Command::Op::paint: this->fill(c); break;
        case Command::Op::rect: case Command::Op::round_rect: this->shape(c); break;
        case Command::Op::path: this->path(c); break;
        case Command::Op::image: this->image(c); break;
        case Command::Op::text: this->text(c); break;
        case Command::Op::capture: this->capture(); break;
        case Command::Op::frost: this->frost(c); break;
        case Command::Op::screen: this->screen(c); break;
        }
    }

    id<MTLCommandBuffer> commands_;
    id<MTLRenderCommandEncoder> encoder_ = nil;
    id<MTLRenderPipelineState> current_ = nil;
    Target target_{};
    ClipState clip_;
    std::vector<Saved> saved_;
    int width_, height_;
    bool ok_ = true;
    Stop stop_[max_stops];
    int stops_ = 0;
    const std::vector<float>* program_ = nullptr;
    id<MTLTexture> captured_ = nil;
    Rect captured_area_;
    std::map<float, Blurred> frosted_;
};
} // namespace

bool render(id<MTLCommandBuffer> commands, id<MTLTexture> target, int width, int height, const std::vector<std::shared_ptr<const Commands>>& chunks) {
    if (!ready() || !target) return false;
    return Run(commands, target, width, height).go(chunks);
}

// Between frames: what no recent frame used goes, and a crowded atlas starts again.
void rendererFrameEnded() {
    const uint64_t frame = device().frame;
    std::erase_if(pool(), [&](const Pooled& item) { return item.used + 90 < frame; });
    if (frame % 15 == 0) std::erase_if(masks(), [&](const auto& item) { return item.second.used + 180 < frame; });
    // Something grew or turned through many shapes: the oldest go first, those of the frame just drawn stay.
    size_t bytes = 0;
    for (const auto& [key, mask] : masks()) bytes += maskBytes(mask);
    if (bytes > mask_budget) {
        std::vector<std::map<MaskKey, Mask>::iterator> old;
        for (auto it = masks().begin(); it != masks().end(); ++it) if (it->second.used + 1 < frame) old.push_back(it);
        std::sort(old.begin(), old.end(), [](const auto& a, const auto& b) { return a->second.used < b->second.used; });
        for (const auto& it : old) {
            if (bytes <= mask_budget * 3 / 4) break;
            bytes -= maskBytes(it->second);
            masks().erase(it);
        }
    }
    if (auto& a = atlas(); a.pages.size() > 6) { a.pages.clear(); a.glyphs.clear(); }
}

void rendererReset() {
    afterglow() = nil;
    pool().clear();
    masks().clear();
    atlas().pages.clear();
    atlas().glyphs.clear();
    pipelines() = {};
}
} // namespace lm_impeller
