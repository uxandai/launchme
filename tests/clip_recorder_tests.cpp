// The sizes of a clip and what of the recording is kept (platform/clip_recorder.hpp).
#include "../src/platform/clip_recorder.hpp"
#include <iostream>

using namespace clip_recorder;

int main() {
    const auto check = [](bool ok, const char* what) { if (!ok) std::cerr << "failed: " << what << '\n'; return ok; };
    bool ok = true;
    ok &= check(outputSize(1920, 1080) == Size{1920, 1080}, "as it is");
    ok &= check(outputSize(3840, 2160) == Size{1920, 1080}, "4K");
    ok &= check(outputSize(3440, 1440) == Size{2580, 1080}, "21:9");
    ok &= check(outputSize(1281, 721) == Size{1282, 722} && outputSize(640, 480) == Size{640, 480}, "even sides, never larger lines");
    ok &= check(outputSize(0, 1080) == Size{} && outputSize(65, 1) == Size{66, 2}, "nothing and the least");
    ok &= check(bitrate({1920, 1080}) > 14'000'000 && bitrate({1920, 1080}) < 16'000'000 && bitrate({320, 240}) == 4'000'000 && bitrate({5120, 1080}) == 24'000'000, "bit rate");
    ok &= check(fitted({1920, 1080}, {1920, 1080}) == Box{0, 0, 1920, 1080}, "the same shape");
    ok &= check(fitted({1024, 768}, {1920, 1080}) == Box{240, 0, 1680, 1080}, "bars at the sides");
    ok &= check(fitted({3440, 1440}, {1920, 1080}) == Box{0, 138, 1920, 942}, "bars above and below");

    struct Piece { int64_t length; };
    std::deque<Piece> pieces;
    for (int i = 0; i < 20; ++i) { pieces.push_back({5}); dropOld(pieces, 30); }
    ok &= check(pieces.size() == 6, "thirty seconds of fives");
    pieces.push_back({2}); dropOld(pieces, 30);
    ok &= check(pieces.size() == 7, "the older one stays until the others last long enough");
    pieces = {{40}}; dropOld(pieces, 30);
    ok &= check(pieces.size() == 1, "the only one stays");
    return ok ? 0 : 1;
}
