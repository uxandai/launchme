#pragma once
// Streaming audio decoder for local files (Steam OST: FLAC, MP3, M4A, WAV, OGG, WMA)
// and HTTP(S) audio streams (yt-dlp direct URLs). Decodes incrementally in small 16-bit
// interleaved PCM chunks so playback starts immediately without loading the entire track
// into memory, and supports seeking.
// Platform halves: audio_stream_windows.cpp (Media Foundation), audio_stream_ffmpeg.cpp (FFmpeg).
#include "wave_format.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace audio_stream {

enum class ReadStatus { ok, eof, error, cancelled };

struct Chunk {
    std::vector<uint8_t> pcm;
    double start_seconds = 0.0;
    double duration_seconds = 0.0;
};

class Decoder {
public:
    Decoder();
    ~Decoder();
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    // Opens a local file path or an http(s):// URL. `headers` is optional CRLF-separated HTTP headers.
    bool open(const std::wstring& source, const std::wstring& headers = {},
              const std::function<bool()>& cancelled = {});
    void close();
    bool isOpen() const;

    // WAVEFORMATEX (16-bit interleaved PCM), same layout as AudioClip::format.
    const std::vector<uint8_t>& format() const;
    double duration() const; // Seconds, 0 if unknown.
    bool seek(double seconds);

    // Reads approximately `target_bytes` (aligned to nBlockAlign) of 16-bit PCM.
    // On ReadStatus::eof, `out.pcm` may still carry the final partial chunk.
    ReadStatus readChunk(Chunk& out, size_t target_bytes,
                         const std::function<bool()>& cancelled = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace audio_stream
