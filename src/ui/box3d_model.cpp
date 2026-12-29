#include "box3d_model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

namespace box3d {
namespace {
constexpr float half_pi = 1.57079633f;
struct V3 { float x = 0, y = 0, z = 0; };
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 unit(V3 a) { const float l = std::sqrt(dot(a, a)); return l > 0 ? a * (1 / l) : V3{0, 0, -1}; }
float mm(const Pose& pose) { return pose.height / (pose.make == Make::medium ? media_relief::measure(pose.thing).h : pose.make == Make::carton ? 240.0f : pose.make == Make::jewel ? 125.0f : 190.0f); }

// One point of the outline: which way it faces, its corner, and whether it lies on the spine's side (0) or has a rim (1).
// (ox, oy): how far along a straight edge from the corner, where the grid is finer (a carton).
struct Edge { float cx, cy, dx, dy, rim, ox = 0, oy = 0; };
struct Ring { float inset_rim, z_rim, inset_spine, z_spine; };
// A medium: its face raised as the relief says, cut along its outline on a fine grid, a wall round it and a plain back.
std::vector<Vertex> mediumShape(const Pose& pose) {
    namespace relief = media_relief;
    const auto size = relief::measure(pose.thing);
    const float deep = thickness(pose.thing), k = mm(pose), turn = std::min(deep * 0.30f, 1.4f);
    const int nx = 156, ny = std::max(48, static_cast<int>(std::lround(156 * size.h / size.w)));
    struct Node { float x, y, out, front, back; };
    std::vector<Node> nodes(static_cast<size_t>(nx + 3) * (ny + 3));
    const auto sample = [&](float x, float y) {
        const auto s = relief::detail::at(pose.thing, x, y);
        // Past the outline the relief says nothing: the edge keeps its lowest height.
        return Node{x, y, s.outline, std::max(s.height, -deep * 0.42f), relief::detail::rounded(s.outline, turn)};
    };
    for (int j = 0; j < ny + 3; ++j) for (int i = 0; i < nx + 3; ++i)
        nodes[static_cast<size_t>(j) * (nx + 3) + i] = sample((static_cast<float>(i) - 1) * size.w / nx, (static_cast<float>(j) - 1) * size.h / ny);
    std::vector<Vertex> out;
    const float hw = size.w * 0.5f, hh = size.h * 0.5f, hd = deep * 0.5f;
    const auto put = [&](const Node& n, float z, V3 normal, float part, float u, float v) {
        out.push_back({(n.x - hw) * k, (n.y - hh) * k, z * k, normal.x, normal.y, normal.z, u, v, part});
    };
    const auto lean = [&](const Node& n) { // The back's normal, from its rounded edge.
        const float d = 0.12f;
        const auto h = [&](float x, float y) { return relief::detail::rounded(relief::detail::at(pose.thing, x, y).outline, turn); };
        if (n.out < -turn - d) return V3{0, 0, 1};
        return unit({-(h(n.x + d, n.y) - h(n.x - d, n.y)) / (2 * d), -(h(n.x, n.y + d) - h(n.x, n.y - d)) / (2 * d), 1});
    };
    for (int j = 0; j < ny + 2; ++j) for (int i = 0; i < nx + 2; ++i) {
        const Node* corner[4]{&nodes[static_cast<size_t>(j) * (nx + 3) + i], &nodes[static_cast<size_t>(j) * (nx + 3) + i + 1],
                              &nodes[static_cast<size_t>(j + 1) * (nx + 3) + i + 1], &nodes[static_cast<size_t>(j + 1) * (nx + 3) + i]};
        std::array<Node, 8> polygon; std::array<bool, 8> cut{}; size_t count = 0;
        for (int c = 0; c < 4; ++c) {
            const Node &a = *corner[c], &b = *corner[(c + 1) % 4];
            if (a.out < 0) { polygon[count] = a; cut[count++] = false; }
            if ((a.out < 0) != (b.out < 0)) {
                float t0 = 0, t1 = 1; // The outline between them, by halving: it may be bent.
                Node m = a;
                for (int s = 0; s < 9; ++s) {
                    const float t = (t0 + t1) * 0.5f;
                    m = sample(std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t));
                    ((m.out < 0) == (a.out < 0) ? t0 : t1) = t;
                }
                m.back = -turn;
                polygon[count] = m; cut[count++] = true;
            }
        }
        if (count < 3) continue;
        for (size_t c = 1; c + 1 < count; ++c)
            for (const size_t q : {size_t{0}, c, c + 1}) put(polygon[q], -hd - polygon[q].front, {0, 0, -1}, part_front, polygon[q].x / size.w, polygon[q].y / size.h);
        for (size_t c = 1; c + 1 < count; ++c)
            for (const size_t q : {size_t{0}, c, c + 1}) put(polygon[q], hd + polygon[q].back, lean(polygon[q]), part_back, polygon[q].x / size.w, polygon[q].y / size.h);
        for (size_t c = 0; c < count; ++c) {
            const size_t e = (c + 1) % count;
            if (!cut[c] || !cut[e]) continue;
            const auto outward = [&](const Node& n) {
                const float d = 0.25f;
                const auto o = [&](float x, float y) { return relief::detail::at(pose.thing, x, y).outline; };
                return unit({o(n.x + d, n.y) - o(n.x - d, n.y), o(n.x, n.y + d) - o(n.x, n.y - d), 0});
            };
            const V3 na = outward(polygon[c]), nb = outward(polygon[e]);
            const bool foot = na.y + nb.y > 1.6f; // Its lower edge: where the contacts are.
            const float part = foot ? part_spine : part_side;
            const auto wall = [&](const Node& n, V3 normal, bool back) { put(n, back ? hd + n.back : -hd - n.front, normal, part, n.x / size.w, back ? 1.0f : 0.0f); };
            wall(polygon[c], na, false); wall(polygon[e], nb, false); wall(polygon[c], na, true);
            wall(polygon[e], nb, false); wall(polygon[e], nb, true); wall(polygon[c], na, true);
        }
    }
    return out;
}
}

float thickness(media_relief::Shape shape) {
    using media_relief::Shape;
    switch (shape) {
    case Shape::n64: return 18.5f;
    case Shape::snes: return 20;
    case Shape::nes: return 17;
    case Shape::gameboy: return 7.8f;
    case Shape::gba: return 8;
    case Shape::mega: return 17;
    case Shape::card: return 3.3f;
    case Shape::ds: return 3.8f;
    case Shape::floppy35: return 3.3f;
    case Shape::umd: return 4.2f;
    case Shape::famicom: return 17;
    case Shape::atari: return 19;
    case Shape::gbc: return 7.8f;
    case Shape::n3ds: return 3.8f;
    case Shape::vita: return 2.2f;
    case Shape::cassette: return 10.5f;
    case Shape::hucard: return 2.1f;
    case Shape::aes: return 31;
    case Shape::fds: return 4;
    default: return 1.6f;
    }
}

Surface surface(media_relief::Shape shape, int side) {
    const auto made = media_relief::build(shape, side);
    const int edge = static_cast<int>(std::lround(media_relief::margin(shape) * made.scale));
    Surface out;
    out.width = std::max(1, made.w - 2 * edge); out.height = std::max(1, made.h - 2 * edge);
    out.relief.resize(static_cast<size_t>(out.width) * out.height * 4); out.material.resize(out.relief.size());
    const auto pack = [](float v) { return static_cast<uint8_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f)); };
    for (int y = 0; y < out.height; ++y) for (int x = 0; x < out.width; ++x) {
        const auto& p = made.points[static_cast<size_t>(y + edge) * made.w + x + edge];
        const size_t i = (static_cast<size_t>(y) * out.width + x) * 4;
        out.relief[i] = pack(p.shade); out.relief[i + 1] = pack(0.5f + p.ny / relief_lean * 0.5f); out.relief[i + 2] = pack(0.5f + p.nx / relief_lean * 0.5f); out.relief[i + 3] = 255;
        out.material[i] = p.surface == media_relief::film ? 255 : p.surface == media_relief::hole ? 128 : 0;
        out.material[i + 1] = p.surface == media_relief::steel ? 255 : 0; out.material[i + 2] = pack(p.label); out.material[i + 3] = 255;
    }
    return out;
}

bool sameShape(const Pose& a, const Pose& b) {
    return a.width == b.width && a.height == b.height && a.depth == b.depth && a.corner == b.corner && a.border == b.border && a.make == b.make && a.thing == b.thing &&
           (a.make != Make::carton || (a.seed == b.seed && a.wear == b.wear));
}

std::vector<Dent> dents(const Pose& pose) {
    std::vector<Dent> out;
    if (pose.make != Make::carton || pose.wear < 0.2f) return out; // A nearly new one has its corners whole.
    std::mt19937 random(pose.seed * 2654435761u + 91);
    const auto any = [&](float from, float to) { return from + (to - from) * static_cast<float>(random() >> 8) / 16777216.0f; };
    const int count = any(0, 1) < 0.45f ? 2 : 1;
    for (int i = 0; i < count; ++i) {
        Dent dent;
        dent.corner = static_cast<int>(random() >> 30) + (any(0, 1) < 0.25f ? 4 : 0); // Mostly at the front.
        dent.depth = any(1.2f, 3.0f) * (0.4f + 0.6f * pose.wear); dent.reach = any(8.0f, 14.0f);
        if (out.empty() || out.front().corner != dent.corner) out.push_back(dent);
    }
    return out;
}

std::vector<Vertex> shape(const Pose& pose) {
    if (pose.make == Make::medium) return mediumShape(pose);
    const float unit_mm = mm(pose), hw = pose.width * 0.5f, hh = pose.height * 0.5f, hd = pose.depth * 0.5f;
    const bool keep = pose.make == Make::keep, carton = pose.make == Make::carton;
    const float rim = keep ? std::max(pose.border * pose.width, unit_mm * 1.2f) : 0; // The raised rim's width.
    const float step = keep ? std::min(unit_mm * 0.55f, hd * 0.2f) : 0;              // How deep the print lies in it.
    const float bevel = std::min(carton ? unit_mm * 0.55f : keep ? unit_mm * 0.8f : unit_mm * 0.45f, hd * 0.35f);
    const float round = std::min(keep ? unit_mm * 2.1f : bevel, hd * 0.6f);          // The spine's edges.
    const float corner = std::clamp(carton ? unit_mm * 0.8f : pose.corner, bevel * 1.2f, std::min(hw, hh) * 0.3f);

    constexpr int arc = 10;
    const bool worn = carton && pose.wear > 0;
    constexpr std::array<float, 6> finer{1.5f, 3.5f, 6.0f, 9.0f, 12.0f, 16.0f}; // Millimetres from a worn carton's corners and edges.
    std::vector<Edge> outline;
    const float sx[4]{1, -1, -1, 1}, sy[4]{-1, -1, 1, 1};
    for (int k = 0; k < 4; ++k) {
        if (worn) for (size_t f = finer.size(); f-- > 0;) { // Along the edge that comes to this corner.
            const float dx = k == 0 ? 1.0f : k == 2 ? -1.0f : 0.0f, dy = k == 1 ? -1.0f : k == 3 ? 1.0f : 0.0f;
            outline.push_back({sx[k], sy[k], dx, dy, dx < 0 ? 0.0f : 1.0f, -dy * finer[f] * unit_mm, dx * finer[f] * unit_mm});
        }
        for (int s = 0; s <= arc; ++s) {
            const float a = -(static_cast<float>(k) + static_cast<float>(s) / arc) * half_pi;
            const float dx = std::cos(a), dy = std::sin(a);
            const float side = std::clamp(-dx, 0.0f, 1.0f); // 1: faces the spine's way.
            const float t = std::clamp((side - 0.35f) / 0.6f, 0.0f, 1.0f);
            outline.push_back({sx[k], sy[k], dx, dy, 1 - t * t * (3 - 2 * t)});
        }
        if (worn) for (const float f : finer) { // And along the one that leaves it.
            const float dx = k == 1 ? -1.0f : k == 3 ? 1.0f : 0.0f, dy = k == 0 ? -1.0f : k == 2 ? 1.0f : 0.0f;
            outline.push_back({sx[k], sy[k], dx, dy, dx < 0 ? 0.0f : 1.0f, dy * f * unit_mm, -dx * f * unit_mm});
        }
    }
    // From the middle of the thickness to the print: the seam, the wall, the edge, the rim, the step down to the print.
    std::vector<Ring> rings;
    if (keep) {
        const float gap = unit_mm * 0.28f;
        rings.push_back({unit_mm * 0.45f, 0, 0, 0});
        rings.push_back({unit_mm * 0.45f, gap * 0.55f, 0, gap * 0.55f});
        rings.push_back({unit_mm * 0.08f, gap, 0, gap});
        rings.push_back({0, gap * 1.35f, 0, gap * 1.35f});
    } else rings.push_back({0, 0, 0, 0});
    if (worn) for (size_t f = finer.size(); f-- > 0;)
        if (const float z = hd - finer[f] * unit_mm; z > unit_mm && z < hd - std::max(bevel, round) - unit_mm * 0.2f) rings.push_back({0, z, 0, z});
    constexpr int turn = 7, down = 4;
    for (int j = 0; j <= turn; ++j) {
        const float a = static_cast<float>(j) / turn * half_pi, b = static_cast<float>(j) / (turn + (keep ? down + 1 : 0)) * half_pi;
        rings.push_back({bevel * (1 - std::cos(a)), hd - bevel + bevel * std::sin(a), round * (1 - std::cos(b)), hd - step - round + round * std::sin(b)});
    }
    if (keep)
        for (int j = 0; j <= down; ++j) {
            const float t = static_cast<float>(j) / down, b = static_cast<float>(turn + 1 + j) / (turn + down + 1) * half_pi;
            const float s = t * t * (3 - 2 * t);
            rings.push_back({std::max(rim - unit_mm * 0.5f, bevel) + unit_mm * 0.5f * t, hd - step * s, round * (1 - std::cos(b)), hd - step - round + round * std::sin(b)});
        }
    if (worn) for (const float f : finer) if (f * unit_mm > bevel) rings.push_back({f * unit_mm, hd, f * unit_mm, hd});
    const size_t count = outline.size(), levels = rings.size();
    // A crushed corner: pushed in towards the box's middle, uneven as paper folds.
    const auto crushed = dents(pose);
    const auto dented = [&](V3 p) {
        for (const auto& dent : crushed) {
            const V3 at{dent.corner & 1 ? hw : -hw, dent.corner & 2 ? hh : -hh, dent.corner & 4 ? hd : -hd};
            const V3 from = (p - at) * (1 / unit_mm);
            const float far_ = std::sqrt(dot(from, from));
            if (far_ >= dent.reach) continue;
            const float near_ = 1 - far_ / dent.reach, fold = 0.82f + 0.18f * std::sin(from.x * 1.1f + from.y * 0.7f + from.z * 1.6f + static_cast<float>(pose.seed % 7));
            const V3 in{at.x > 0 ? -0.62f : 0.62f, at.y > 0 ? -0.62f : 0.62f, at.z > 0 ? -0.48f : 0.48f};
            p = p + in * (dent.depth * unit_mm * near_ * near_ * fold);
        }
        return p;
    };
    const auto at = [&](const Edge& e, const Ring& ring, float sign) {
        const float inset = std::lerp(ring.inset_spine, ring.inset_rim, e.rim), z = std::lerp(ring.z_spine, ring.z_rim, e.rim);
        const float least = std::min(corner * 0.25f, bevel), radius = std::max(corner - inset, least), shift = std::max(0.0f, inset + least - corner);
        return V3{e.cx * (hw - corner - shift) + e.dx * radius + e.ox, e.cy * (hh - corner - shift) + e.dy * radius + e.oy, sign * z};
    };

    std::vector<Vertex> out;
    const auto uv = [&](V3 p, float part) -> std::array<float, 2> {
        const float v = (p.y + hh) / pose.height;
        if (part == part_back) return {(hw - p.x) / pose.width, v};
        if (part == part_spine) return {std::clamp((p.z + hd) / pose.depth, 0.0f, 1.0f), v};
        if (part == part_side) return {std::clamp((hd - p.z) / pose.depth, 0.0f, 1.0f), v};
        if (part == part_lid) return {(p.x + hw) / pose.width, (p.z + hd) / pose.depth};
        return {(p.x + hw) / pose.width, v};
    };
    // The print is bent with the cardboard: its place is the one before.
    const auto put = [&](V3 p, V3 before, V3 n, float part) { const auto t = uv(before, part); out.push_back({p.x, p.y, p.z, n.x, n.y, n.z, t[0], t[1], part}); };

    for (const float sign : {-1.0f, 1.0f}) { // Its front half, its back half.
        std::vector<V3> points(count * levels), normals(count * levels);
        for (size_t j = 0; j < levels; ++j) for (size_t i = 0; i < count; ++i) points[j * count + i] = at(outline[i], rings[j], sign);
        const auto before = points;
        if (!crushed.empty()) for (auto& p : points) p = dented(p);
        const auto each = [&](const auto& use) {
            for (size_t j = 0; j + 1 < levels; ++j)
                for (size_t i = 0; i < count; ++i) {
                    const size_t a = j * count + i, b = j * count + (i + 1) % count, c = a + count, d = b + count;
                    use(a, b, c, i, j); use(b, d, c, i, j);
                }
        };
        each([&](size_t a, size_t b, size_t c, size_t, size_t) {
            const V3 n = cross(points[b] - points[a], points[c] - points[a]) * -sign;
            for (const size_t k : {a, b, c}) normals[k] = normals[k] + n;
        });
        const size_t last = (levels - 1) * count;
        for (size_t i = 0; i < count; ++i) normals[last + i] = normals[last + i] * 0.0f + V3{0, 0, sign}; // Where the flat print begins.
        for (size_t i = 0; i < count; ++i) { // The two halves meet: no crease of light in the middle.
            normals[i].z = 0;
        }
        for (auto& n : normals) n = unit(n);
        const float flat = sign < 0 ? part_front : part_back;
        each([&](size_t a, size_t b, size_t c, size_t i, size_t j) {
            const auto& e = outline[i]; const auto& f = outline[(i + 1) % count];
            const float dx = e.dx + f.dx, dy = e.dy + f.dy;
            const bool spine = keep ? e.rim + f.rim < 1.0f : dx < 0 && std::abs(dx) > std::abs(dy);
            const bool edge = std::abs(before[a].z) + std::abs(before[c].z) > 2 * (hd - step - round * 0.45f);
            float part = part_plastic;
            if (spine) part = edge ? flat : part_spine;
            else if (carton) part = std::abs(before[c].z) > hd - bevel * 0.5f ? flat : dx > 0 && std::abs(dx) > std::abs(dy) ? part_side : part_lid;
            (void)j;
            for (const size_t k : {a, b, c}) put(points[k], before[k], normals[k], part);
        });
        const V3 middle{0, 0, points[last].z};
        for (size_t i = 0; i < count; ++i) {
            put(middle, middle, {0, 0, sign}, flat);
            put(points[last + i], before[last + i], {0, 0, sign}, flat);
            put(points[last + (i + 1) % count], before[last + (i + 1) % count], {0, 0, sign}, flat);
        }
    }
    return out;
}

std::vector<uint8_t> film(uint32_t seed) {
    // Height in a square one case tall, sampled on a grid: long pillows, creases pulled from the corners and the spine,
    // a faint ripple. Its slope is what the lamps see.
    constexpr int n = film_size;
    std::mt19937 random(seed * 2654435761u + 17);
    const auto any = [&](float from, float to) { return from + (to - from) * static_cast<float>(random() >> 8) / 16777216.0f; };
    std::vector<float> height(static_cast<size_t>(n) * n);
    struct Wave { float kx, ky, phase, size; };
    std::vector<Wave> waves;
    for (int i = 0; i < 9; ++i) { const float a = any(0, 6.2832f), k = std::floor(any(1, 4)); waves.push_back({std::round(std::cos(a) * k), std::round(std::sin(a) * k), any(0, 6.2832f), 0.0052f / (1 + k * k)}); }
    for (int i = 0; i < 16; ++i) { const float a = any(0, 6.2832f), k = any(4, 9); waves.push_back({std::round(std::cos(a) * k), std::round(std::sin(a) * k), any(0, 6.2832f), 0.0028f / (k * k)}); }
    for (int i = 0; i < 18; ++i) { const float a = any(0, 6.2832f), k = any(24, 60); waves.push_back({std::round(std::cos(a) * k), std::round(std::sin(a) * k), any(0, 6.2832f), 0.0010f / (k * k)}); }
    // A crease: a soft ridge along a slightly bent line, strongest at its root.
    struct Crease { float x, y, dx, dy, length, wide, size, bend; };
    std::vector<Crease> creases;
    for (int i = 0; i < 26; ++i) {
        const int from = static_cast<int>(any(0, 6));
        float x = 0, y = 0, a = 0;
        if (from < 2) { x = 0.01f; y = any(0.04f, 0.96f); a = any(-0.5f, 0.5f); }               // From the spine.
        else if (from == 2) { x = any(0.02f, 0.12f); y = 0.01f; a = any(0.5f, 1.4f); }           // From the corners.
        else if (from == 3) { x = any(0.02f, 0.12f); y = 0.99f; a = any(-1.4f, -0.5f); }
        else if (from == 4) { x = any(0.5f, 0.72f); y = any(0.0f, 1.0f) < 0.5f ? 0.01f : 0.99f; a = y < 0.5f ? any(1.4f, 2.6f) : any(-2.6f, -1.4f); }
        else { x = any(0.1f, 0.6f); y = any(0.1f, 0.9f); a = any(0, 6.2832f); }
        creases.push_back({x, y, std::cos(a), std::sin(a), any(0.10f, 0.42f), any(0.006f, 0.020f), any(0.0002f, 0.0009f) * (any(0, 1) < 0.5f ? -1.0f : 1.0f), any(-0.25f, 0.25f)});
    }
    std::vector<float> sines(waves.size() * n * 2), cosines(waves.size() * n * 2);
    for (size_t w = 0; w < waves.size(); ++w)
        for (int i = 0; i < n; ++i) {
            const float t = 6.2831853f * static_cast<float>(i) / n;
            sines[(w * 2) * n + i] = std::sin(waves[w].kx * t); cosines[(w * 2) * n + i] = std::cos(waves[w].kx * t);
            sines[(w * 2 + 1) * n + i] = std::sin(waves[w].ky * t + waves[w].phase); cosines[(w * 2 + 1) * n + i] = std::cos(waves[w].ky * t + waves[w].phase);
        }
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            float h = 0;
            for (size_t w = 0; w < waves.size(); ++w)
                h += waves[w].size * (sines[(w * 2) * n + x] * cosines[(w * 2 + 1) * n + y] + cosines[(w * 2) * n + x] * sines[(w * 2 + 1) * n + y]);
            height[static_cast<size_t>(y) * n + x] = h;
        }
    for (const auto& c : creases) {
        const float reach = c.length + c.wide * 4;
        const int x0 = std::clamp(static_cast<int>((c.x - reach) * n), 0, n - 1), x1 = std::clamp(static_cast<int>((c.x + reach) * n), 0, n - 1);
        const int y0 = std::clamp(static_cast<int>((c.y - reach) * n), 0, n - 1), y1 = std::clamp(static_cast<int>((c.y + reach) * n), 0, n - 1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float px = static_cast<float>(x) / n - c.x, py = static_cast<float>(y) / n - c.y;
                const float along = px * c.dx + py * c.dy, t = along / c.length;
                if (t < -0.15f || t > 1) continue;
                const float across = py * c.dx - px * c.dy - c.bend * along * along / c.length, wide = c.wide * (0.6f + 0.9f * std::max(0.0f, t));
                const float fade = t < 0 ? 1 + t / 0.15f : (1 - t) * (1 - t);
                height[static_cast<size_t>(y) * n + x] += c.size * fade * std::exp(-across * across / (wide * wide));
            }
    }
    std::vector<uint8_t> out(static_cast<size_t>(n) * n * 4);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const auto h = [&](int i, int j) { return height[static_cast<size_t>((j + n) % n) * n + (i + n) % n]; };
            const float lean_x = (h(x + 1, y) - h(x - 1, y)) * n * 0.5f, lean_y = (h(x, y + 1) - h(x, y - 1)) * n * 0.5f;
            auto* p = &out[(static_cast<size_t>(y) * n + x) * 4];
            const auto pack = [](float v) { return static_cast<uint8_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f)); };
            p[0] = static_cast<uint8_t>(random() >> 24);
            p[1] = pack(0.5f + lean_y / film_lean * 0.5f);
            p[2] = pack(0.5f + lean_x / film_lean * 0.5f);
            p[3] = 255;
        }
    return out;
}

namespace {
struct Turn { float cy, sy, cp, sp; };
Turn turnOf(const Pose& pose) { return {std::cos(pose.yaw), std::sin(pose.yaw), std::cos(pose.pitch), std::sin(pose.pitch)}; }
// How far down its lowest corner is.
float lowest(const Pose& pose) {
    const auto t = turnOf(pose);
    float low = 0;
    for (const float x : {-0.5f, 0.5f}) for (const float y : {-0.5f, 0.5f}) for (const float z : {-0.5f, 0.5f}) {
        const float px = x * pose.width, py = y * pose.height, pz = z * pose.depth;
        low = std::max(low, py * t.cp - (px * t.sy + pz * t.cy) * -t.sp);
    }
    return low;
}
}

Frame frame(const Pose& pose) {
    const float around = std::sqrt(pose.width * pose.width + pose.depth * pose.depth), tall = std::sqrt(pose.height * pose.height + pose.depth * pose.depth);
    const float below = pose.floor > 0 ? pose.height * 0.30f : 0;
    return {std::ceil(around * 1.30f), std::ceil(tall * 1.20f + below), std::round(below * 0.5f)};
}

Constants constants(const Pose& pose, const Frame& frame, bool mirrored) {
    Constants c{};
    // Scaled so the front at rest projects to exactly width x height.
    const float eye = std::max(pose.eye, pose.height), scale = eye / (eye + pose.depth * 0.5f);
    const auto t = turnOf(pose);
    const float m[16] = {
        scale * t.cy, scale * (t.sy * t.sp), scale * (t.sy * t.cp), 0,
        0, scale * t.cp, scale * -t.sp, 0,
        scale * -t.sy, scale * (t.cy * t.sp), scale * (t.cy * t.cp), 0,
        0, 0, 0, 1,
    };
    std::copy(std::begin(m), std::end(m), c.model);
    const float radius = 0.5f * std::sqrt(pose.width * pose.width + pose.height * pose.height + pose.depth * pose.depth);
    const float near_plane = std::max(1.0f, eye - radius * 1.3f), far_plane = eye + radius * 1.3f;
    c.projection[0] = eye / (frame.width * 0.5f);
    c.projection[1] = eye / (frame.height * 0.5f);
    c.projection[2] = far_plane / (far_plane - near_plane);
    c.projection[3] = -near_plane * far_plane / (far_plane - near_plane);
    c.camera[0] = eye; c.camera[1] = pose.light; c.camera[2] = frame.lift / (frame.height * 0.5f); c.camera[3] = pose.height / pose.width;
    std::copy(std::begin(pose.plastic), std::end(pose.plastic), c.plastic); c.plastic[3] = pose.clear;
    c.look[0] = static_cast<float>(pose.make); c.look[1] = pose.border;
    c.look[2] = pose.make == Make::keep ? 1.0f : pose.make == Make::jewel ? 0.05f : 0.22f;
    c.look[3] = mm(pose) / pose.height;
    if (pose.make == Make::medium) { // The contacts in its foot: how wide, how many.
        using media_relief::Shape;
        const auto thing = pose.thing;
        c.look[1] = thing == Shape::n64 ? 0.29f : thing == Shape::snes ? 0.36f : thing == Shape::nes ? 0.41f : thing == Shape::mega ? 0.40f :
                    thing == Shape::gameboy || thing == Shape::gba || thing == Shape::gbc ? 0.43f : thing == Shape::famicom || thing == Shape::aes ? 0.38f : thing == Shape::atari ? 0.33f : 0.0f;
        if (thing == Shape::umd) c.plastic[3] = 2; // Its disc shows through a window, and bare at the back.
        c.look[2] = thing == Shape::n64 ? 25.0f : thing == Shape::snes ? 31.0f : thing == Shape::nes ? 36.0f : thing == Shape::famicom ? 30.0f : thing == Shape::aes ? 60.0f : thing == Shape::atari ? 12.0f : 32.0f;
    }
    const auto crushed = dents(pose);
    c.wear[0] = static_cast<float>(pose.seed % 509); c.wear[1] = pose.make == Make::carton ? pose.wear : 0;
    c.wear[2] = !crushed.empty() ? static_cast<float>(crushed[0].corner) : -1; c.wear[3] = crushed.size() > 1 ? static_cast<float>(crushed[1].corner) : -1;
    c.floor[0] = mirrored ? 1.0f : 0.0f; c.floor[1] = lowest(pose) * scale; c.floor[2] = pose.height * 0.26f; c.floor[3] = pose.floor;
    return c;
}
}
