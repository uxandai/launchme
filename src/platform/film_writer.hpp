#pragma once
// A silent H.264 film from pictures drawn one by one (Podsumowanie's export): Media Foundation on Windows
// (film_writer_windows.cpp), FFmpeg elsewhere (film_writer_ffmpeg.cpp). Used from one worker thread.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>

namespace film_writer {
struct Format { uint32_t width = 0, height = 0, fps = 30; }; // Even sides.
inline uint32_t bitrate(const Format& format) { return static_cast<uint32_t>(static_cast<uint64_t>(format.width) * format.height * format.fps / 5); } // 12 Mbit/s for 1080 x 1920 at 30.

class Writer {
public:
    virtual ~Writer() = default; // Not finished: the file is gone.
    // BGRA, rows without gaps.
    virtual bool write(std::span<const uint8_t> pixels) = 0;
    virtual bool finish() = 0;
    virtual std::string trouble() const = 0;
};
// `trouble` says why there is none.
std::unique_ptr<Writer> open(const std::filesystem::path& file, const Format& format, std::string& trouble);
}
