// One console of Gablota's pack (src/ui/console_model.hpp) from the plain mesh consoles.py takes out of its CAD model:
// what cannot be seen from outside goes, the rest is simplified and its shadowing baked, then written as .lmc.
//   build <mesh.bin> <out.lmc> <triangles> [<texture.jpg>...]
// Needs meshoptimizer's sources (MIT, https://github.com/zeux/meshoptimizer), see consoles.py.
#include "../../src/ui/console_model.hpp"
#include "meshoptimizer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace {
struct V { float x, y, z, nx, ny, nz; uint32_t m; float u, v; };
struct Mesh { std::vector<console_model::Material> materials; std::vector<V> vertices; std::vector<uint32_t> indices; };

template <class T> void put(std::vector<uint8_t>& out, T value) {
    const auto* p = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), p, p + sizeof(T));
}

struct Frame { float r[3], u[3], d[3]; }; // `d` points from the model to the viewer.
Frame frameOf(int i, int n) {
    const float y = 1 - 2 * (static_cast<float>(i) + 0.5f) / static_cast<float>(n), k = std::sqrt(std::max(0.0f, 1 - y * y)), a = 2.39996323f * static_cast<float>(i);
    Frame f{};
    f.d[0] = std::cos(a) * k; f.d[1] = y; f.d[2] = std::sin(a) * k;
    const float h[3] = {std::abs(y) > 0.9f ? 1.0f : 0.0f, std::abs(y) > 0.9f ? 0.0f : 1.0f, 0};
    f.r[0] = h[1] * f.d[2] - h[2] * f.d[1]; f.r[1] = h[2] * f.d[0] - h[0] * f.d[2]; f.r[2] = h[0] * f.d[1] - h[1] * f.d[0];
    const float l = std::sqrt(f.r[0] * f.r[0] + f.r[1] * f.r[1] + f.r[2] * f.r[2]);
    for (auto& c : f.r) c /= l;
    f.u[0] = f.d[1] * f.r[2] - f.d[2] * f.r[1]; f.u[1] = f.d[2] * f.r[0] - f.d[0] * f.r[2]; f.u[2] = f.d[0] * f.r[1] - f.d[1] * f.r[0];
    return f;
}
float along(const float* a, float x, float y, float z) { return a[0] * x + a[1] * y + a[2] * z; }

// Whether a face is turned to the viewer. The others are never seen (the parts are solid), yet lie a hair behind thin walls.
bool faces(const Mesh& mesh, uint32_t t, const Frame& f) {
    float n = 0;
    for (int k = 0; k < 3; ++k) { const auto& v = mesh.vertices[mesh.indices[t * 3 + k]]; n += along(f.d, v.nx, v.ny, v.nz); }
    return n > 0;
}

// The depths seen from one side (larger: nearer), and whose they are.
void seen(const Mesh& mesh, const Frame& f, int side, std::vector<float>& depth, std::vector<uint32_t>* owner) {
    depth.assign(static_cast<size_t>(side) * side, -1e9f);
    if (owner) owner->assign(depth.size(), 0xFFFFFFFF);
    std::vector<float> p(mesh.vertices.size() * 3);
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& v = mesh.vertices[i];
        p[i * 3] = (along(f.r, v.x, v.y, v.z) * 0.499f + 0.5f) * side; p[i * 3 + 1] = (along(f.u, v.x, v.y, v.z) * 0.499f + 0.5f) * side; p[i * 3 + 2] = along(f.d, v.x, v.y, v.z);
    }
    for (uint32_t t = 0; t < mesh.indices.size() / 3; ++t) {
        const float *a = &p[mesh.indices[t * 3] * 3], *b = &p[mesh.indices[t * 3 + 1] * 3], *c = &p[mesh.indices[t * 3 + 2] * 3];
        const float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        if (std::abs(area) < 1e-9f || !faces(mesh, t, f)) continue;
        const int x0 = std::max(0, static_cast<int>(std::ceil(std::min({a[0], b[0], c[0]}) - 0.5f))), x1 = std::min(side - 1, static_cast<int>(std::floor(std::max({a[0], b[0], c[0]}) - 0.5f)));
        const int y0 = std::max(0, static_cast<int>(std::ceil(std::min({a[1], b[1], c[1]}) - 0.5f))), y1 = std::min(side - 1, static_cast<int>(std::floor(std::max({a[1], b[1], c[1]}) - 0.5f)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float dx = x + 0.5f - a[0], dy = y + 0.5f - a[1];
                const float wb = (dx * (c[1] - a[1]) - dy * (c[0] - a[0])) / area, wc = (dy * (b[0] - a[0]) - dx * (b[1] - a[1])) / area;
                if (wb < 0 || wc < 0 || wb + wc > 1) continue;
                const float d = a[2] + (b[2] - a[2]) * wb + (c[2] - a[2]) * wc;
                auto& kept = depth[static_cast<size_t>(y) * side + x];
                if (d > kept) { kept = d; if (owner) (*owner)[static_cast<size_t>(y) * side + x] = t; }
            }
    }
}

void weld(Mesh& mesh) {
    std::vector<unsigned> remap(mesh.vertices.size());
    const size_t unique = meshopt_generateVertexRemap(remap.data(), mesh.indices.data(), mesh.indices.size(), mesh.vertices.data(), mesh.vertices.size(), sizeof(V));
    std::vector<V> vertices(unique);
    meshopt_remapVertexBuffer(vertices.data(), mesh.vertices.data(), mesh.vertices.size(), sizeof(V), remap.data());
    meshopt_remapIndexBuffer(mesh.indices.data(), mesh.indices.data(), mesh.indices.size(), remap.data());
    mesh.vertices = std::move(vertices);
}

template <class Work> void directions(int n, const Work& work) {
    std::atomic<int> next = 0;
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency() - 2); ++i)
        threads.emplace_back([&] { for (int d; (d = next++) < n;) work(d); });
    for (auto& t : threads) t.join();
}

// What shines faces a degree or so off here and there, and a mirror doubles it: each direction there is taken from a plane laid
// through those round it on the same gently bending surface. Flat faces and tight roundings stay as they are.
void polish(Mesh& mesh) {
    constexpr float reach = 0.11f, shine = 0.30f;
    const auto cell = [](float x, float y, float z) {
        return (static_cast<uint64_t>(static_cast<int>(std::floor(x / reach)) + 512) << 20) | (static_cast<uint64_t>(static_cast<int>(std::floor(y / reach)) + 512) << 10) | static_cast<uint64_t>(static_cast<int>(std::floor(z / reach)) + 512);
    };
    std::unordered_map<uint64_t, std::vector<uint32_t>> cells;
    std::vector<uint32_t> shining;
    for (uint32_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& v = mesh.vertices[i];
        if (mesh.materials[v.m].rough < shine) { cells[cell(v.x, v.y, v.z)].push_back(i); shining.push_back(i); }
    }
    const auto before = mesh.vertices;
    directions(static_cast<int>(shining.size() / 512 + 1), [&](int block) {
        for (size_t s = static_cast<size_t>(block) * 512; s < std::min(shining.size(), static_cast<size_t>(block + 1) * 512); ++s) {
            const auto& v = before[shining[s]];
            const float h[3] = {std::abs(v.ny) > 0.9f ? 1.0f : 0.0f, std::abs(v.ny) > 0.9f ? 0.0f : 1.0f, 0};
            float a[3] = {h[1] * v.nz - h[2] * v.ny, h[2] * v.nx - h[0] * v.nz, h[0] * v.ny - h[1] * v.nx};
            const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
            for (auto& c : a) c /= l;
            const float b[3] = {v.ny * a[2] - v.nz * a[1], v.nz * a[0] - v.nx * a[2], v.nx * a[1] - v.ny * a[0]};
            double m[6]{}, r[3][3]{}; // Least squares: 1, across, along.
            for (int cx = -1; cx <= 1; ++cx) for (int cy = -1; cy <= 1; ++cy) for (int cz = -1; cz <= 1; ++cz) {
                const auto found = cells.find(cell(v.x + reach * cx, v.y + reach * cy, v.z + reach * cz));
                if (found == cells.end()) continue;
                const size_t stride = found->second.size() / 300 + 1;
                for (size_t k = 0; k < found->second.size(); k += stride) {
                    const auto& o = before[found->second[k]];
                    const float x = o.x - v.x, y = o.y - v.y, z = o.z - v.z, far_ = std::sqrt(x * x + y * y + z * z);
                    if (far_ >= reach || o.m != v.m || std::abs(x * v.nx + y * v.ny + z * v.nz) > 0.002f + 0.12f * far_) continue;
                    const float turn = std::acos(std::clamp(o.nx * v.nx + o.ny * v.ny + o.nz * v.nz, -1.0f, 1.0f));
                    if (turn > 0.035f + 1.1f * far_) continue;
                    const double w = std::exp(-4 * far_ * far_ / (reach * reach)), p = along(a, x, y, z), q = along(b, x, y, z);
                    m[0] += w; m[1] += w * p; m[2] += w * q; m[3] += w * p * p; m[4] += w * p * q; m[5] += w * q * q;
                    const float n[3] = {o.nx, o.ny, o.nz};
                    for (int c = 0; c < 3; ++c) { r[c][0] += w * n[c]; r[c][1] += w * n[c] * p; r[c][2] += w * n[c] * q; }
                }
            }
            for (const int i : {3, 5}) m[i] += 1e-5 * m[0]; // Neighbours in one line: their mean across it.
            const double c0 = m[3] * m[5] - m[4] * m[4], c1 = m[2] * m[4] - m[1] * m[5], c2 = m[1] * m[4] - m[2] * m[3], whole = m[0] * c0 + m[1] * c1 + m[2] * c2;
            if (m[0] < 4 || whole <= 0) continue;
            double n[3];
            for (int c = 0; c < 3; ++c) n[c] = (r[c][0] * c0 + r[c][1] * c1 + r[c][2] * c2) / whole;
            const double size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            auto& out = mesh.vertices[shining[s]];
            if (size < 0.5 || (n[0] * v.nx + n[1] * v.ny + n[2] * v.nz) / size < 0.998) continue;
            out.nx = static_cast<float>(n[0] / size); out.ny = static_cast<float>(n[1] / size); out.nz = static_cast<float>(n[2] / size);
        }
    });
}
}

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    std::ifstream in(argv[1], std::ios::binary);
    uint32_t counts[3]{};
    in.read(reinterpret_cast<char*>(counts), sizeof counts);
    Mesh mesh;
    mesh.materials.resize(counts[0]); mesh.vertices.resize(counts[1]); mesh.indices.resize(counts[2]);
    in.read(reinterpret_cast<char*>(mesh.materials.data()), static_cast<std::streamsize>(counts[0] * sizeof(console_model::Material)));
    in.read(reinterpret_cast<char*>(mesh.vertices.data()), static_cast<std::streamsize>(counts[1] * sizeof(V)));
    in.read(reinterpret_cast<char*>(mesh.indices.data()), static_cast<std::streamsize>(counts[2] * 4));
    if (!in) return 3;
    const size_t whole = mesh.indices.size() / 3;

    // What is seen from anywhere around it, a pixel or its middle.
    constexpr int sides = 220, side = 1400;
    std::vector<uint8_t> visible(whole);
    std::mutex guard;
    directions(sides, [&](int d) {
        std::vector<float> depth; std::vector<uint32_t> owner;
        const auto f = frameOf(d, sides);
        seen(mesh, f, side, depth, &owner);
        std::vector<uint8_t> here(whole);
        for (const auto t : owner) if (t != 0xFFFFFFFF) here[t] = 1;
        for (size_t t = 0; t < whole; ++t) {
            if (here[t] || !faces(mesh, static_cast<uint32_t>(t), f)) continue;
            float m[3]{};
            for (int k = 0; k < 3; ++k) { const auto& v = mesh.vertices[mesh.indices[t * 3 + k]]; m[0] += v.x / 3; m[1] += v.y / 3; m[2] += v.z / 3; }
            const int x = static_cast<int>((along(f.r, m[0], m[1], m[2]) * 0.499f + 0.5f) * side), y = static_cast<int>((along(f.u, m[0], m[1], m[2]) * 0.499f + 0.5f) * side);
            if (x >= 0 && y >= 0 && x < side && y < side && along(f.d, m[0], m[1], m[2]) > depth[static_cast<size_t>(y) * side + x] - 0.0006f) here[t] = 1;
        }
        const std::lock_guard lock(guard);
        for (size_t t = 0; t < whole; ++t) visible[t] |= here[t];
    });
    Mesh outer;
    outer.materials = mesh.materials; outer.vertices = mesh.vertices;
    for (size_t t = 0; t < whole; ++t) if (visible[t]) outer.indices.insert(outer.indices.end(), &mesh.indices[t * 3], &mesh.indices[t * 3] + 3);

    // One vertex for each place, direction and material.
    for (auto& v : outer.vertices) {
        for (float* c : {&v.x, &v.y, &v.z}) *c = std::round(*c * 32767) / 32767;
        for (float* c : {&v.nx, &v.ny, &v.nz}) *c = std::round(*c * 2000) / 2000;
        for (float* c : {&v.u, &v.v}) *c = std::round(*c * 8192) / 8192;
        for (float* c : {&v.x, &v.y, &v.z, &v.nx, &v.ny, &v.nz, &v.u, &v.v}) if (*c == 0) *c = 0; // No negative zero.
    }
    weld(outer);
    // Its shadowing needs places to be kept at: long edges are halved until none is longer than `reach`. Which ones
    // depends on their ends alone, so neighbours agree and no crack opens.
    Mesh fine = outer;
    constexpr float reach = 0.04f;
    for (int round = 0; round < 7; ++round) {
        std::unordered_map<uint64_t, uint32_t> middles;
        const auto middle = [&](uint32_t a, uint32_t b) -> uint32_t {
            const auto p = fine.vertices[a], q = fine.vertices[b];
            const float x = p.x - q.x, y = p.y - q.y, z = p.z - q.z;
            if (x * x + y * y + z * z <= reach * reach) return 0xFFFFFFFF;
            const auto [found, added] = middles.try_emplace(static_cast<uint64_t>(std::min(a, b)) << 32 | std::max(a, b), static_cast<uint32_t>(fine.vertices.size()));
            if (added) {
                V m{(p.x + q.x) / 2, (p.y + q.y) / 2, (p.z + q.z) / 2, p.nx + q.nx, p.ny + q.ny, p.nz + q.nz, p.m, (p.u + q.u) / 2, (p.v + q.v) / 2};
                const float n = std::sqrt(m.nx * m.nx + m.ny * m.ny + m.nz * m.nz);
                if (n > 1e-4f) { m.nx /= n; m.ny /= n; m.nz /= n; } else { m.nx = p.nx; m.ny = p.ny; m.nz = p.nz; }
                fine.vertices.push_back(m);
            }
            return found->second;
        };
        std::vector<uint32_t> split;
        const size_t before = fine.indices.size();
        for (size_t t = 0; t < before; t += 3) {
            uint32_t v[3] = {fine.indices[t], fine.indices[t + 1], fine.indices[t + 2]};
            uint32_t m[3] = {middle(v[0], v[1]), middle(v[1], v[2]), middle(v[2], v[0])};
            const int cut = (m[0] != 0xFFFFFFFF) + (m[1] != 0xFFFFFFFF) + (m[2] != 0xFFFFFFFF);
            const auto add = [&](uint32_t a, uint32_t b, uint32_t c) { split.insert(split.end(), {a, b, c}); };
            if (!cut) { add(v[0], v[1], v[2]); continue; }
            if (cut == 3) { add(v[0], m[0], m[2]); add(m[0], v[1], m[1]); add(m[2], m[1], v[2]); add(m[0], m[1], m[2]); continue; }
            while (cut == 1 ? m[0] == 0xFFFFFFFF : m[2] != 0xFFFFFFFF) { std::rotate(v, v + 1, v + 3); std::rotate(m, m + 1, m + 3); }
            if (cut == 1) { add(v[0], m[0], v[2]); add(m[0], v[1], v[2]); }
            else { add(m[0], v[1], m[1]); add(v[0], m[0], m[1]); add(v[0], m[1], v[2]); }
        }
        const bool same = split.size() == before;
        fine.indices = std::move(split);
        if (same) break;
    }

    polish(fine);

    // How open each vertex is: the share of the light around it that reaches it.
    constexpr int lights = 600, map = 1600;
    const size_t places = fine.vertices.size();
    std::vector<float> open(places), all(places);
    directions(lights, [&](int d) {
        std::vector<float> depth;
        const auto f = frameOf(d, lights);
        seen(outer, f, map, depth, nullptr);
        std::vector<float> got(places), could(places);
        for (size_t i = 0; i < places; ++i) {
            const auto& v = fine.vertices[i];
            const float facing = along(f.d, v.nx, v.ny, v.nz);
            if (facing <= 0.03f) continue;
            could[i] = facing;
            const float px = v.x + v.nx * 0.005f, py = v.y + v.ny * 0.005f, pz = v.z + v.nz * 0.005f;
            const int x = std::clamp(static_cast<int>((along(f.r, px, py, pz) * 0.499f + 0.5f) * map), 0, map - 1), y = std::clamp(static_cast<int>((along(f.u, px, py, pz) * 0.499f + 0.5f) * map), 0, map - 1);
            if (along(f.d, px, py, pz) > depth[static_cast<size_t>(y) * map + x] - 0.002f) got[i] = facing;
        }
        const std::lock_guard lock(guard);
        for (size_t i = 0; i < places; ++i) { open[i] += got[i]; all[i] += could[i]; }
    });
    for (size_t i = 0; i < places; ++i) open[i] = all[i] > 0 ? std::clamp(open[i] / all[i] * 1.06f, 0.0f, 1.0f) : 1.0f;

    // Fewer triangles, where neither the shape, nor the way it faces, nor its shadowing changes.
    struct Look { float nx, ny, nz, open, u, v; };
    std::vector<Look> looks(places);
    for (size_t i = 0; i < places; ++i) looks[i] = {fine.vertices[i].nx, fine.vertices[i].ny, fine.vertices[i].nz, open[i], fine.vertices[i].u, fine.vertices[i].v};
    const float weights[6] = {3.0f, 3.0f, 3.0f, 0.7f, 4.0f, 4.0f};
    std::vector<uint32_t> fewer(fine.indices.size());
    float error = 0;
    const size_t left = meshopt_simplifyWithAttributes(fewer.data(), fine.indices.data(), fine.indices.size(), &fine.vertices[0].x, places, sizeof(V), &looks[0].nx, sizeof(Look), weights, 6,
                                                       nullptr, std::min(static_cast<size_t>(std::atoi(argv[3])) * 3, fine.indices.size()), 0.02f, 0, &error);
    fewer.resize(left);
    meshopt_optimizeVertexCache(fewer.data(), fewer.data(), fewer.size(), places);
    std::vector<unsigned> order(places);
    const size_t used = meshopt_optimizeVertexFetchRemap(order.data(), fewer.data(), fewer.size(), places);
    meshopt_remapIndexBuffer(fewer.data(), fewer.data(), fewer.size(), order.data());
    std::vector<V> vertices(used);
    std::vector<float> light(used);
    meshopt_remapVertexBuffer(vertices.data(), fine.vertices.data(), places, sizeof(V), order.data());
    meshopt_remapVertexBuffer(light.data(), open.data(), places, sizeof(float), order.data());

    std::vector<uint8_t> file{'L', 'M', 'C', 'M'};
    const bool textured = argc > 4;
    put(file, textured ? console_model::textured_version : console_model::version); put(file, static_cast<uint32_t>(outer.materials.size())); put(file, static_cast<uint32_t>(used)); put(file, static_cast<uint32_t>(fewer.size()));
    if (textured) put(file, static_cast<uint32_t>(argc - 4));
    for (const auto& m : outer.materials) {
        for (const float c : {m.r, m.g, m.b}) put(file, static_cast<uint16_t>(std::lround(std::clamp(c, 0.0f, 1.0f) * 65535)));
        put(file, static_cast<uint8_t>(std::lround(m.rough * 255))); put(file, static_cast<uint8_t>(std::lround(m.metal * 255)));
        if (textured) put(file, static_cast<uint16_t>(m.texture + 1));
    }
    for (size_t i = 0; i < used; ++i) {
        const auto& v = vertices[i];
        for (const float c : {v.x, v.y, v.z}) put(file, static_cast<int16_t>(std::lround(std::clamp(c, -1.0f, 1.0f) * 32767)));
        // Its direction folded onto a square (octahedral): fine enough for a mirror.
        const float sum = std::abs(v.nx) + std::abs(v.ny) + std::abs(v.nz);
        float ox = sum > 0 ? v.nx / sum : 0, oy = sum > 0 ? v.ny / sum : 0;
        if (v.nz < 0) { const float x = ox; ox = (1 - std::abs(oy)) * (x < 0 ? -1.0f : 1.0f); oy = (1 - std::abs(x)) * (oy < 0 ? -1.0f : 1.0f); }
        put(file, static_cast<int16_t>(std::lround(ox * 32767))); put(file, static_cast<int16_t>(std::lround(oy * 32767)));
        put(file, static_cast<uint8_t>(std::lround(255 * light[i]))); put(file, static_cast<uint8_t>(v.m));
        if (textured) for (const float c : {v.u, v.v}) put(file, static_cast<int16_t>(std::lround(std::clamp(c, -3.99f, 3.99f) * 8192)));
    }
    int64_t last = 0;
    for (const auto i : fewer) {
        const int64_t step = static_cast<int64_t>(i) - last;
        auto value = static_cast<uint32_t>(step << 1 ^ step >> 63);
        for (; value >= 0x80; value >>= 7) file.push_back(static_cast<uint8_t>(value | 0x80));
        file.push_back(static_cast<uint8_t>(value));
        last = i;
    }
    for (int i = 4; i < argc; ++i) {
        std::ifstream picture(argv[i], std::ios::binary);
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(picture), {}};
        put(file, static_cast<uint32_t>(bytes.size()));
        file.insert(file.end(), bytes.begin(), bytes.end());
    }
    std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    std::printf("%s: %zu -> %zu seen -> %zu cut -> %zu triangles, %zu vertices, error %.5f, %zu KB\n", argv[2], whole, outer.indices.size() / 3, fine.indices.size() / 3, fewer.size() / 3, used, error, file.size() / 1024);
    return 0;
}
