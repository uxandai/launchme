#include "medium_scan.hpp"
#include "image_codec.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace medium_scan {
using media_relief::Shape;
namespace {
struct Box { int left = 0, top = 0, right = 0, bottom = 0; int width() const { return right - left; } int height() const { return bottom - top; } };

// The thing without the empty paper round it: see-through, or the plain colour of all four corners.
Box thing(const image_codec::Image& image) {
    const int w = static_cast<int>(image.width), h = static_cast<int>(image.height);
    const auto at = [&](int x, int y) { return image.pixels.data() + (static_cast<size_t>(y) * image.width + static_cast<size_t>(x)) * 4; };
    const auto* paper = at(0, 0);
    const auto like = [&](const uint8_t* p) { return std::abs(p[0] - paper[0]) + std::abs(p[1] - paper[1]) + std::abs(p[2] - paper[2]) < 36; };
    const bool plain = paper[3] > 200 && like(at(w - 1, 0)) && like(at(0, h - 1)) && like(at(w - 1, h - 1)) && std::min({paper[0], paper[1], paper[2]}) > 200;
    const auto drawn = [&](int x, int y) { const auto* p = at(x, y); return p[3] > 60 && !(plain && like(p)); };
    // A line belongs to it once a fiftieth of it is drawn: a speck of dust does not.
    const auto row = [&](int y) { int n = 0; for (int x = 0; x < w; x += 2) n += drawn(x, y); return n * 100 > w; };
    const auto column = [&](int x) { int n = 0; for (int y = 0; y < h; y += 2) n += drawn(x, y); return n * 100 > h; };
    Box box{0, 0, w, h};
    while (box.top < h - 1 && !row(box.top)) ++box.top;
    while (box.bottom > box.top + 1 && !row(box.bottom - 1)) --box.bottom;
    while (box.left < w - 1 && !column(box.left)) ++box.left;
    while (box.right > box.left + 1 && !column(box.right - 1)) --box.right;
    return box;
}

std::vector<uint8_t> cut(const image_codec::Image& image, Box box) {
    image_codec::Image one{image_codec::Format::png, static_cast<uint32_t>(box.width()), static_cast<uint32_t>(box.height()),
                           std::vector<uint8_t>(static_cast<size_t>(box.width()) * static_cast<size_t>(box.height()) * 4)};
    for (int y = 0; y < box.height(); ++y)
        std::copy_n(image.pixels.data() + (static_cast<size_t>(box.top + y) * image.width + static_cast<size_t>(box.left)) * 4, one.pixels.size() / one.height,
                    one.pixels.data() + static_cast<size_t>(y) * (one.pixels.size() / one.height));
    return image_codec::encodePng(one);
}

// Where the sticker is in a scan of the thing alone, in shares of it. `shell`: its plastic came in colours worth reading.
struct Place { Shape shape; float left, top, right, bottom; bool shell; };
constexpr Place places[] = {
    {Shape::n64, .259f, .108f, .747f, .928f, true}, {Shape::snes, .182f, 0, .812f, .441f, true}, {Shape::nes, .4f, 0, .868f, .68f, true},
    {Shape::gameboy, .132f, .307f, .877f, .873f, true}, {Shape::gba, .132f, .226f, .87f, .885f, true}, {Shape::mega, .145f, .03f, .857f, .895f, true},
    {Shape::card, .085f, .08f, .923f, .873f, true}, {Shape::ds, .078f, .034f, .916f, .889f, true}, {Shape::umd, .035f, .04f, .965f, .965f, false},
    {Shape::atari, .055f, .02f, .935f, .985f, false}, {Shape::gbc, .13f, .335f, .875f, .91f, false}, {Shape::n3ds, .082f, .082f, .866f, .912f, false},
    {Shape::vita, .09f, .083f, .885f, .846f, false}, {Shape::cassette, .046f, .053f, .954f, .72f, false}, {Shape::hucard, .009f, .006f, .991f, .994f, false},
    {Shape::aes, .268f, 0, .73f, .42f, false}, {Shape::fds, 0, 0, 1, 1, false},
};
// The scan's own proportions, where another region's shell is no smaller but shaped otherwise.
constexpr float alike = 0.16f;
image_codec::Size limited(const image_codec::Info& info) {
    const float k = std::min(1.0f, 1600.0f / static_cast<float>(std::max({info.width, info.height, 1u})));
    return {std::max(1u, static_cast<uint32_t>(std::lround(static_cast<float>(info.width) * k))), std::max(1u, static_cast<uint32_t>(std::lround(static_cast<float>(info.height) * k)))};
}
std::optional<image_codec::Image> read(const std::vector<uint8_t>& scan) {
    if (scan.empty()) return std::nullopt;
    auto image = image_codec::decode(scan, [](const image_codec::Info& info) -> std::optional<image_codec::Size> {
        if (info.width < 64 || info.height < 64 || info.width > 12000 || info.height > 12000) return std::nullopt;
        return limited(info);
    });
    if (image && image->pixels.size() != static_cast<size_t>(image->width) * image->height * 4) return std::nullopt;
    return image;
}
}

Label label(const std::vector<uint8_t>& scan, Shape shape) {
    const auto place = std::find_if(std::begin(places), std::end(places), [&](const Place& one) { return one.shape == shape; });
    const auto image = place == std::end(places) ? std::nullopt : read(scan);
    if (!image) return {};
    const auto whole = thing(*image);
    if (whole.width() < 48 || whole.height() < 48) return {};
    const auto size = media_relief::measure(shape);
    // A Famicom disk's scan is of its paper alone; the others show the whole thing.
    if (shape != Shape::fds && std::abs(static_cast<float>(whole.width()) / static_cast<float>(whole.height()) / (size.w / size.h) - 1) > alike) return {};
    const auto x = [&](float share) { return whole.left + static_cast<int>(std::lround(share * static_cast<float>(whole.width()))); };
    const auto y = [&](float share) { return whole.top + static_cast<int>(std::lround(share * static_cast<float>(whole.height()))); };
    const int in = std::max(1, whole.width() / 300); // Not the shell's edge round it.
    const Box paper{x(place->left) + in, y(place->top) + in, x(place->right) - in, y(place->bottom) - in};
    if (paper.width() < 24 || paper.height() < 24) return {};
    Label out;
    out.picture = cut(*image, paper);
    if (place->shell) {
        std::array<std::array<uint32_t, 256>, 3> counts{};
        uint32_t seen = 0;
        for (int py = whole.top; py < whole.bottom; py += 2) for (int px = whole.left; px < whole.right; px += 2) {
            if (px >= paper.left - in && px < paper.right + in && py >= paper.top - in && py < paper.bottom + in) continue;
            const auto* p = image->pixels.data() + (static_cast<size_t>(py) * image->width + static_cast<size_t>(px)) * 4;
            if (p[3] < 250) continue;
            for (size_t c = 0; c < 3; ++c) ++counts[c][p[c]];
            ++seen;
        }
        const auto middle = [&](size_t c) {
            uint32_t sum = 0;
            for (size_t v = 0; v < 256; ++v) if ((sum += counts[c][v]) * 2 >= seen) return static_cast<float>(v) / 255;
            return 0.5f;
        };
        if (seen > 200) out.shell = media_relief::Tint{middle(2), middle(1), middle(0)};
    }
    return out;
}

std::vector<uint8_t> disc(const std::vector<uint8_t>& scan) {
    const auto image = read(scan);
    if (!image) return {};
    const auto whole = thing(*image);
    // Round, or it is a picture of something else (a diskette, a whole case).
    if (whole.width() < 120 || std::abs(static_cast<float>(whole.width()) / static_cast<float>(whole.height()) - 1) > 0.04f) return {};
    return cut(*image, whole);
}
}
