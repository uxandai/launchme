// The shape of a game's box (box3d_model.hpp): a carton's crushed corners, the same for one game, closed all round.
#include "../src/ui/box3d_model.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <tuple>

namespace {
int run() {
    box3d::Pose carton;
    carton.make = box3d::Make::carton;
    carton.width = 200; carton.height = 240; carton.depth = 40; carton.seed = 7;
    const auto fresh = box3d::shape(carton);
    if (fresh.empty() || !box3d::dents(carton).empty()) return 1;
    auto old = carton; old.wear = 1;
    if (box3d::sameShape(carton, old)) return 2;
    std::set<int> corners;
    for (uint32_t seed = 0; seed < 60; ++seed) {
        old.seed = seed;
        const auto dents = box3d::dents(old);
        if (dents.empty() || dents.size() > 2) return 3;
        for (const auto& dent : dents) {
            if (dent.corner < 0 || dent.corner > 7 || dent.depth < 1 || dent.depth > 3.1f || dent.reach < dent.depth * 2) return 4;
            corners.insert(dent.corner);
        }
        const auto worn = box3d::shape(old);
        // Every corner stands where it did but the crushed ones, and nothing goes out of the box.
        for (int corner = 0; corner < 8; ++corner) {
            const float x = corner & 1 ? 100.0f : -100.0f, y = corner & 2 ? 120.0f : -120.0f, z = corner & 4 ? 20.0f : -20.0f;
            float nearest = 1e9f;
            for (const auto& v : worn) nearest = std::min(nearest, std::hypot(v.x - x, v.y - y, v.z - z));
            const bool crushed = std::any_of(dents.begin(), dents.end(), [&](const auto& dent) { return dent.corner == corner; });
            if (crushed ? nearest < 0.9f : nearest > 1.0f) { std::cerr << "seed " << seed << " corner " << corner << " " << nearest << '\n'; return 5; }
        }
        // Closed: each edge of a triangle is another one's too.
        std::map<std::tuple<int, int, int, int, int, int>, int> edges;
        for (size_t i = 0; i + 2 < worn.size(); i += 3)
            for (int k = 0; k < 3; ++k) {
                const auto& a = worn[i + static_cast<size_t>(k)]; const auto& b = worn[i + static_cast<size_t>((k + 1) % 3)];
                const auto at = [](const auto& v) { return std::tuple(static_cast<int>(std::lround(v.x * 500)), static_cast<int>(std::lround(v.y * 500)), static_cast<int>(std::lround(v.z * 500))); };
                const auto from = at(a), to = at(b);
                if (from != to) ++edges[std::tuple_cat(std::min(from, to), std::max(from, to))];
            }
        for (const auto& [edge, count] : edges) if (count % 2) { std::cerr << "seed " << seed << ": an open edge\n"; return 6; }
        for (const auto& v : worn) {
            if (std::abs(v.x) > 100.1f || std::abs(v.y) > 120.1f || std::abs(v.z) > 20.1f || v.u < -0.001f || v.u > 1.001f || v.v < -0.001f || v.v > 1.001f) return 7;
            if (const float length = std::hypot(v.nx, v.ny, v.nz); std::abs(length - 1) > 0.01f) return 8;
        }
    }
    if (corners.size() < 6) return 9;
    auto other = old; other.seed += 1;
    if (box3d::sameShape(old, other)) return 10; // Another game's carton is worn elsewhere.
    auto turned = old; turned.yaw = 1;
    if (!box3d::sameShape(old, turned)) return 11;
    auto keep = carton; keep.make = box3d::Make::keep; keep.border = 0.03f; keep.corner = 3;
    auto keep_other = keep; keep_other.seed = 9; keep_other.wear = 1;
    if (!box3d::sameShape(keep, keep_other) || !box3d::dents(keep_other).empty()) return 12;
    const auto frame = box3d::frame(old);
    if (box3d::constants(keep_other, frame, false).wear[1] != 0 || box3d::constants(old, frame, false).wear[2] < 0) return 13;
    return 0;
}
}

int main() {
    const int code = run();
    if (code) std::cerr << "box3d test failed at " << code << '\n';
    return code;
}
