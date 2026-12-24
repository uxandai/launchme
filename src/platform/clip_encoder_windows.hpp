#pragma once
// Windows: the pieces of a clip (clip_recorder_windows.cpp). Each is a few seconds of H.264 in an MP4 held in memory;
// joining them copies their frames as they are, only the sound is encoded then.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <objidl.h>
#include <wrl/client.h>

namespace clip_encoder {

inline constexpr int64_t second = 10'000'000; // Media Foundation counts in 100 ns.
inline constexpr uint32_t sound_rate = 48000, sound_channels = 2;

struct Format { uint32_t width = 0, height = 0, fps = 60, bitrate = 0; };

struct Piece {
    Microsoft::WRL::ComPtr<IStream> file;
    int64_t start = 0, length = 0; // On the recording's clock.
};

// The card (or the processor's graphics) encodes H.264 itself.
bool hardwareEncoder();
// NV12 frames of the format.
Microsoft::WRL::ComPtr<IMFMediaType> frameType(const Format& format);

// Which call failed and with what, for the log.
struct Trouble {
    std::string text;
    bool ok(HRESULT result, const char* call);
};

class Writer {
public:
    // `device` null: frames from memory, encoded by whatever there is.
    static std::unique_ptr<Writer> open(const Format& format, IMFDXGIDeviceManager* device, Trouble& trouble);
    // Takes the frame; `time` counts from the piece's beginning.
    bool write(IMFSample* frame, int64_t time, int64_t duration);
    bool finish(); // Then file().
    const Microsoft::WRL::ComPtr<IStream>& file() const { return file_; }
private:
    Microsoft::WRL::ComPtr<IStream> file_;
    Microsoft::WRL::ComPtr<IMFSinkWriter> writer_;
    DWORD stream_ = 0;
};

// `sound`: 16-bit stereo from the first piece's beginning; empty for a silent clip.
bool join(const std::vector<Piece>& pieces, std::span<const int16_t> sound, const std::filesystem::path& file, Trouble& trouble);

} // namespace clip_encoder
