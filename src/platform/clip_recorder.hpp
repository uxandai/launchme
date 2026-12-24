#pragma once
// The last 30 seconds of the game in front, kept in memory while it is played and written to a file when asked for:
// - Windows: Desktop Duplication, the card's own H.264 encoder through Media Foundation, and what the computer plays
//   (clip_recorder_windows.cpp, clip_encoder_windows.cpp);
// - Linux: gpu-screen-recorder in its replay mode, when it is installed (clip_recorder_linux.cpp);
// - macOS: not offered.
#include <algorithm>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace clip_recorder {

inline constexpr int clip_seconds = 30, frames_per_second = 60, tallest = 1080;

enum class Support { unknown, ready, no_encoder, no_program, not_offered };
// Asks the system (the encoders, the PATH): on a worker.
Support support();

struct Target {
#ifdef _WIN32
    HWND window = nullptr; // The game's: only it is recorded, and only while it is in front.
#endif
    bool operator==(const Target&) const = default;
};

enum class State { starting, recording, failed };

class Recorder {
public:
    virtual ~Recorder() = default; // Stops it, waiting for its thread or program: on a worker.
    virtual State state() const = 0;
    virtual std::string trouble() const { return {}; } // What went wrong last, for the log.
    // The last seconds as an MP4 in `folder` (made if missing), whose name the caller changes. Waits: on a worker.
    virtual std::optional<std::filesystem::path> save(const std::filesystem::path& folder) = 0;
};
std::shared_ptr<Recorder> start(const Target& target);

// ---- Pure: sizes and what is kept ----

struct Size { uint32_t width = 0, height = 0; bool operator==(const Size&) const = default; };
// The picture's size in the clip: at most `tallest` lines, both sides even as the encoders want them.
inline Size outputSize(uint32_t width, uint32_t height) {
    if (!width || !height) return {};
    const double scale = std::min(1.0, static_cast<double>(tallest) / height);
    const auto even = [&](uint32_t side) { return std::max<uint32_t>(2, static_cast<uint32_t>(side * scale / 2 + 0.5) * 2); };
    return {even(width), even(height)};
}
inline uint32_t bitrate(Size size) {
    return static_cast<uint32_t>(std::clamp(size.width * static_cast<double>(size.height) * frames_per_second * 0.12, 4e6, 24e6));
}
struct Box { int32_t left = 0, top = 0, right = 0, bottom = 0; bool operator==(const Box&) const = default; };
// Where a picture of `from`'s shape lies in `into` when the window has changed its shape since the recording began.
inline Box fitted(Size from, Size into) {
    if (!from.width || !from.height) return {0, 0, static_cast<int32_t>(into.width), static_cast<int32_t>(into.height)};
    const double scale = std::min(static_cast<double>(into.width) / from.width, static_cast<double>(into.height) / from.height);
    const auto width = std::min(into.width, static_cast<uint32_t>(from.width * scale + 0.5)), height = std::min(into.height, static_cast<uint32_t>(from.height * scale + 0.5));
    const auto left = static_cast<int32_t>((into.width - width) / 2), top = static_cast<int32_t>((into.height - height) / 2);
    return {left, top, left + static_cast<int32_t>(width), top + static_cast<int32_t>(height)};
}
// Lets go of the oldest pieces (each with a `length`) that the last `wanted` do not need.
template <typename Piece>
void dropOld(std::deque<Piece>& pieces, int64_t wanted) {
    int64_t total = 0;
    for (const auto& piece : pieces) total += piece.length;
    while (!pieces.empty() && total - pieces.front().length >= wanted) { total -= pieces.front().length; pieces.pop_front(); }
}

} // namespace clip_recorder
