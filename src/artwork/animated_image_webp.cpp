// Animated WebP frames through libwebp's demuxer (macOS and Linux), which composes every frame on the
// canvas; Windows asks WIC (animated_image_wic.cpp). Container parsing: animated_image.cpp.
#include "animated_image.hpp"
#include "image_codec.hpp"

#include <webp/demux.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <thread>

namespace animated_image {
namespace {
constexpr size_t max_file = 128u << 20;

// Inside width x height with the aspect kept, never larger than the picture.
image_codec::Size fit(uint32_t source_w, uint32_t source_h, uint32_t width, uint32_t height) {
    const double scale = std::min({1.0, static_cast<double>(width ? width : source_w) / source_w,
                                   static_cast<double>(height ? height : source_h) / source_h});
    return {std::max(1u, static_cast<uint32_t>(source_w * scale + 0.5)), std::max(1u, static_cast<uint32_t>(source_h * scale + 0.5))};
}

// The frames in order, each composed on the canvas. The bytes must outlive it.
class Decoder {
public:
    Decoder(std::span<const uint8_t> bytes, uint32_t width, uint32_t height) {
        WebPAnimDecoderOptions options;
        if (!WebPAnimDecoderOptionsInit(&options)) return;
        options.color_mode = MODE_bgrA; // Premultiplied.
        options.use_threads = 1;
        const WebPData data{bytes.data(), bytes.size()};
        decoder_ = WebPAnimDecoderNew(&data, &options);
        if (decoder_ && (!WebPAnimDecoderGetInfo(decoder_, &info_) || !info_.frame_count || !info_.canvas_width || !info_.canvas_height ||
                         info_.canvas_width > 8192 || info_.canvas_height > 8192)) {
            WebPAnimDecoderDelete(decoder_);
            decoder_ = nullptr;
        }
        if (decoder_) size_ = fit(info_.canvas_width, info_.canvas_height, width, height);
    }
    ~Decoder() { WebPAnimDecoderDelete(decoder_); }
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    explicit operator bool() const { return decoder_ != nullptr; }
    uint32_t count() const { return info_.frame_count; }
    image_codec::Size size() const { return size_; }
    // The next frame (after the last one: the first again). Without `pixels` it is only passed over.
    bool next(std::vector<uint8_t>* pixels) {
        if (!WebPAnimDecoderHasMoreFrames(decoder_)) WebPAnimDecoderReset(decoder_);
        uint8_t* canvas = nullptr;
        int time = 0;
        if (!WebPAnimDecoderGetNext(decoder_, &canvas, &time)) return false;
        if (pixels) image_codec::shrink({canvas, size_t(info_.canvas_width) * info_.canvas_height * 4}, {info_.canvas_width, info_.canvas_height}, size_, *pixels);
        return true;
    }

private:
    WebPAnimDecoder* decoder_ = nullptr;
    WebPAnimInfo info_{};
    image_codec::Size size_;
};

uint32_t durationOf(const std::vector<uint32_t>& durations, size_t index) { return index < durations.size() ? durations[index] : 100; }
} // namespace

bool supported() { return true; }

std::optional<Frames> decodeLoop(std::span<const uint8_t> bytes, uint32_t width, uint32_t height,
                                 size_t budget, size_t max_frames, uint32_t min_ms) {
    if (!animatedWebp(bytes) || !max_frames) return std::nullopt;
    const auto durations = frameDurations(bytes);
    Decoder decoder(bytes, width, height);
    if (!decoder) return std::nullopt;
    Frames result;
    result.width = decoder.size().width; result.height = decoder.size().height;
    const size_t frame_bytes = size_t(result.width) * result.height * 4;
    uint32_t pending = 0; // Since the last kept frame started.
    for (uint32_t i = 0; i < decoder.count(); ++i) {
        const bool keep = result.pixels.empty() || pending >= min_ms;
        if (keep && (result.pixels.size() >= max_frames || (result.bytes() + frame_bytes > budget && !result.pixels.empty()))) break;
        std::vector<uint8_t> pixels;
        if (!decoder.next(keep ? &pixels : nullptr)) break;
        if (keep) {
            result.pixels.push_back(std::move(pixels));
            result.durations.push_back(0);
            pending = 0;
        }
        const auto duration = durationOf(durations, i);
        result.durations.back() += duration;
        pending += duration;
    }
    if (result.pixels.empty()) return std::nullopt;
    for (const auto duration : result.durations) result.total += duration;
    return result;
}

struct Player::Shared {
    std::mutex mutex;
    std::condition_variable wake;
    bool stop = false, fresh = false;
    std::atomic_bool failed{false};
    std::vector<uint8_t> ready;
    uint32_t width = 0, height = 0;
};

namespace {
void play(std::shared_ptr<Player::Shared> shared, std::filesystem::path file, uint32_t width, uint32_t height) {
    const auto fail = [&] { shared->failed.store(true); };
    std::error_code error;
    const auto length = std::filesystem::file_size(file, error);
    if (error || !length || length > max_file) return fail();
    std::vector<uint8_t> bytes(static_cast<size_t>(length));
    if (!std::ifstream(file, std::ios::binary).read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return fail();
    Decoder decoder(bytes, width, height);
    if (!decoder) return fail();
    const auto durations = frameDurations(bytes);
    std::vector<uint8_t> back;
    auto due = std::chrono::steady_clock::now();
    for (uint32_t i = 0;; i = (i + 1) % decoder.count()) {
        {
            std::lock_guard lock(shared->mutex);
            if (shared->stop) return;
        }
        if (!decoder.next(&back)) return fail();
        std::unique_lock lock(shared->mutex);
        // Shown when due; a single frame waits until stopped.
        if (shared->wake.wait_until(lock, due, [&] { return shared->stop; })) return;
        std::swap(shared->ready, back);
        shared->width = decoder.size().width; shared->height = decoder.size().height;
        shared->fresh = true;
        if (decoder.count() == 1) { shared->wake.wait(lock, [&] { return shared->stop; }); return; }
        lock.unlock();
        // Decoding fell behind (a busy machine): the timing starts again from now, without hurrying.
        const auto now = std::chrono::steady_clock::now();
        if (now - due > std::chrono::milliseconds(250)) due = now;
        due += std::chrono::milliseconds(durationOf(durations, i));
    }
}
} // namespace

Player::~Player() { stop(); }

bool Player::open(const std::filesystem::path& file, uint32_t width, uint32_t height) {
    stop();
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error)) return false;
    auto shared = std::make_shared<Shared>();
    try {
        std::thread(play, shared, file, width, height).detach();
    } catch (...) { return false; }
    shared_ = std::move(shared);
    return true;
}

void Player::stop() {
    if (!shared_) return;
    {
        std::lock_guard lock(shared_->mutex);
        shared_->stop = true;
    }
    shared_->wake.notify_all();
    shared_.reset();
}

bool Player::failed() const { return shared_ && shared_->failed.load(); }

bool Player::frame(std::vector<uint8_t>& pixels, uint32_t& width, uint32_t& height) {
    if (!shared_) return false;
    std::lock_guard lock(shared_->mutex);
    if (!shared_->fresh) return false;
    shared_->fresh = false;
    pixels.swap(shared_->ready);
    width = shared_->width; height = shared_->height;
    return !pixels.empty();
}
} // namespace animated_image
