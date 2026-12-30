#include "../src/artwork/image_codec.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
void put(Bytes& bytes, size_t pos, uint32_t value, int n = 4) {
    for (int i = 0; i < n; ++i) bytes[pos + i] = static_cast<uint8_t>(value >> (i * 8));
}

Bytes icon(const Bytes& data) {
    Bytes out(22);
    out[2] = out[4] = out[6] = out[7] = out[10] = 1;
    out[12] = 32;
    put(out, 14, data.size());
    put(out, 18, out.size());
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

Bytes tiff() {
    // One uncompressed RGB strip, one red pixel.
    Bytes out(8 + 2 + 10 * 12 + 4 + 6 + 3);
    out[0] = out[1] = 'I'; out[2] = 42; out[4] = 8; out[8] = 10;
    size_t pos = 10;
    const auto tag = [&](unsigned id, unsigned value, unsigned count = 1) {
        put(out, pos, id, 2); put(out, pos + 2, 3, 2); put(out, pos + 4, count); put(out, pos + 8, value); pos += 12;
    };
    tag(256, 1); tag(257, 1); tag(258, 134, 3); tag(259, 1); tag(262, 2);
    tag(273, 140); tag(277, 3); tag(278, 1); tag(279, 3); tag(284, 1);
    out[134] = out[136] = out[138] = 8;
    out[140] = 255;
    return out;
}

Bytes rle(unsigned bits) {
    Bytes bmp(62);
    bmp[0] = 'B'; bmp[1] = 'M'; bmp[2] = 68; bmp[10] = 62;
    bmp[14] = 40; bmp[18] = 2; bmp[22] = 1; bmp[26] = 1; bmp[28] = bits;
    bmp[30] = bits == 4 ? 2 : 1; bmp[34] = 6; bmp[46] = 2; bmp[60] = 255;
    bmp.insert(bmp.end(), {2, static_cast<uint8_t>(bits == 4 ? 0x11 : 1), 0, 0, 0, 1});
    return bmp;
}

bool red(const Bytes& data, unsigned width = 1, unsigned alpha = 255) {
    const auto info = image_codec::probe(data);
    if (!info || info->format != image_codec::Format::other || info->width != width || info->height != 1) return false;
    bool asked = false;
    if (image_codec::decode(data, [&](const auto&) { asked = true; return std::nullopt; }) || !asked) return false;
    const auto image = image_codec::decode(data);
    if (!image || image->width != width || image->height != 1 || image->format != info->format) return false;
    for (size_t i = 0; i < width * 4; i += 4)
        if (image->pixels[i] || image->pixels[i + 1] || image->pixels[i + 2] != 255 || image->pixels[i + 3] != alpha) return false;
    return true;
}
}

int main() {
    Bytes gif{'G','I','F','8','9','a',1,0,1,0,128,0,0, 255,0,0, 0,0,255,
              44,0,0,0,0,1,0,1,0,0,2,2,68,1,0, 44,0,0,0,0,1,0,1,0,0,2,2,76,1,0,59};
    if (!red(gif)) return 1;
    if (!red(tiff())) return 2;
    const auto smaller = image_codec::decode(rle(4), [](const auto&) { return image_codec::Size{1, 1}; });
    if (!smaller || smaller->pixels != Bytes{0, 0, 255, 255}) return 13;
    if (image_codec::decode(gif, [](const auto&) { return image_codec::Size{65535, 65535}; })) return 14;
    if (!red(rle(4), 2)) return 3;
    if (!red(rle(8), 2)) return 4;
    if (!red(icon(image_codec::encodePng({image_codec::Format::png, 1, 1, {0, 0, 255, 255}})))) return 5;
    Bytes dib(48);
    dib[0] = 40; dib[4] = 1; dib[8] = 2; dib[12] = 1; dib[14] = 32; dib[42] = 255; dib[43] = 128;
    if (!red(icon(dib), 1, 128)) return 6;
    dib[14] = 24; dib[44] = 128;
    if (!red(icon(dib), 1, 0)) return 7;
    dib.resize(44);
    if (image_codec::decode(icon(dib))) return 8;
    auto bad = icon(dib);
    put(bad, 18, 0xffffffffu);
    if (image_codec::probe(bad) || image_codec::decode(bad)) return 9;
    bad = tiff(); put(bad, 4, 0xffffffffu);
    if (image_codec::probe(bad) || image_codec::decode(bad)) return 10;
    put(gif, 6, 0xffffffffu);
    if (image_codec::probe(gif) || image_codec::decode(gif)) return 11;
    bad = rle(8); bad.resize(62);
    if (image_codec::decode(bad)) return 12;
}
