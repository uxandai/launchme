// A game's box in 3D (src/ui/box3d_model.hpp) on Metal: four samples a pixel, a depth of its own, and the picture back as
// an Image the canvas draws like any other.
#include "box.hpp"
#include "internal.hpp"
#include "../../ui/box3d_shader.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace lm_impeller {
namespace {
struct Studio {
    bool tried = false;
    id<MTLRenderPipelineState> pipeline = nil;
    id<MTLDepthStencilState> depth = nil;
};
struct Slot {
    id<MTLTexture> film = nil, faces[3] = {nil, nil, nil}, samples = nil, depths = nil;
    id<MTLBuffer> vertices = nil;
    NSUInteger count = 0;
    box3d::Pose shaped, posed;
    uint32_t seed = 0;
    uint64_t version = 0;
    std::shared_ptr<Image> last;
};
Studio& studio() { static Studio s; return s; }
std::array<Slot, box_slots>& kept() { static std::array<Slot, box_slots> s; return s; }

bool ready() {
    auto& s = studio();
    if (s.tried) return s.pipeline != nil;
    s.tried = true;
    auto& d = device();
    if (!d.device) return false;
    const std::string source = std::string(box3d::metal_words) + box3d::body + box3d::metal_main;
    NSError* error = nil;
    id<MTLLibrary> library = [d.device newLibraryWithSource:@(source.c_str()) options:nil error:&error];
    if (!library) { std::fprintf(stderr, "launchme box: %s\n", error.localizedDescription.UTF8String); return false; }
    MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction = [library newFunctionWithName:@"box_vs"];
    descriptor.fragmentFunction = [library newFunctionWithName:@"box_ps"];
    descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    descriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    descriptor.rasterSampleCount = 4;
    s.pipeline = [d.device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    MTLDepthStencilDescriptor* depth = [MTLDepthStencilDescriptor new];
    depth.depthCompareFunction = MTLCompareFunctionLessEqual;
    depth.depthWriteEnabled = YES;
    s.depth = [d.device newDepthStencilStateWithDescriptor:depth];
    if (!s.pipeline) std::fprintf(stderr, "launchme box: %s\n", error.localizedDescription.UTF8String);
    return s.pipeline != nil;
}
id<MTLTexture> attachment(MTLPixelFormat format, int width, int height) {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:NO];
    descriptor.textureType = MTLTextureType2DMultisample;
    descriptor.sampleCount = 4;
    descriptor.usage = MTLTextureUsageRenderTarget;
    descriptor.storageMode = MTLStorageModePrivate;
    return [device().device newTextureWithDescriptor:descriptor];
}
}

void boxReset() { studio() = {}; kept() = {}; }

std::shared_ptr<Image> drawBox(const box3d::Pose& pose, const std::array<std::shared_ptr<Image>, 3>& faces, uint64_t version, int slot) {
    if (!active() || !ready()) return nullptr;
    const auto frame = box3d::frame(pose);
    const int width = static_cast<int>(frame.width), height = static_cast<int>(frame.height);
    if (width < 8 || height < 8 || width > 8192 || height > 8192) return nullptr;
    auto& s = kept()[static_cast<size_t>(std::clamp(slot, 0, box_slots - 1))];
    if (s.last && s.last->onGpu() && s.version == version && s.posed == pose) return s.last;
    @autoreleasepool {
        auto& d = device();
        if (!s.film || s.seed != pose.seed) {
            const auto pixels = box3d::film(pose.seed);
            s.film = newTexture(MTLPixelFormatBGRA8Unorm, box3d::film_size, box3d::film_size, false, true);
            if (!s.film) return nullptr;
            [s.film replaceRegion:MTLRegionMake2D(0, 0, box3d::film_size, box3d::film_size) mipmapLevel:0 withBytes:pixels.data() bytesPerRow:box3d::film_size * 4];
            id<MTLCommandBuffer> commands = [d.queue commandBuffer];
            id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
            [blit generateMipmapsForTexture:s.film];
            [blit endEncoding];
            [commands commit];
            s.seed = pose.seed;
        }
        if (!s.vertices || !box3d::sameShape(s.shaped, pose)) {
            const auto shape = box3d::shape(pose);
            s.vertices = [d.device newBufferWithBytes:shape.data() length:shape.size() * sizeof(box3d::Vertex) options:MTLResourceStorageModeShared];
            s.count = shape.size();
            s.shaped = pose;
        }
        id<MTLCommandBuffer> commands = [d.queue commandBuffer];
        if (s.version != version || !s.faces[0]) { // Printed anew: copies with smaller levels, so a turned face does not flicker.
            id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
            for (int i = 0; i < 3; ++i) {
                const auto texture = faces[i] ? faces[i]->texture() : nullptr;
                if (!texture) { [blit endEncoding]; return nullptr; }
                id<MTLTexture> from = native(texture);
                if (!s.faces[i] || s.faces[i].width != from.width || s.faces[i].height != from.height)
                    s.faces[i] = newTexture(MTLPixelFormatBGRA8Unorm, static_cast<int>(from.width), static_cast<int>(from.height), false, true);
                if (!s.faces[i]) { [blit endEncoding]; return nullptr; }
                [blit copyFromTexture:from sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(from.width, from.height, 1)
                            toTexture:s.faces[i] destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
                [blit generateMipmapsForTexture:s.faces[i]];
            }
            [blit endEncoding];
        }
        if (!s.samples || s.samples.width != static_cast<NSUInteger>(width) || s.samples.height != static_cast<NSUInteger>(height)) {
            s.samples = attachment(MTLPixelFormatBGRA8Unorm, width, height);
            s.depths = attachment(MTLPixelFormatDepth32Float, width, height);
        }
        id<MTLTexture> out = newTexture(MTLPixelFormatBGRA8Unorm, width, height, true);
        if (!out || !s.samples || !s.depths) return nullptr;
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = s.samples;
        pass.colorAttachments[0].resolveTexture = out;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        pass.depthAttachment.texture = s.depths;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionDontCare;
        pass.depthAttachment.clearDepth = 1;
        id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
        [encoder setRenderPipelineState:studio().pipeline];
        [encoder setDepthStencilState:studio().depth];
        [encoder setCullMode:MTLCullModeNone];
        [encoder setVertexBuffer:s.vertices offset:0 atIndex:0];
        for (int i = 0; i < 3; ++i) [encoder setFragmentTexture:s.faces[i] atIndex:i];
        [encoder setFragmentTexture:s.film atIndex:3];
        for (const bool mirrored : {true, false}) {
            if (mirrored && pose.floor <= 0) continue;
            const auto constants = box3d::constants(pose, frame, mirrored);
            [encoder setVertexBytes:&constants length:sizeof(constants) atIndex:1];
            [encoder setFragmentBytes:&constants length:sizeof(constants) atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:s.count];
        }
        [encoder endEncoding];
        [commands commit];
        d.last = commands;
        s.posed = pose;
        s.version = version;
        s.last = Image::fromTexture(reinterpret_cast<ImpellerTexture>(const_cast<void*>(CFBridgingRetain(out))), width, height);
        return s.last;
    }
}
} // namespace lm_impeller
