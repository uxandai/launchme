// Images on macOS: premultiplied BGRA pixels in memory, a Metal texture (with mipmaps) once they are drawn.
#include "internal.hpp"

#include <atomic>
#include <cstring>
#include <mutex>
#include <set>

namespace lm_impeller {
namespace {
std::atomic<uint64_t> next_id{1};
std::mutex registry_mutex;
std::set<Image*>& registry() { static std::set<Image*> images; return images; }
uint64_t epoch = 1; // Changes when the device goes (textures of an older one are void).

bool sizeOk(int width, int height) { return width > 0 && height > 0 && width <= 16384 && height <= 16384; }
void release(ImpellerTexture texture) { if (texture) CFRelease(reinterpret_cast<CFTypeRef>(texture)); }

void finishMipmaps(id<MTLTexture> texture) {
    if (texture.mipmapLevelCount < 2) return;
    auto& d = device();
    id<MTLCommandBuffer> commands = [d.queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit generateMipmapsForTexture:texture];
    [blit endEncoding];
    [commands commit];
    d.last = commands;
}
} // namespace

struct ImageAccess {
    static void add(Image* image) { std::lock_guard lock(registry_mutex); registry().insert(image); }
    static void remove(Image* image) { std::lock_guard lock(registry_mutex); registry().erase(image); }
};

Image::~Image() {
    ImageAccess::remove(this);
    release(texture_);
}

std::shared_ptr<Image> Image::fromPixels(int width, int height, std::vector<uint8_t> bgra) {
    if (!sizeOk(width, height) || bgra.size() != static_cast<size_t>(width) * height * 4) return nullptr;
    std::shared_ptr<Image> image(new Image);
    image->width_ = width;
    image->height_ = height;
    image->id_ = next_id++;
    image->pixels_ = std::make_shared<const std::vector<uint8_t>>(std::move(bgra));
    ImageAccess::add(image.get());
    return image;
}

std::shared_ptr<Image> Image::fromTexture(ImpellerTexture texture, int width, int height) {
    if (!texture || !sizeOk(width, height)) { release(texture); return nullptr; }
    std::shared_ptr<Image> image(new Image);
    image->width_ = width;
    image->height_ = height;
    image->id_ = next_id++;
    image->texture_ = texture;
    image->rendered_ = true;
    image->epoch_ = epoch;
    ImageAccess::add(image.get());
    return image;
}

bool Image::upsideDown() const { return false; }
bool Image::onGpu() const { return texture_ && epoch_ == epoch; }
size_t Image::gpuBytes() const { return onGpu() ? static_cast<size_t>(width_) * height_ * 4 : 0; }

void Image::dropGpu() {
    if (!texture_ || !pixels_) return; // Only what can be uploaded again.
    release(texture_);
    texture_ = nullptr;
}

std::shared_ptr<const std::vector<uint8_t>> Image::pixels() {
    if (pixels_) return pixels_;
    if (!onGpu() || !active()) return nullptr;
    @autoreleasepool {
        auto& d = device();
        MetalTexture texture = native(texture_);
        if (texture.storageMode == MTLStorageModeManaged) {
            MetalCommands commands = [d.queue commandBuffer];
            MetalBlit blit = [commands blitCommandEncoder];
            [blit synchronizeResource:texture];
            [blit endEncoding];
            [commands commit];
            d.last = commands;
        }
        [d.last waitUntilCompleted];
        std::vector<uint8_t> bytes(static_cast<size_t>(width_) * height_ * 4);
        [texture getBytes:bytes.data() bytesPerRow:static_cast<NSUInteger>(width_) * 4 fromRegion:MTLRegionMake2D(0, 0, width_, height_) mipmapLevel:0];
        pixels_ = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
    }
    return pixels_;
}

ImpellerTexture Image::texture() {
    if (!active()) return nullptr;
    used_ = device().frame;
    if (onGpu()) return texture_;
    release(texture_);
    texture_ = nullptr;
    if (!pixels_) return nullptr;
    @autoreleasepool {
        MetalTexture made = newTexture(MTLPixelFormatBGRA8Unorm, width_, height_, false, width_ >= 32 && height_ >= 32);
        if (!made) return nullptr;
        [made replaceRegion:MTLRegionMake2D(0, 0, width_, height_) mipmapLevel:0 withBytes:pixels_->data() bytesPerRow:static_cast<NSUInteger>(width_) * 4];
        finishMipmaps(made);
        texture_ = reinterpret_cast<ImpellerTexture>(const_cast<void*>(CFBridgingRetain(made)));
    }
    pixels_.reset(); // Read back when someone needs them.
    epoch_ = epoch;
    return texture_;
}

bool Image::replace(const std::vector<uint8_t>& bgra) {
    if (!active() || !onGpu() || rendered_ || used_ == device().frame || bgra.size() != static_cast<size_t>(width_) * height_ * 4) return false;
    // The GPU may still be reading the last frame's picture: new pixels go in after it.
    @autoreleasepool {
        auto& d = device();
        MetalTexture texture = native(texture_);
        MetalBuffer staging = [d.device newBufferWithBytes:bgra.data() length:bgra.size() options:MTLResourceStorageModeShared];
        MetalCommands commands = [d.queue commandBuffer];
        MetalBlit blit = [commands blitCommandEncoder];
        if (!staging || !blit) return false;
        [blit copyFromBuffer:staging sourceOffset:0 sourceBytesPerRow:static_cast<NSUInteger>(width_) * 4 sourceBytesPerImage:bgra.size()
                  sourceSize:MTLSizeMake(width_, height_, 1) toTexture:texture destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        if (texture.mipmapLevelCount > 1) [blit generateMipmapsForTexture:texture];
        [blit endEncoding];
        [commands commit];
        d.last = commands;
    }
    pixels_.reset();
    levels_.clear();
    return true;
}

std::shared_ptr<Image> Image::reduced(int level) {
    if (level <= 0 || (!rendered_ && width_ >= 32 && height_ >= 32)) return shared_from_this(); // Mipmaps do it.
    if (!active()) return nullptr;
    level = std::min(level, 8);
    levels_.resize(std::max<size_t>(levels_.size(), level));
    std::shared_ptr<Image> current = shared_from_this();
    for (int step = 1; step <= level; ++step) {
        auto& slot = levels_[step - 1];
        if (!slot || !slot->onGpu()) {
            const int w = current->width(), h = current->height(), nw = std::max(1, (w + 1) / 2), nh = std::max(1, (h + 1) / 2);
            Canvas canvas(nw, nh);
            Paint copy;
            copy.blend = kImpellerBlendModeSource;
            canvas.drawImageRect(current, Rect::XYWH(0, 0, static_cast<float>(w), static_cast<float>(h)),
                                 Rect::XYWH(0, 0, static_cast<float>(nw), static_cast<float>(nh)), Sampling{false}, &copy, false);
            slot = canvas.snapshot();
            if (!slot) return nullptr;
        }
        current = slot;
    }
    return current;
}

void releaseAllImages() {
    std::lock_guard lock(registry_mutex);
    for (Image* image : registry()) {
        release(image->texture_);
        image->texture_ = nullptr;
    }
    ++epoch;
}
} // namespace lm_impeller
