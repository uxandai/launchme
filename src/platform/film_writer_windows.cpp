#include "film_writer.hpp"
#include "clip_encoder_windows.hpp"

#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace film_writer {
namespace {
// BGRA to NV12, BT.709 at video levels, in whole numbers.
void convert(const uint8_t* from, uint32_t width, uint32_t height, uint8_t* to) {
    const size_t stride = static_cast<size_t>(width) * 4;
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* p = from + stride * y;
        uint8_t* out = to + static_cast<size_t>(width) * y;
        for (uint32_t x = 0; x < width; ++x, p += 4) out[x] = static_cast<uint8_t>(((47 * p[2] + 157 * p[1] + 16 * p[0] + 128) >> 8) + 16);
    }
    uint8_t* chroma = to + static_cast<size_t>(width) * height;
    for (uint32_t y = 0; y + 1 < height; y += 2) {
        const uint8_t *top = from + stride * y, *low = top + stride;
        for (uint32_t x = 0; x + 1 < width; x += 2, top += 8, low += 8, chroma += 2) {
            const int b = (top[0] + top[4] + low[0] + low[4] + 2) >> 2, g = (top[1] + top[5] + low[1] + low[5] + 2) >> 2, r = (top[2] + top[6] + low[2] + low[6] + 2) >> 2;
            chroma[0] = static_cast<uint8_t>(std::clamp(((-26 * r - 86 * g + 112 * b + 128) >> 8) + 128, 0, 255));
            chroma[1] = static_cast<uint8_t>(std::clamp(((112 * r - 102 * g - 10 * b + 128) >> 8) + 128, 0, 255));
        }
    }
}

class MediaFoundationWriter final : public Writer {
public:
    ~MediaFoundationWriter() override {
        writer_.reset();
        if (started_) MFShutdown();
        if (com_) CoUninitialize();
        if (!finished_) { std::error_code ec; std::filesystem::remove(file_, ec); }
    }
    bool open(const std::filesystem::path& file, const Format& format) {
        file_ = file; format_ = format;
        com_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        if (!trouble_.ok(MFStartup(MF_VERSION, MFSTARTUP_LITE), "MFStartup")) return false;
        started_ = true;
        writer_ = clip_encoder::Writer::open({format.width, format.height, format.fps, bitrate(format)}, nullptr, trouble_);
        return writer_ != nullptr;
    }
    bool write(std::span<const uint8_t> pixels) override {
        if (!writer_ || pixels.size() != static_cast<size_t>(format_.width) * format_.height * 4) return false;
        const auto bytes = static_cast<DWORD>(format_.width * format_.height * 3 / 2);
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> sample;
        BYTE* data = nullptr;
        if (!trouble_.ok(MFCreateMemoryBuffer(bytes, buffer.GetAddressOf()), "MFCreateMemoryBuffer") || !trouble_.ok(buffer->Lock(&data, nullptr, nullptr), "Lock")) return false;
        convert(pixels.data(), format_.width, format_.height, data);
        buffer->Unlock();
        if (FAILED(buffer->SetCurrentLength(bytes)) || FAILED(MFCreateSample(sample.GetAddressOf())) || FAILED(sample->AddBuffer(buffer.Get()))) return false;
        const int64_t from = next_ * clip_encoder::second / format_.fps, to = (next_ + 1) * clip_encoder::second / format_.fps;
        ++next_;
        return writer_->write(sample.Get(), from, to - from);
    }
    bool finish() override {
        if (!writer_ || !writer_->finish()) return false;
        const clip_encoder::Piece piece{writer_->file(), 0, next_ * clip_encoder::second / format_.fps};
        return finished_ = clip_encoder::join({piece}, {}, file_, trouble_);
    }
    std::string trouble() const override { return trouble_.text; }
private:
    std::filesystem::path file_;
    Format format_;
    clip_encoder::Trouble trouble_;
    std::unique_ptr<clip_encoder::Writer> writer_;
    int64_t next_ = 0;
    bool com_ = false, started_ = false, finished_ = false;
};
}

std::unique_ptr<Writer> open(const std::filesystem::path& file, const Format& format, std::string& trouble) {
    auto writer = std::make_unique<MediaFoundationWriter>();
    if (writer->open(file, format)) return writer;
    trouble = writer->trouble();
    return nullptr;
}
}
