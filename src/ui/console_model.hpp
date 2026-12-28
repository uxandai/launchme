#pragma once
// A console in 3D, as Gablota shows it (showcase_renderer.cpp): a small mesh with plain coloured or pictured materials and
// its shadowing baked in, drawn by Console3D (console3d.hpp). The files are built from Open Console CAD's models (MIT) and a few of
// Sketchfab's (CC BY) by tools/consoles/. Where it is not drawn (no Direct3D 10, Linux), and for consoles without a model, a picture stands in.
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace console_model {
struct Material { float r = 0, g = 0, b = 0, rough = 0.6f, metal = 0; int32_t texture = -1; }; // The colour is linear, over the texture's.
struct Vertex { float x, y, z, nx, ny, nz, open; uint32_t material; float u = 0, v = 0; };       // `open`: how much of its surroundings it sees, 0..1.
struct Model {
    std::vector<Material> materials;
    std::vector<Vertex> vertices; // Y up, the front to +Z, about the origin within one unit of it.
    std::vector<uint32_t> indices;
    std::vector<std::vector<uint8_t>> textures; // JPEG, all squares of one size.
    uint32_t texture_side = 0;                  // Of `pixels`,
    std::vector<uint8_t> pixels;                // the textures one after another, RGBA (decodeTextures).
};
// The file: "LMCM", version, counts, materials (8 bytes), vertices (12 bytes: place, direction folded onto a square, openness, material), indices (zigzag varint differences).
// Version 3 has textures: their number after the counts, 2 bytes more a material (which one, from 1; 0) and 4 more a vertex (where on it, in
// 8192nds), and at the end each one's length and JPEG.
constexpr uint32_t version = 2, textured_version = 3, most_textures = 16, largest_texture = 2048;
constexpr uint32_t most_vertices = 400000, most_indices = 1500000;
std::shared_ptr<Model> parse(std::span<const uint8_t> file); // Null when it is not one, or is damaged.
bool decodeTextures(Model& model); // Windows (console3d_windows.cpp), on a worker; false: the model cannot be drawn.

// What stands for a console on its page.
struct Exhibit {
    std::shared_ptr<const Model> model; // Windows only.
    std::shared_ptr<const std::vector<uint8_t>> picture; // <name>.webp's bytes: drawn when the model cannot be.
    explicit operator bool() const { return model || picture; }
    bool operator==(const Exhibit&) const = default;
};
constexpr float camera = 5.2f; // How far the eye stands, in the model's units.
struct View {
    int side = 0;             // Of the square it is shown in, in pixels.
    float yaw = 0, pitch = 0; // Radians; positive yaw turns its right side to the viewer, positive pitch shows its top.
    float zoom = 1;           // 1: it fits however it is turned.
    bool operator==(const View&) const = default;
};
// How it stands at rest: the pictures in the pack are drawn so.
constexpr float rest_yaw = -0.42f, rest_pitch = 0.34f;
// Where its foot is in the square (0..1 down) and how far it reaches there, for the shadow under it.
struct Outline { float left = 0, right = 0, foot = 0; };
Outline outline(const Model& model, const View& view);
}
