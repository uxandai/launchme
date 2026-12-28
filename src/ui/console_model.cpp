#include "console_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace console_model {
namespace {
struct Reader {
    std::span<const uint8_t> data;
    size_t at = 0;
    bool ok = true;
    template <class T> T take() {
        T value{};
        if (at + sizeof(T) > data.size()) { ok = false; return value; }
        std::memcpy(&value, data.data() + at, sizeof(T));
        at += sizeof(T);
        return value;
    }
    uint32_t varint() {
        uint32_t value = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const auto byte = take<uint8_t>();
            if (!ok) return 0;
            value |= static_cast<uint32_t>(byte & 0x7F) << shift;
            if (!(byte & 0x80)) return value;
        }
        ok = false;
        return 0;
    }
};

struct Vec { float x = 0, y = 0, z = 0; };
Vec unit(Vec a) { const float n = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); return n > 1e-6f ? Vec{a.x / n, a.y / n, a.z / n} : Vec{0, 0, 1}; }
}

std::shared_ptr<Model> parse(std::span<const uint8_t> file) {
    Reader in{file};
    if (file.size() < 20 || std::memcmp(file.data(), "LMCM", 4) != 0) return nullptr;
    in.at = 4;
    const auto kind = in.take<uint32_t>(), materials = in.take<uint32_t>(), vertices = in.take<uint32_t>(), indices = in.take<uint32_t>();
    const bool textured = kind == textured_version;
    const auto textures = textured ? in.take<uint32_t>() : 0;
    if ((kind != version && !textured) || textures > most_textures || !materials || materials > 256 || !vertices || vertices > most_vertices || !indices || indices > most_indices || indices % 3) return nullptr;
    if (file.size() < 20 + size_t{textured ? 10u : 8u} * materials + size_t{textured ? 16u : 12u} * vertices + indices) return nullptr;
    auto model = std::make_shared<Model>();
    for (uint32_t i = 0; i < materials; ++i) {
        const auto r = in.take<uint16_t>(), g = in.take<uint16_t>(), b = in.take<uint16_t>();
        const auto rough = in.take<uint8_t>(), metal = in.take<uint8_t>();
        const int texture = textured ? in.take<uint16_t>() - 1 : -1;
        if (texture >= static_cast<int>(textures)) return nullptr;
        model->materials.push_back({r / 65535.0f, g / 65535.0f, b / 65535.0f, rough / 255.0f, metal / 255.0f, texture});
    }
    model->vertices.reserve(vertices);
    for (uint32_t i = 0; i < vertices; ++i) {
        const auto x = in.take<int16_t>(), y = in.take<int16_t>(), z = in.take<int16_t>();
        const float ox = in.take<int16_t>() / 32767.0f, oy = in.take<int16_t>() / 32767.0f; // Its direction, folded onto a square.
        const auto open = in.take<uint8_t>(), material = in.take<uint8_t>();
        const float u = textured ? in.take<int16_t>() / 8192.0f : 0, w = textured ? in.take<int16_t>() / 8192.0f : 0;
        if (material >= materials) return nullptr;
        const float nz = 1 - std::abs(ox) - std::abs(oy), under = std::max(-nz, 0.0f);
        const Vec n = unit({ox + (ox < 0 ? under : -under), oy + (oy < 0 ? under : -under), nz});
        model->vertices.push_back({x / 32767.0f, y / 32767.0f, z / 32767.0f, n.x, n.y, n.z, open / 255.0f, material, u, w});
    }
    model->indices.reserve(indices);
    int64_t last = 0;
    for (uint32_t i = 0; i < indices; ++i) {
        const uint32_t v = in.varint();
        last += static_cast<int64_t>(v >> 1) ^ -static_cast<int64_t>(v & 1);
        if (!in.ok || last < 0 || last >= vertices) return nullptr;
        model->indices.push_back(static_cast<uint32_t>(last));
    }
    for (uint32_t i = 0; i < textures; ++i) {
        const auto size = in.take<uint32_t>();
        if (!in.ok || size > file.size() - in.at) return nullptr;
        const auto bytes = file.subspan(in.at, size);
        model->textures.emplace_back(bytes.begin(), bytes.end());
        in.at += size;
    }
    return in.ok ? model : nullptr;
}

Outline outline(const Model& model, const View& view) {
    const float cy = std::cos(view.yaw), sy = std::sin(view.yaw), cp = std::cos(view.pitch), sp = std::sin(view.pitch);
    const float lens = 0.5f * std::sqrt(camera * camera - 1) * view.zoom;
    const auto place = [&](const Vertex& v) {
        const float z = v.z * cy - v.x * sy, k = lens / (camera - (v.y * sp + z * cp));
        return std::pair{0.5f + (v.x * cy + v.z * sy) * k, 0.5f - (v.y * cp - z * sp) * k};
    };
    Outline o{1, 0, 0};
    for (const auto& v : model.vertices) o.foot = std::max(o.foot, place(v).second);
    for (const auto& v : model.vertices) if (const auto [x, y] = place(v); y > o.foot - 0.2f) { o.left = std::min(o.left, x); o.right = std::max(o.right, x); }
    return o;
}
}
