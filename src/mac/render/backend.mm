// The Metal device and the windows' frames. SDL owns the windows and gives each a Metal layer.
#include "box.hpp"
#include "internal.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>
#import <AppKit/AppKit.h>

#include <cstdio>
#include <cstdlib>
#include <thread>
#include <unordered_map>

namespace lm_impeller {
namespace {
struct Window {
    std::shared_ptr<Canvas> canvas;
    SDL_MetalView view = nullptr;
    CAMetalLayer* layer = nil;
    bool offscreen = false; // No screen (tests with SDL's dummy driver): drawn and dropped.
};
std::unordered_map<SDL_Window*, Window> windows;
std::thread::id owner;
dispatch_semaphore_t in_flight = nullptr;

bool open() {
    auto& d = device();
    if (d.device) return true;
    d.device = MTLCreateSystemDefaultDevice();
    if (!d.device) d.device = MTLCopyAllDevices().firstObject; // A session without a display.
    if (!d.device) return false;
    d.queue = [d.device newCommandQueue];
    d.reads_target = [d.device supportsFamily:MTLGPUFamilyApple1];
    d.unified = d.device.hasUnifiedMemory;
    owner = std::this_thread::get_id();
    if (!in_flight) in_flight = dispatch_semaphore_create(3);
    std::fprintf(stderr, "launchme gpu: Metal: %s\n", d.device.name.UTF8String);
    return true;
}
} // namespace

Device& device() { static Device value; return value; }

id<MTLTexture> newTexture(MTLPixelFormat format, int width, int height, bool target, bool mipmaps) {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:mipmaps];
    descriptor.storageMode = device().unified ? MTLStorageModeShared : MTLStorageModeManaged;
    descriptor.usage = MTLTextureUsageShaderRead | (target ? MTLTextureUsageRenderTarget : 0);
    return [device().device newTextureWithDescriptor:descriptor];
}

ImpellerContext context() { return nullptr; }
bool active() { return device().device && owner == std::this_thread::get_id(); }
bool tryVulkan(bool) { return false; }
bool tryOpenGl() { return false; }
bool tryHeadless() { return open(); }
bool bgraNative() { return true; }
ImpellerFragmentProgram program(Program) { return nullptr; } // The effects are part of the renderer's shader.

std::shared_ptr<Canvas> beginFrame(SDL_Window* window, int width, int height) {
    if (!active() || !window || width <= 0 || height <= 0 || width > 16384 || height > 16384) return nullptr;
    auto& w = windows[window];
    w.canvas.reset();
    ++device().frame;
    if (!w.layer && !w.offscreen) {
        w.view = SDL_Metal_CreateView(window);
        w.layer = w.view ? (__bridge CAMetalLayer*)SDL_Metal_GetLayer(w.view) : nil;
        if (w.layer) {
            w.layer.device = device().device;
            w.layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
            w.layer.framebufferOnly = NO; // Panels blur what is under them.
            w.layer.presentsWithTransaction = NO;
            const char* vsync = std::getenv("LAUNCHME_VSYNC");
            w.layer.displaySyncEnabled = !(vsync && vsync[0] == '0');
            CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
            w.layer.colorspace = space;
            CGColorSpaceRelease(space);
        } else {
            w.offscreen = true;
        }
    }
    w.canvas = std::make_shared<Canvas>(width, height);
    return w.canvas;
}

bool present(SDL_Window* window) {
    const auto it = windows.find(window);
    if (!active() || it == windows.end() || !it->second.canvas) return false;
    auto& w = it->second;
    const auto list = w.canvas->finish();
    if (!list) { std::fprintf(stderr, "launchme gpu: frame recording failed\n"); return false; }
    auto& d = device();
    @autoreleasepool {
        const int width = w.canvas->width(), height = w.canvas->height();
        id<CAMetalDrawable> drawable = nil;
        id<MTLTexture> target = nil;
        if (w.layer) {
            if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) return true;
            const CGSize size = CGSizeMake(width, height);
            if (!CGSizeEqualToSize(w.layer.drawableSize, size)) w.layer.drawableSize = size;
            drawable = [w.layer nextDrawable];
            if (!drawable) return true; // Nothing of the window is on a screen.
            target = drawable.texture;
        } else {
            target = newTexture(MTLPixelFormatBGRA8Unorm, width, height, true);
        }
        dispatch_semaphore_wait(in_flight, DISPATCH_TIME_FOREVER);
        id<MTLCommandBuffer> commands = [d.queue commandBuffer];
        const bool drawn = render(commands, target, width, height, list->chunks);
        dispatch_semaphore_t gate = in_flight;
        [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if (done.error) std::fprintf(stderr, "launchme gpu: %s\n", done.error.localizedDescription.UTF8String);
            dispatch_semaphore_signal(gate);
        }];
        if (drawable) [commands presentDrawable:drawable];
        [commands commit];
        d.last = commands;
        rendererFrameEnded();
        return drawn;
    }
}

void releaseWindow(SDL_Window* window) {
    const auto it = windows.find(window);
    if (it == windows.end()) return;
    it->second.layer = nil;
    if (it->second.view) SDL_Metal_DestroyView(it->second.view);
    windows.erase(it);
}

void shutdown() {
    auto& d = device();
    [d.last waitUntilCompleted];
    while (!windows.empty()) releaseWindow(windows.begin()->first);
    releaseAllImages();
    rendererReset();
    boxReset();
    d.last = nil;
    d.queue = nil;
    d.device = nil;
}
} // namespace lm_impeller
