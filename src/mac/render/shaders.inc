// The renderer's shaders, compiled by Metal when the first window opens (renderer.mm). Every draw is a
// quad in device pixels; the fragment works out its place in the shape's own space with the inverse
// matrix, so edges, gradients and clips stay sharp under any transform without multisampling.
R"metal(
#include <metal_stdlib>
using namespace metal;

struct Clip { float4 inv0, inv1, inv2; float4 rect; float4 radii; };
struct Uniforms {
    float4 inv0, inv1, inv2;    // Device to local, by columns.
    float4 brush0, brush1, brush2; // Local to brush, by columns.
    float4 color;               // Straight.
    float4 rect;                // The shape: left, top, right, bottom.
    float4 shape;               // Radii x, y; stroke width; unused.
    float4 target;              // Origin of the target in device pixels; its size.
    float4 mask;                // The mask's left, top, 1 / width, 1 / height (device pixels).
    float4 points;              // Gradient: p0, p1.
    float4 radii;               // Gradient: r0, r1; stop count; opacity of a layer.
    float4 image;               // 1 / width, 1 / height of the image; its size.
    float4 sample;              // Image coordinates the sampling stays in.
    float4 clip_rect;           // Axis-aligned clip in device pixels.
    float4 clip_mask[2];        // As `mask`.
    int4 kinds;                 // Shape, paint, tile x, tile y.
    int4 flags;                 // Clips, clip masks, 1: nearest 2: colour matrix 4: straight interpolation, blend.
    float4 matrix[5];           // The colour matrix's columns (r, g, b, a, 1).
    Clip clips[4];
};
struct Stop { float4 color; float4 at; };
struct Vertex { packed_float2 position; packed_float2 uv; };
struct Varying { float4 position [[position]]; float2 uv; };

vertex Varying quadVertex(uint id [[vertex_id]], constant Vertex* vertices [[buffer(0)]], constant Uniforms& u [[buffer(1)]]) {
    Varying out;
    const float2 p = (float2(vertices[id].position) - u.target.xy) / u.target.zw;
    out.position = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1);
    out.uv = vertices[id].uv;
    return out;
}

constexpr sampler smooth_clamp(filter::linear, mip_filter::linear, address::clamp_to_edge);
constexpr sampler smooth_repeat(filter::linear, mip_filter::linear, address::repeat);
constexpr sampler smooth_mirror(filter::linear, mip_filter::linear, address::mirrored_repeat);
constexpr sampler sharp(filter::nearest, address::clamp_to_edge);
constexpr sampler flat_linear(filter::linear, address::clamp_to_edge);

static float2 through(float4 a, float4 b, float4 c, float2 p, thread bool& behind) {
    const float3 q = a.xyz * p.x + b.xyz * p.y + c.xyz;
    behind = q.z <= 0;
    return q.xy / q.z;
}

// How much of the pixel is between two edges along one axis.
static float between(float v, float low, float high) {
    const float w = max(length(float2(dfdx(v), dfdy(v))), 1e-6);
    return clamp((v - low) / w + 0.5, 0.0, 1.0) - clamp((v - high) / w + 0.5, 0.0, 1.0);
}
static float box(float2 p, float4 r) { return max(0.0, between(p.x, r.x, r.z)) * max(0.0, between(p.y, r.y, r.w)); }

// A rounded rectangle or oval (radii of half the sides).
static float rounded(float2 p, float4 r, float2 radii) {
    const float edges = box(p, r);
    const float2 centre = (r.xy + r.zw) * 0.5, half_size = (r.zw - r.xy) * 0.5;
    const float2 q = abs(p - centre) - (half_size - radii);
    const float2 n = max(q, 0.0) / max(radii, 1e-4);
    // The implicit ellipse, scaled by its gradient: the distance to the edge in pixels.
    const float2 px = float2(length(float2(dfdx(p.x), dfdy(p.x))), length(float2(dfdx(p.y), dfdy(p.y))));
    const float k = length(n);
    const float gradient = length(n / max(radii, 1e-4) * px) / max(k, 1e-6);
    const float corner = clamp(0.5 - (k - 1) / max(gradient, 1e-6), 0.0, 1.0);
    return q.x > 0 && q.y > 0 ? corner : edges;
}

static float tile(float t, int mode, thread bool& out) {
    if (mode == 1) return fract(t);
    if (mode == 2) { const float m = fract(t * 0.5) * 2; return m > 1 ? 2 - m : m; }
    if (mode == 3 && (t < 0 || t > 1)) out = true;
    return clamp(t, 0.0, 1.0);
}

static float4 premultiply(float4 c) { return float4(c.rgb * c.a, c.a); }
static float4 straight(float4 c) { return c.a > 0 ? float4(c.rgb / c.a, c.a) : float4(0); }

static float4 ramp(float t, int count, constant Stop* stops, bool plain) {
    if (count < 1) return float4(0);
    if (t <= stops[0].at.x) return premultiply(stops[0].color);
    for (int i = 1; i < count; ++i) {
        const float end = stops[i].at.x;
        if (t > end) continue;
        const float start = stops[i - 1].at.x;
        const float f = end > start ? (t - start) / (end - start) : 1;
        if (plain) return premultiply(mix(stops[i - 1].color, stops[i].color, f));
        return mix(premultiply(stops[i - 1].color), premultiply(stops[i].color), f);
    }
    return premultiply(stops[count - 1].color);
}

static float4 fetch(texture2d<float> image, float2 uv, int tx, int ty, bool nearest) {
    if (nearest) return image.sample(sharp, uv);
    if (tx == 1 || ty == 1) return image.sample(smooth_repeat, uv);
    if (tx == 2 || ty == 2) return image.sample(smooth_mirror, uv);
    return image.sample(smooth_clamp, uv);
}

// ---- The Direct2D effects (as src/linux/impeller/shaders) ----

static float heightAt(texture2d<float> image, float4 input, float2 pixel) {
    const float2 inside = clamp(pixel, input.xy, input.xy + input.zw - 1.0);
    return image.sample(sharp, (inside - input.xy + 0.5) / input.zw).a;
}
static float4 pointSpecular(float2 local, constant float4* u, texture2d<float> image) {
    const float4 input = u[0], light = u[1], material = u[2], tint = u[3];
    const float2 p = floor(local);
    const float scale = material.x;
    const float a = heightAt(image, input, p + float2(-1, -1)), b = heightAt(image, input, p + float2(0, -1)), c = heightAt(image, input, p + float2(1, -1));
    const float d = heightAt(image, input, p + float2(-1, 0)), e = heightAt(image, input, p + float2(1, 0));
    const float f = heightAt(image, input, p + float2(-1, 1)), g = heightAt(image, input, p + float2(0, 1)), h = heightAt(image, input, p + float2(1, 1));
    const float3 normal = float3(-scale * 0.25 * ((c + 2 * e + h) - (a + 2 * d + f)), -scale * 0.25 * ((f + 2 * g + h) - (a + 2 * b + c)), 1);
    float3 to_light = float3(light.xy - p, light.z - scale * heightAt(image, input, p));
    const float far = length(to_light);
    if (far > 0) to_light /= far;
    const float3 half_vector = to_light + float3(0, 0, 1);
    const float half_length = length(half_vector);
    const float shine = half_length > 0 ? material.y * pow(max(0.0, dot(normal, half_vector / half_length) / length(normal)), material.z) : 0;
    const float3 lit = clamp(shine * tint.rgb, 0.0, 1.0);
    return float4(lit, max(lit.r, max(lit.g, lit.b)));
}
static float4 premultipliedMatrix(float2 local, constant float4* u, texture2d<float> image) {
    const float4 c = image.sample(sharp, (floor(local) - u[0].xy + 0.5) / u[0].zw);
    float4 result = float4(dot(c, u[2]), dot(c, u[3]), dot(c, u[4]), dot(c, u[5])) + u[6];
    if (u[1].y > 0.5) result = clamp(result, 0.0, 1.0);
    const float a = clamp(result.a, 0.0, 1.0);
    return float4(clamp(min(result.rgb, float3(a)), 0.0, 1.0), a);
}
static float4 areaSample(texture2d<float> image, float4 area, float present, float2 pixel) {
    if (present < 0.5 || any(pixel < area.xy) || any(pixel >= area.xy + area.zw)) return float4(0);
    return image.sample(sharp, (pixel - area.xy + 0.5) / area.zw);
}
static float4 arithmetic(float2 local, constant float4* u, texture2d<float> first, texture2d<float> second) {
    const float2 p = floor(local);
    const float4 d = areaSample(first, u[0], u[2].z, p), s = areaSample(second, u[1], u[2].w, p);
    const float4 result = clamp(u[3].x * s * d + u[3].y * s + u[3].z * d + u[3].w, 0.0, 1.0);
    return float4(min(result.rgb, float3(result.a)), result.a);
}
static float3 texelAt(texture2d<float> image, float2 size, float2 at) {
    return image.sample(flat_linear, clamp(at, float2(0.5), size - 0.5) / size).rgb;
}
static float4 upscale(float2 local, constant float4* u, texture2d<float> image) {
    const float2 size = u[1].xy;
    const float2 uv = clamp((local - u[0].xy) / max(u[0].zw, float2(1)), float2(0), float2(1));
    const float2 at = uv * size - 0.5, f = fract(at), tc = at - f + 0.5;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    const float2 w12 = w1 + w2, tc0 = tc - 1.0, tc12 = tc + w2 / w12, tc3 = tc + 2.0;
    const float3 mid = texelAt(image, size, tc12), left = texelAt(image, size, float2(tc0.x, tc12.y)), right = texelAt(image, size, float2(tc3.x, tc12.y));
    const float3 top = texelAt(image, size, float2(tc12.x, tc0.y)), bottom = texelAt(image, size, float2(tc12.x, tc3.y));
    const float sm = w12.x * w12.y, sl = w0.x * w12.y, sr = w3.x * w12.y, st = w12.x * w0.y, sb = w12.x * w3.y;
    float3 cubic = (mid * sm + left * sl + right * sr + top * st + bottom * sb) / max(sm + sl + sr + st + sb, 1e-5);
    const float3 mn = min(mid, min(min(left, right), min(top, bottom))), mx = max(mid, max(max(left, right), max(top, bottom)));
    cubic = clamp(cubic, mn, mx);
    const float3 hit_min = min(mn, cubic) / (4.0 * mx + 1e-5), hit_max = (1.0 - max(mx, cubic)) / (4.0 * mn - 4.0 - 1e-5);
    const float3 lobes = max(-hit_min, hit_max);
    const float lobe = max(-0.1875, min(max(lobes.r, max(lobes.g, lobes.b)), 0.0)) * 0.8;
    const float3 crisp = clamp((lobe * (left + right + top + bottom) + cubic) / (4.0 * lobe + 1.0), 0.0, 1.0);
    const float a = clamp(u[1].w, 0.0, 1.0);
    return float4(crisp * a, a);
}

struct Shaded { float4 color; float coverage; }; // Premultiplied.

static Shaded shade(Varying in, constant Uniforms& u, constant Stop* stops, constant float4* program,
                    texture2d<float> mask, texture2d<float> image, texture2d<float> clip_a, texture2d<float> clip_b, texture2d<float> second) {
    const float2 pixel = in.position.xy + u.target.xy;
    bool behind = false;
    const float2 local = through(u.inv0, u.inv1, u.inv2, pixel, behind);
    float coverage = 1;
    float4 glyph = float4(1);
    switch (u.kinds.x) {
    case 1: { // A rectangle, filled or outlined (mitred).
        const float w = u.shape.z * 0.5;
        coverage = box(local, u.rect + float4(-w, -w, w, w));
        if (w > 0 && u.rect.z - u.rect.x > 2 * w && u.rect.w - u.rect.y > 2 * w) coverage -= box(local, u.rect + float4(w, w, -w, -w));
        break;
    }
    case 2: { // A rounded rectangle or an oval.
        const float w = u.shape.z * 0.5;
        coverage = rounded(local, u.rect + float4(-w, -w, w, w), u.shape.xy + w);
        if (w > 0 && u.rect.z - u.rect.x > 2 * w && u.rect.w - u.rect.y > 2 * w) {
            const float2 inner = max(u.shape.xy - w, float2(0));
            const float4 hole = u.rect + float4(w, w, -w, -w);
            coverage -= all(inner > 0) ? rounded(local, hole, inner) : box(local, hole);
        }
        break;
    }
    case 3: coverage = mask.sample(sharp, (pixel - u.mask.xy) * u.mask.zw).r; break;
    case 4: coverage = mask.sample(flat_linear, in.uv).r; break;
    case 5: glyph = mask.sample(flat_linear, in.uv); break;
    default: break;
    }
    if (behind) coverage = 0;

    bool outside = false, off = false;
    const float2 at = through(u.brush0, u.brush1, u.brush2, local, off);
    float4 color;
    switch (u.kinds.y) {
    case 1: { // Linear.
        const float2 d = u.points.zw - u.points.xy;
        const float t = tile(dot(at - u.points.xy, d) / max(dot(d, d), 1e-12), u.kinds.z, outside);
        color = ramp(t, int(u.radii.z), stops, (u.flags.z & 4) != 0) * u.color.a;
        break;
    }
    case 2: { // Radial.
        const float t = tile(length(at - u.points.xy) / max(u.radii.x, 1e-6), u.kinds.z, outside);
        color = ramp(t, int(u.radii.z), stops, (u.flags.z & 4) != 0) * u.color.a;
        break;
    }
    case 3: { // Between two circles.
        const float2 cd = u.points.zw - u.points.xy, pd = at - u.points.xy;
        const float rd = u.radii.y - u.radii.x;
        const float a = dot(cd, cd) - rd * rd, b = dot(pd, cd) + u.radii.x * rd, c = dot(pd, pd) - u.radii.x * u.radii.x;
        float t = 0;
        bool found = false;
        if (abs(a) < 1e-6) {
            if (abs(b) > 1e-9) { t = 0.5 * c / b; found = u.radii.x + t * rd >= 0; }
        } else {
            const float disc = b * b - a * c;
            if (disc >= 0) {
                const float root = sqrt(disc), t0 = (b + root) / a, t1 = (b - root) / a;
                const float high = max(t0, t1), low = min(t0, t1);
                if (u.radii.x + high * rd >= 0) { t = high; found = true; }
                else if (u.radii.x + low * rd >= 0) { t = low; found = true; }
            }
        }
        color = found ? ramp(tile(t, u.kinds.z, outside), int(u.radii.z), stops, (u.flags.z & 4) != 0) * u.color.a : float4(0);
        break;
    }
    case 4: { // An image, tiled or stretched.
        float2 q = at;
        if ((u.kinds.z == 3 && (q.x < 0 || q.x > u.image.z)) || (u.kinds.w == 3 && (q.y < 0 || q.y > u.image.w))) outside = true;
        if (u.kinds.z == 0 || u.kinds.z == 3) q.x = clamp(q.x, u.sample.x, u.sample.z);
        if (u.kinds.w == 0 || u.kinds.w == 3) q.y = clamp(q.y, u.sample.y, u.sample.w);
        color = fetch(image, q * u.image.xy, u.kinds.z, u.kinds.w, (u.flags.z & 1) != 0) * u.color.a;
        break;
    }
    case 5: // A layer or a blurred picture, on the device's pixels.
        color = image.sample(flat_linear, clamp((pixel - u.points.xy) * u.points.zw, u.sample.xy, u.sample.zw)) * u.color.a;
        break;
    case 6: color = pointSpecular(local, program, image) * u.color.a; break;
    case 7: color = premultipliedMatrix(local, program, image) * u.color.a; break;
    case 8: color = arithmetic(local, program, image, second) * u.color.a; break;
    case 9: color = upscale(local, program, image) * u.color.a; break;
    default: color = premultiply(u.color); break;
    }
    if (outside || off) color = float4(0);
    if (u.kinds.x == 5) color = glyph * u.color.a;
    if (u.flags.z & 2) {
        const float4 c = straight(color);
        color = premultiply(clamp(u.matrix[0] * c.r + u.matrix[1] * c.g + u.matrix[2] * c.b + u.matrix[3] * c.a + u.matrix[4], 0.0, 1.0));
    }

    coverage *= box(pixel, u.clip_rect);
    for (int i = 0; i < u.flags.x; ++i) {
        bool gone = false;
        const float2 q = through(u.clips[i].inv0, u.clips[i].inv1, u.clips[i].inv2, pixel, gone);
        coverage *= gone ? 0 : u.clips[i].radii.x > 0 ? rounded(q, u.clips[i].rect, u.clips[i].radii.xy) : box(q, u.clips[i].rect);
    }
    if (u.flags.y > 0) {
        const float2 q = (pixel - u.clip_mask[0].xy) * u.clip_mask[0].zw;
        coverage *= all(q >= 0) && all(q <= 1) ? clip_a.sample(sharp, q).r : 0;
    }
    if (u.flags.y > 1) {
        const float2 q = (pixel - u.clip_mask[1].xy) * u.clip_mask[1].zw;
        coverage *= all(q >= 0) && all(q <= 1) ? clip_b.sample(sharp, q).r : 0;
    }
    return {color, coverage};
}

#define INPUTS Varying in [[stage_in]], constant Uniforms& u [[buffer(1)]], constant Stop* stops [[buffer(2)]], constant float4* program [[buffer(3)]], \
    texture2d<float> mask [[texture(0)]], texture2d<float> image [[texture(1)]], texture2d<float> clip_a [[texture(2)]], \
    texture2d<float> clip_b [[texture(3)]], texture2d<float> second [[texture(4)]]

fragment float4 paint(INPUTS) {
    const Shaded s = shade(in, u, stops, program, mask, image, clip_a, clip_b, second);
    return s.color * s.coverage;
}

// The other blend modes. `s` and `d` are premultiplied; the order is ImpellerBlendMode's.
static float4 blend(int mode, float4 s, float4 d) {
    switch (mode) {
    case 1: return s;
    case 2: return d + s * (1 - d.a);
    case 3: return s * d.a;
    case 4: return d * s.a;
    case 5: return s * (1 - d.a);
    case 6: return d * (1 - s.a);
    case 7: return s * d.a + d * (1 - s.a);
    case 8: return d * s.a + s * (1 - d.a);
    case 9: return s * (1 - d.a) + d * (1 - s.a);
    case 10: return min(s + d, 1.0);
    case 11: return s * d + s * (1 - d.a) + d * (1 - s.a);
    case 12: return s + d - s * d;
    case 13: return float4((s + d - max(s * d.a, d * s.a)).rgb, s.a + d.a - s.a * d.a);
    case 14: return float4((s + d - min(s * d.a, d * s.a)).rgb, s.a + d.a - s.a * d.a);
    case 15: return float4((s + d - 2 * min(s * d.a, d * s.a)).rgb, s.a + d.a - s.a * d.a);
    default: return s + d * (1 - s.a);
    }
}
#ifdef READS_TARGET
fragment float4 paint_blend(INPUTS, float4 d [[color(0)]]) {
    const Shaded s = shade(in, u, stops, program, mask, image, clip_a, clip_b, second);
    return mix(d, blend(u.flags.w, s.color, d), s.coverage);
}
#endif

// ---- Blur ----

struct Blur { float4 region; float4 step; float4 offset; }; // region: texels the sampling stays in (left, top, right, bottom), step: texel, sigma, 1: transparent outside.
struct Passed { float4 position [[position]]; };
vertex Passed cover(uint id [[vertex_id]]) {
    const float2 p = float2((id << 1) & 2, id & 2);
    return {float4(p * 2 - 1, 0, 1)};
}
fragment float4 halve(Passed in [[stage_in]], constant Blur& b [[buffer(0)]], texture2d<float> image [[texture(0)]]) {
    const float2 at = clamp((in.position.xy + b.offset.xy) * 2, b.region.xy + 0.5, b.region.zw - 0.5);
    return image.sample(flat_linear, at / float2(image.get_width(), image.get_height()));
}
fragment float4 gauss(Passed in [[stage_in]], constant Blur& b [[buffer(0)]], texture2d<float> image [[texture(0)]]) {
    const float2 size = float2(image.get_width(), image.get_height());
    const float sigma = b.step.z;
    const int radius = int(ceil(sigma * 3));
    const float2 centre = in.position.xy + b.offset.xy;
    float4 sum = float4(0);
    float total = 0;
    for (int i = -radius; i <= radius; i += 2) { // Pairs of texels, each in one fetch.
        const float w0 = exp(-0.5 * i * i / (sigma * sigma)), w1 = i + 1 <= radius ? exp(-0.5 * (i + 1) * (i + 1) / (sigma * sigma)) : 0;
        const float w = w0 + w1;
        const float2 raw = centre + b.step.xy * (i + w1 / w);
        const float2 at = clamp(raw, b.region.xy + 0.5, b.region.zw - 0.5);
        total += w;
        if (b.step.w > 0.5 && any(abs(raw - at) > 0.5)) continue;
        sum += image.sample(flat_linear, at / size) * w;
    }
    return sum / total;
}

// ---- The CRT filter ----
// src/ui/crt_filter.cpp's shader (Timothy Lottes' public domain one, adapted): keep the two alike.

struct Crt {
    float2 size; float2 warp;
    float mask, mask_dark, mask_light, mask_scale;
    float hard_scan, pitch, glow, boost;
    float decay, history, scan_mix, pad;
};
// The scene is in a corner of a pooled texture, which may be larger.
static float3 crt_fetch(texture2d<float> scene, constant Crt& c, float2 p) {
    return pow(max(scene.sample(flat_linear, clamp(p, 0.5, c.size - 0.5) / float2(scene.get_width(), scene.get_height())).rgb, 0.0), 2.2);
}
static float crt_gauss(float d, float scale) { return exp2(scale * d * d); }
static float3 crt_triad(float x, constant Crt& c) {
    return x < 0.333 ? float3(c.mask_light, c.mask_dark, c.mask_dark) : x < 0.666 ? float3(c.mask_dark, c.mask_light, c.mask_dark)
                                                                                  : float3(c.mask_dark, c.mask_dark, c.mask_light);
}
static float3 crt_mask(float2 at, constant Crt& c) {
    if (c.mask < 1.5) {
        const float odd = fract(at.x / 6) < 0.5 ? 1 : 0;
        return crt_triad(fract(at.x / 3), c) * (fract((at.y + odd) * 0.5) < 0.5 ? c.mask_dark : c.mask_light);
    }
    if (c.mask < 2.5) return crt_triad(fract(at.x / 3), c);
    if (c.mask > 3.5) at = floor(at * float2(1, 0.5));
    return crt_triad(fract((at.x + at.y * 3) / 6), c);
}
fragment float4 crt(Passed in [[stage_in]], constant Crt& c [[buffer(0)]], texture2d<float> scene [[texture(0)]], texture2d<float> last [[texture(1)]]) {
    const float2 here = in.position.xy;
    float2 bent = here / c.size * 2 - 1;
    bent *= float2(1 + bent.y * bent.y * c.warp.x, 1 + bent.x * bent.x * c.warp.y);
    const float2 q = (bent * 0.5 + 0.5) * c.size;
    float3 color = float3(0);
    if (all(q >= 0) && all(q <= c.size)) {
        const float at = q.y / c.pitch, base = floor(at), d = 0.5 - (at - base);
        float3 lines = float3(0);
        for (int o = -1; o <= 1; ++o) lines += crt_fetch(scene, c, float2(q.x, (base + o + 0.5) * c.pitch)) * crt_gauss(d + o, c.hard_scan);
        color = mix(crt_fetch(scene, c, q), lines, c.scan_mix);
        if (c.glow > 0) {
            const float column = q.x / c.pitch, left = floor(column), dx = 0.5 - (column - left);
            float3 bloom = float3(0);
            for (int y = -2; y <= 2; ++y) {
                float3 row = float3(0);
                float weight = 0;
                for (int x = -3; x <= 3; ++x) {
                    const float w = crt_gauss(dx + x, -1.5);
                    row += crt_fetch(scene, c, float2((left + x + 0.5) * c.pitch, (base + y + 0.5) * c.pitch)) * w;
                    weight += w;
                }
                bloom += row / weight * crt_gauss(d + y, -2);
            }
            color += bloom * c.glow;
        }
        if (c.mask > 0.5) color *= crt_mask(floor(here / c.mask_scale) + 0.5, c);
        const float2 edge = min(q, c.size - q);
        color *= c.boost * saturate(min(edge.x, edge.y) * 0.5);
    }
    float3 shown = pow(max(color, 0.0), 1 / 2.2);
    if (c.history > 0.5) shown = max(shown, last.sample(flat_linear, here / c.size).rgb * c.decay);
    return float4(saturate(shown), 1);
}
)metal"
