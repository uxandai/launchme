#include "app_art.hpp"

#include "../library/app_marks.hpp"
#include "../net/http.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <numbers>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace app_art {
namespace {
struct Point { float x = 0, y = 0; };
struct Edge { Point from, to; };

// SVG path data into straight edges: every command, absolute and relative, with implicit repeats and the compact
// number and flag forms of minified paths.
class Flattener {
public:
    Flattener(std::string_view text, float curve_step) : text_(text), step_(curve_step) {}
    bool run(std::vector<Edge>& edges) {
        edges_ = &edges;
        char command = 0;
        while (skip(), at_ < text_.size()) {
            if (std::isalpha(static_cast<unsigned char>(text_[at_]))) command = text_[at_++];
            else if (!command) return false;
            if (!apply(command)) return false;
            if (command == 'M') command = 'L';
            else if (command == 'm') command = 'l';
            else if (command == 'Z' || command == 'z') command = 0;
        }
        close();
        return !edges.empty();
    }

private:
    void skip() { while (at_ < text_.size() && (std::isspace(static_cast<unsigned char>(text_[at_])) || text_[at_] == ',')) ++at_; }
    bool number(float& value) {
        skip();
        const size_t start = at_;
        std::string token;
        if (at_ < text_.size() && (text_[at_] == '-' || text_[at_] == '+')) token += text_[at_++];
        bool dot = false, digits = false;
        while (at_ < text_.size()) {
            const char c = text_[at_];
            if (std::isdigit(static_cast<unsigned char>(c))) digits = true;
            else if (c == '.' && !dot) dot = true;
            else break;
            token += c; ++at_;
        }
        if (!digits) { at_ = start; return false; }
        if (at_ < text_.size() && (text_[at_] == 'e' || text_[at_] == 'E')) {
            size_t end = at_ + 1;
            if (end < text_.size() && (text_[end] == '-' || text_[end] == '+')) ++end;
            if (end < text_.size() && std::isdigit(static_cast<unsigned char>(text_[end]))) {
                while (end < text_.size() && std::isdigit(static_cast<unsigned char>(text_[end]))) ++end;
                token += text_.substr(at_, end - at_);
                at_ = end;
            }
        }
        // Not strtof: a system language with a decimal comma would stop at the dot.
        double whole = 0, scale = 0.1; int exponent = 0; bool fraction = false; size_t i = token[0] == '-' || token[0] == '+' ? 1 : 0;
        for (; i < token.size(); ++i) {
            if (token[i] == '.') fraction = true;
            else if (token[i] == 'e' || token[i] == 'E') { exponent = std::atoi(token.c_str() + i + 1); break; }
            else if (fraction) { whole += (token[i] - '0') * scale; scale *= 0.1; }
            else whole = whole * 10 + (token[i] - '0');
        }
        value = static_cast<float>((token[0] == '-' ? -whole : whole) * std::pow(10.0, std::clamp(exponent, -30, 30)));
        return std::isfinite(value) && std::abs(value) < 1e6f;
    }
    bool flag(bool& value) {
        skip();
        if (at_ >= text_.size() || (text_[at_] != '0' && text_[at_] != '1')) return false;
        value = text_[at_++] == '1';
        return true;
    }
    void line(Point to) { edges_->push_back({current_, to}); current_ = to; }
    void close() { if (open_ && (current_.x != start_.x || current_.y != start_.y)) edges_->push_back({current_, start_}); current_ = start_; open_ = false; }
    void cubic(Point a, Point b, Point to) {
        const Point from = current_;
        const float length = std::hypot(a.x - from.x, a.y - from.y) + std::hypot(b.x - a.x, b.y - a.y) + std::hypot(to.x - b.x, to.y - b.y);
        const int parts = std::clamp(static_cast<int>(std::ceil(std::sqrt(length / step_) * 2)), 2, 48);
        for (int i = 1; i <= parts; ++i) {
            const float t = static_cast<float>(i) / parts, u = 1 - t;
            const float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
            line({w0 * from.x + w1 * a.x + w2 * b.x + w3 * to.x, w0 * from.y + w1 * a.y + w2 * b.y + w3 * to.y});
        }
        current_ = to;
    }
    void arc(float rx, float ry, float turn, bool large, bool sweep, Point to) {
        const Point from = current_;
        rx = std::abs(rx); ry = std::abs(ry);
        if (rx == 0 || ry == 0 || (from.x == to.x && from.y == to.y)) { line(to); return; }
        const float pi = std::numbers::pi_v<float>, angle = turn * pi / 180, c = std::cos(angle), s = std::sin(angle);
        const float dx = (from.x - to.x) / 2, dy = (from.y - to.y) / 2, px = c * dx + s * dy, py = -s * dx + c * dy;
        const float grow = px * px / (rx * rx) + py * py / (ry * ry);
        if (grow > 1) { rx *= std::sqrt(grow); ry *= std::sqrt(grow); }
        const float below = rx * rx * py * py + ry * ry * px * px;
        const float root = std::sqrt(std::max(0.0f, (rx * rx * ry * ry - below) / below)) * (large == sweep ? -1.0f : 1.0f);
        const float ox = root * rx * py / ry, oy = -root * ry * px / rx;
        const float cx = c * ox - s * oy + (from.x + to.x) / 2, cy = s * ox + c * oy + (from.y + to.y) / 2;
        const float first = std::atan2((py - oy) / ry, (px - ox) / rx), last = std::atan2((-py - oy) / ry, (-px - ox) / rx);
        float span = last - first;
        if (sweep && span < 0) span += 2 * pi;
        if (!sweep && span > 0) span -= 2 * pi;
        const int parts = std::clamp(static_cast<int>(std::ceil(std::sqrt(std::abs(span) * std::max(rx, ry) / step_) * 2)), 2, 64);
        for (int i = 1; i <= parts; ++i) {
            const float at = first + span * i / parts, x = rx * std::cos(at), y = ry * std::sin(at);
            line({c * x - s * y + cx, s * x + c * y + cy});
        }
        current_ = to;
    }
    bool point(bool relative, Point& p) {
        if (!number(p.x) || !number(p.y)) return false;
        if (relative) { p.x += current_.x; p.y += current_.y; }
        return true;
    }
    bool apply(char command) {
        const bool relative = std::islower(static_cast<unsigned char>(command)) != 0;
        const char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(command)));
        const char before = std::exchange(previous_, kind);
        Point a, b, to;
        switch (kind) {
        case 'M': if (!point(relative, to)) return false; close(); current_ = start_ = to; open_ = true; return true;
        case 'L': if (!point(relative, to)) return false; line(to); return true;
        case 'H': if (!number(to.x)) return false; line({relative ? current_.x + to.x : to.x, current_.y}); return true;
        case 'V': if (!number(to.y)) return false; line({current_.x, relative ? current_.y + to.y : to.y}); return true;
        case 'C': if (!point(relative, a) || !point(relative, b) || !point(relative, to)) return false; control_ = b; cubic(a, b, to); return true;
        case 'S':
            if (!point(relative, b) || !point(relative, to)) return false;
            a = before == 'C' || before == 'S' ? Point{2 * current_.x - control_.x, 2 * current_.y - control_.y} : current_;
            control_ = b; cubic(a, b, to); return true;
        case 'Q': case 'T':
            if (kind == 'Q') { if (!point(relative, a)) return false; }
            else a = before == 'Q' || before == 'T' ? Point{2 * current_.x - control_.x, 2 * current_.y - control_.y} : current_;
            if (!point(relative, to)) return false;
            control_ = a;
            cubic({current_.x + (a.x - current_.x) * 2 / 3, current_.y + (a.y - current_.y) * 2 / 3}, {to.x + (a.x - to.x) * 2 / 3, to.y + (a.y - to.y) * 2 / 3}, to);
            return true;
        case 'A': {
            float turn = 0; bool large = false, sweep = false;
            if (!number(a.x) || !number(a.y) || !number(turn) || !flag(large) || !flag(sweep) || !point(relative, to)) return false;
            arc(a.x, a.y, turn, large, sweep, to); return true;
        }
        case 'Z': close(); open_ = true; return true;
        default: return false;
        }
    }

    std::string_view text_;
    float step_;
    size_t at_ = 0;
    std::vector<Edge>* edges_ = nullptr;
    Point current_, start_, control_;
    bool open_ = false;
    char previous_ = 0;
};

constexpr uint32_t channel(uint32_t colour, int shift) { return (colour >> shift) & 255; }
uint32_t scaled(uint32_t colour, float factor) {
    uint32_t result = 0;
    for (const int shift : {16, 8, 0}) result |= static_cast<uint32_t>(std::clamp(std::lround(channel(colour, shift) * factor), 0L, 255L)) << shift;
    return result;
}

// The tile's ground: the colour, a little lighter at the top.
image_codec::Image ground(uint32_t tone, uint32_t width, uint32_t height) {
    image_codec::Image image;
    image.width = width; image.height = height;
    image.pixels.resize(static_cast<size_t>(width) * height * 4);
    for (uint32_t y = 0; y < height; ++y) {
        const auto row = scaled(tone, 1.14f - 0.34f * static_cast<float>(y) / static_cast<float>(std::max<uint32_t>(1, height - 1)));
        auto* out = image.pixels.data() + static_cast<size_t>(y) * width * 4;
        for (uint32_t x = 0; x < width; ++x, out += 4) {
            out[0] = static_cast<uint8_t>(channel(row, 0)); out[1] = static_cast<uint8_t>(channel(row, 8));
            out[2] = static_cast<uint8_t>(channel(row, 16)); out[3] = 255;
        }
    }
    return image;
}
void blend(uint8_t* out, uint32_t b, uint32_t g, uint32_t r, uint32_t alpha) {
    const auto mix = [&](uint8_t& value, uint32_t with) { value = static_cast<uint8_t>((with * alpha + value * (255 - alpha) + 127) / 255); };
    mix(out[0], b); mix(out[1], g); mix(out[2], r);
}
} // namespace

std::vector<uint8_t> rasterize(std::string_view path, uint32_t size, float box) {
    if (path.empty() || path.size() > 64 * 1024 || !size || size > 2048 || box <= 0) return {};
    std::vector<Edge> edges;
    if (!Flattener(path, box / static_cast<float>(size)).run(edges)) return {};
    // Four rows a pixel, exact coverage along each: smooth edges without a bitmap four times the size.
    constexpr int rows = 4;
    const float scale = static_cast<float>(size) / box;
    std::vector<std::vector<size_t>> starts(size); // Edges by the first pixel row they touch.
    for (size_t i = 0; i < edges.size(); ++i) {
        auto& edge = edges[i];
        edge.from.x *= scale; edge.from.y *= scale; edge.to.x *= scale; edge.to.y *= scale;
        const float top = std::min(edge.from.y, edge.to.y), bottom = std::max(edge.from.y, edge.to.y);
        if (top == bottom || bottom <= 0 || top >= static_cast<float>(size)) continue;
        starts[static_cast<size_t>(std::max(0.0f, top))].push_back(i);
    }
    std::vector<uint8_t> result(static_cast<size_t>(size) * size);
    std::vector<float> cover(size);
    std::vector<size_t> live;
    std::vector<std::pair<float, int>> crossings;
    for (uint32_t y = 0; y < size; ++y) {
        live.insert(live.end(), starts[y].begin(), starts[y].end());
        std::erase_if(live, [&](size_t i) { return std::max(edges[i].from.y, edges[i].to.y) <= static_cast<float>(y); });
        if (live.empty()) continue;
        std::fill(cover.begin(), cover.end(), 0.0f);
        for (int sub = 0; sub < rows; ++sub) {
            const float line = static_cast<float>(y) + (static_cast<float>(sub) + 0.5f) / rows;
            crossings.clear();
            for (const auto i : live) {
                const auto& [from, to] = edges[i];
                if ((from.y <= line) == (to.y <= line)) continue;
                crossings.emplace_back(from.x + (line - from.y) * (to.x - from.x) / (to.y - from.y), from.y < to.y ? 1 : -1);
            }
            std::sort(crossings.begin(), crossings.end());
            int winding = 0;
            for (size_t i = 0; i + 1 < crossings.size(); ++i) {
                winding += crossings[i].second;
                if (!winding) continue;
                const float left = std::clamp(crossings[i].first, 0.0f, static_cast<float>(size)), right = std::clamp(crossings[i + 1].first, 0.0f, static_cast<float>(size));
                if (right <= left) continue;
                const auto first = static_cast<uint32_t>(left), last = std::min(static_cast<uint32_t>(right), size - 1);
                for (uint32_t x = first; x <= last; ++x)
                    cover[x] += std::max(0.0f, std::min(right, static_cast<float>(x + 1)) - std::max(left, static_cast<float>(x))) / rows;
            }
        }
        for (uint32_t x = 0; x < size; ++x) result[static_cast<size_t>(y) * size + x] = static_cast<uint8_t>(std::lround(std::min(1.0f, cover[x]) * 255));
    }
    return result;
}

std::vector<uint8_t> markTile(std::string_view path, uint32_t tone, uint32_t ink, uint32_t width, uint32_t height) {
    const uint32_t size = std::min(width, height) * 46 / 100;
    const auto mark = rasterize(path, size);
    if (mark.empty()) return {};
    auto image = ground(tone, width, height);
    const uint32_t left = (width - size) / 2, top = (height - size) / 2;
    for (uint32_t y = 0; y < size; ++y)
        for (uint32_t x = 0; x < size; ++x)
            if (const auto alpha = mark[static_cast<size_t>(y) * size + x])
                blend(image.pixels.data() + (static_cast<size_t>(top + y) * width + left + x) * 4, channel(ink, 0), channel(ink, 8), channel(ink, 16), alpha);
    return image_codec::encodePng(image);
}

std::vector<uint8_t> iconTile(const image_codec::Image& icon, uint32_t width, uint32_t height) {
    if (!icon.width || !icon.height || icon.pixels.size() < static_cast<size_t>(icon.width) * icon.height * 4) return {};
    // Its average colour, weighted by how colourful each pixel is, and dark enough to stand on.
    double sum[3]{}, weight = 0;
    for (size_t i = 0; i + 3 < icon.pixels.size(); i += 4) {
        const auto* p = icon.pixels.data() + i;
        const int spread = std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]});
        const double share = p[3] / 255.0 * (0.05 + spread / 255.0);
        for (int c = 0; c < 3; ++c) sum[c] += p[c] * share;
        weight += share;
    }
    uint32_t tone = 0x26282c;
    if (weight > 0) {
        const double b = sum[0] / weight, g = sum[1] / weight, r = sum[2] / weight, light = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        const double factor = light > 62 ? 62 / light : 1;
        tone = static_cast<uint32_t>(r * factor) << 16 | static_cast<uint32_t>(g * factor) << 8 | static_cast<uint32_t>(b * factor);
    }
    auto image = ground(tone, width, height);
    const uint32_t size = std::min(width, height) * 58 / 100;
    const float fit = std::min(static_cast<float>(size) / icon.width, static_cast<float>(size) / icon.height);
    const auto w = std::max<uint32_t>(1, static_cast<uint32_t>(icon.width * fit)), h = std::max<uint32_t>(1, static_cast<uint32_t>(icon.height * fit));
    const uint32_t left = (width - w) / 2, top = (height - h) / 2;
    const auto at = [&](int x, int y) {
        x = std::clamp(x, 0, static_cast<int>(icon.width) - 1); y = std::clamp(y, 0, static_cast<int>(icon.height) - 1);
        return icon.pixels.data() + (static_cast<size_t>(y) * icon.width + static_cast<size_t>(x)) * 4;
    };
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            const float sx = (static_cast<float>(x) + 0.5f) / fit - 0.5f, sy = (static_cast<float>(y) + 0.5f) / fit - 0.5f;
            const int ix = static_cast<int>(std::floor(sx)), iy = static_cast<int>(std::floor(sy));
            const float fx = sx - static_cast<float>(ix), fy = sy - static_cast<float>(iy);
            float alpha = 0, colour[3]{};
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx) {
                    const auto* p = at(ix + dx, iy + dy);
                    const float share = (dx ? fx : 1 - fx) * (dy ? fy : 1 - fy) * p[3];
                    alpha += share;
                    for (int c = 0; c < 3; ++c) colour[c] += p[c] * share;
                }
            if (alpha < 0.5f) continue;
            blend(image.pixels.data() + (static_cast<size_t>(top + y) * width + left + x) * 4, static_cast<uint32_t>(colour[0] / alpha),
                  static_cast<uint32_t>(colour[1] / alpha), static_cast<uint32_t>(colour[2] / alpha), static_cast<uint32_t>(std::min(255.0f, alpha)));
        }
    return image_codec::encodePng(image);
}

std::vector<uint8_t> icnsPng(const std::vector<uint8_t>& bytes) {
    const auto word = [&](size_t at) { return static_cast<uint32_t>(bytes[at]) << 24 | static_cast<uint32_t>(bytes[at + 1]) << 16 | static_cast<uint32_t>(bytes[at + 2]) << 8 | bytes[at + 3]; };
    if (bytes.size() < 16 || std::string_view(reinterpret_cast<const char*>(bytes.data()), 4) != "icns") return {};
    size_t best = 0, best_size = 0;
    for (size_t at = 8; at + 8 <= bytes.size();) {
        const size_t length = word(at + 4);
        if (length < 8 || length > bytes.size() - at) break;
        const auto* data = bytes.data() + at + 8;
        if (length > 32 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G' && length - 8 > best_size) { best = at + 8; best_size = length - 8; }
        at += length;
    }
    if (!best_size) return {};
    return {bytes.begin() + static_cast<std::ptrdiff_t>(best), bytes.begin() + static_cast<std::ptrdiff_t>(best + best_size)};
}

namespace {
std::optional<image_codec::Image> decoded(const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) return std::nullopt;
    // 512 pixels are enough for the largest tile; a larger icon is averaged down.
    return image_codec::decode(bytes, [](const image_codec::Info& info) -> std::optional<image_codec::Size> {
        if (!info.width || !info.height || info.width > 4096 || info.height > 4096) return std::nullopt;
        const auto side = std::max(info.width, info.height);
        if (side <= 512) return image_codec::Size{info.width, info.height};
        return image_codec::Size{std::max<uint32_t>(1, info.width * 512 / side), std::max<uint32_t>(1, info.height * 512 / side)};
    });
}
}

#ifdef _WIN32
std::optional<image_codec::Image> programIcon(const std::filesystem::path& program, const std::string&) {
    HICON icon = nullptr;
    UINT id = 0;
    if (PrivateExtractIconsW(program.c_str(), 0, 256, 256, &icon, &id, 1, 0) != 1 || !icon) return std::nullopt;
    std::optional<image_codec::Image> result;
    ICONINFO info{};
    if (GetIconInfo(icon, &info)) {
        BITMAP bitmap{};
        if (info.hbmColor && GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap) && bitmap.bmWidth > 0 && bitmap.bmHeight > 0 && bitmap.bmWidth <= 1024) {
            image_codec::Image image;
            image.width = static_cast<uint32_t>(bitmap.bmWidth); image.height = static_cast<uint32_t>(bitmap.bmHeight);
            image.pixels.resize(static_cast<size_t>(image.width) * image.height * 4);
            BITMAPINFO header{};
            header.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            header.bmiHeader.biWidth = bitmap.bmWidth; header.bmiHeader.biHeight = -bitmap.bmHeight; // Top row first.
            header.bmiHeader.biPlanes = 1; header.bmiHeader.biBitCount = 32; header.bmiHeader.biCompression = BI_RGB;
            const HDC screen = GetDC(nullptr);
            const bool read = GetDIBits(screen, info.hbmColor, 0, image.height, image.pixels.data(), &header, DIB_RGB_COLORS) == bitmap.bmHeight;
            ReleaseDC(nullptr, screen);
            bool any = false; // An old icon without an alpha channel: opaque.
            for (size_t i = 3; i < image.pixels.size() && !any; i += 4) any = image.pixels[i] != 0;
            if (!any) for (size_t i = 3; i < image.pixels.size(); i += 4) image.pixels[i] = 255;
            if (read) result = std::move(image);
        }
        if (info.hbmColor) DeleteObject(info.hbmColor);
        if (info.hbmMask) DeleteObject(info.hbmMask);
    }
    DestroyIcon(icon);
    return result;
}
#else
std::optional<image_codec::Image> programIcon(const std::filesystem::path& program, const std::string& id) {
    std::error_code ec;
#ifdef __APPLE__
    (void)id;
    // The bundle's icon: AppIcon, the bundle's own name, else the largest one in Resources.
    auto bundle = program;
    while (!bundle.empty() && bundle.extension() != ".app" && bundle != bundle.root_path()) bundle = bundle.parent_path();
    if (bundle.extension() != ".app") return std::nullopt;
    std::filesystem::path chosen;
    uintmax_t largest = 0;
    int looked = 0;
    for (std::filesystem::directory_iterator it(bundle / "Contents" / "Resources", ec), end; !ec && it != end && ++looked < 4000; it.increment(ec)) {
        if (it->path().extension() != ".icns") continue;
        const auto stem = it->path().stem().string();
        if (stem == "AppIcon" || stem == bundle.stem().string()) { chosen = it->path(); break; }
        std::error_code one;
        if (const auto size = it->file_size(one); !one && size > largest) { largest = size; chosen = it->path(); }
    }
    return chosen.empty() ? std::nullopt : decoded(icnsPng(file_io::readBytes(chosen, 16 * 1024 * 1024)));
#else
    // The icon themes' largest PNG under the Flatpak's ID or the program's name.
    const auto name = id.empty() ? program.stem().string() : id;
    if (name.empty() || name.find('/') != name.npos) return std::nullopt;
    const char* home = std::getenv("HOME");
    std::vector<std::filesystem::path> roots{"/var/lib/flatpak/exports/share", "/usr/local/share", "/usr/share"};
    if (home && *home) { roots.insert(roots.begin(), std::filesystem::path(home) / ".local/share"); roots.insert(roots.begin(), std::filesystem::path(home) / ".local/share/flatpak/exports/share"); }
    for (const auto& root : roots) {
        for (const auto* size : {"512x512", "256x256", "192x192", "128x128"})
            if (const auto file = root / "icons/hicolor" / size / "apps" / (name + ".png"); std::filesystem::is_regular_file(file, ec))
                if (auto image = decoded(file_io::readBytes(file, 4 * 1024 * 1024))) return image;
        if (const auto file = root / "pixmaps" / (name + ".png"); std::filesystem::is_regular_file(file, ec))
            if (auto image = decoded(file_io::readBytes(file, 4 * 1024 * 1024))) return image;
    }
    return std::nullopt;
#endif
}
#endif

std::optional<Remote> parseRemote(std::string_view svg) {
    if (svg.size() > 64 * 1024 || svg.find("viewBox=\"0 0 24 24\"") == svg.npos) return std::nullopt;
    const auto value = [&](std::string_view name) -> std::string_view {
        const auto at = svg.find(name);
        if (at == svg.npos) return {};
        const auto end = svg.find('"', at + name.size());
        return end == svg.npos ? std::string_view{} : svg.substr(at + name.size(), end - at - name.size());
    };
    Remote result;
    result.path = std::string(value(" d=\""));
    const auto fill = value("fill=\"#");
    if (result.path.empty() || fill.size() != 6) return std::nullopt;
    for (const char c : fill) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return std::nullopt;
        result.tone = result.tone * 16 + static_cast<uint32_t>(std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : std::tolower(static_cast<unsigned char>(c)) - 'a' + 10);
    }
    return result;
}

std::vector<uint8_t> tile(const Game& game, ArtworkKind kind) {
    const auto size = kind == ArtworkKind::cover ? std::pair(512u, 512u) : kind == ArtworkKind::poster ? std::pair(600u, 900u) :
                      kind == ArtworkKind::landscape ? std::pair(920u, 430u) : std::pair(0u, 0u);
    if (!size.first) return {};
    const auto* mark = app_marks::find(game.source_id);
    if (!mark) mark = app_marks::named(game.name);
    if (mark && mark->path) return markTile(mark->path, mark->tone, mark->ink, size.first, size.second);
    // The program's own icon next: it is what the player knows it by; Simple Icons for one without any.
    const auto run = game.play_action->arguments.starts_with(L"run ") ? text_encoding::utf8Lenient(game.play_action->arguments.substr(4)) : std::string{};
    if (const auto icon = programIcon(game.play_action->target, run); icon && icon->width >= 64)
        if (auto bytes = iconTile(*icon, size.first, size.second); !bytes.empty()) return bytes;
    if (const auto slug = app_marks::slug(game.name); !slug.empty()) {
        const auto reply = httpGet(L"https://cdn.simpleicons.org/" + text_encoding::wide(slug), L"Accept: image/svg+xml\r\n", 64 * 1024);
        if (reply.status == 200 && !reply.truncated)
            if (const auto remote = parseRemote(std::string_view(reinterpret_cast<const char*>(reply.body.data()), reply.body.size()))) {
                // A white or yellow brand colour turns round: its mark dark on it.
                const double light = 0.2126 * channel(remote->tone, 16) + 0.7152 * channel(remote->tone, 8) + 0.0722 * channel(remote->tone, 0);
                if (auto bytes = markTile(remote->path, remote->tone, light > 170 ? 0x16181c : 0xffffff, size.first, size.second); !bytes.empty()) return bytes;
            }
    }
    return markTile(app_marks::generic, 0x2c3138, 0xd7dce4, size.first, size.second);
}
} // namespace app_art
