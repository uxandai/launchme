#pragma once
// Private to src/mac/render: the Metal device, the recorded commands and the renderer that runs them.
#include "../../linux/impeller/kernel.hpp"

#import <CoreText/CoreText.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <array>
#include <memory>
#include <vector>

namespace lm_impeller {
// `id` names something else inside Image.
using MetalTexture = id<MTLTexture>;
using MetalBuffer = id<MTLBuffer>;
using MetalCommands = id<MTLCommandBuffer>;
using MetalBlit = id<MTLBlitCommandEncoder>;

// ---- Device (backend.mm) ---------------------------------------------------------------------
struct Device {
    id<MTLDevice> device = nil;
    id<MTLCommandQueue> queue = nil;
    id<MTLCommandBuffer> last = nil;  // The newest work handed to the GPU; read-backs wait for it.
    bool reads_target = false;        // Shaders may read the pixel they draw on (Apple GPUs).
    bool unified = true;
    uint64_t frame = 0;
};
Device& device();
id<MTLTexture> newTexture(MTLPixelFormat format, int width, int height, bool target, bool mipmaps = false);
inline id<MTLTexture> native(ImpellerTexture texture) { return (__bridge id<MTLTexture>)reinterpret_cast<void*>(texture); }

// ---- Text (typography.mm) --------------------------------------------------------------------
struct GlyphRun {
    CTFontRef font = nullptr; // Owned by the paragraph.
    std::vector<CGGlyph> glyphs;
    std::vector<Point> at;    // Baseline origins from the paragraph's corner, y down.
    size_t style = 0;
    bool color = false;
};
struct TextLine {
    LineInfo info;
    float top = 0;
    CTLineRef line = nullptr;
    float x = 0; // Where the line's own zero is.
};
struct ParagraphData {
    ~ParagraphData();
    std::vector<GlyphRun> runs;
    std::vector<TextLine> lines;
    std::vector<Paint> inks;
    struct Rule { Rect rect; size_t style; };
    std::vector<Rule> rules; // Underlines.
    std::u16string text;
    float height = 0, longest = 0;
};

// ---- Commands (canvas.mm) --------------------------------------------------------------------
struct Command {
    enum class Op : uint8_t { save, layer, restore, clip_rect, clip_round, clip_path, paint, rect, round_rect, path, image, text, capture, frost, screen };
    Op op = Op::save;
    Matrix matrix;
    Rect rect, source;
    float rx = 0, ry = 0, value = 0; // value: a layer's opacity, frost's sigma.
    bool bounded = false, nearest = false;
    Paint paint;
    std::shared_ptr<const Path> path;
    std::shared_ptr<Image> image;
    std::shared_ptr<const ParagraphData> text;
    std::shared_ptr<const std::array<float, 16>> constants; // The CRT shader's.
};
using Commands = std::vector<Command>;

// ---- Renderer (renderer.mm) ------------------------------------------------------------------
// Runs the commands into `target` (`width` x `height` of it); false when the GPU refused.
bool render(id<MTLCommandBuffer> commands, id<MTLTexture> target, int width, int height, const std::vector<std::shared_ptr<const Commands>>& chunks);
void rendererFrameEnded();
void rendererReset();
void releaseAllImages();
} // namespace lm_impeller

struct ImpellerDisplayList_ {
    int references = 1;
    int width = 0, height = 0;
    std::vector<std::shared_ptr<const lm_impeller::Commands>> chunks;
};
struct ImpellerDisplayListBuilder_ {
    std::vector<std::shared_ptr<const lm_impeller::Commands>> before;
    lm_impeller::Commands commands;
};
struct ImpellerParagraph_ {
    std::shared_ptr<const lm_impeller::ParagraphData> data;
};
