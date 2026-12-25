#pragma once
// The box's light, once for Direct3D (HLSL) and Metal: what the two languages call differently is in the words before it.
// A dark studio with three lamps: a large softbox up on the left, a tall strip on the right, a narrow one behind. The print
// takes their light softly; the film over it, uneven, mirrors them: that is where the streaks come from.
namespace box3d {
inline constexpr char hlsl_words[] = R"(
#define TEXTURE Texture2D
#define PICK(t, uv) t.Sample(smooth_, uv)
#define PICK_FAR(t, uv, level) t.SampleLevel(smooth_, uv, level)
SamplerState smooth_ : register(s0);
SamplerState tile_ : register(s1);
#define PICK_TILE(t, uv) t.Sample(tile_, uv)
#define INLINE
)";
inline constexpr char metal_words[] = R"(
#include <metal_stdlib>
using namespace metal;
#define TEXTURE texture2d<float>
constexpr sampler smooth_(filter::linear, mip_filter::linear, address::clamp_to_edge, max_anisotropy(8));
constexpr sampler tile_(filter::linear, mip_filter::linear, address::repeat, max_anisotropy(4));
#define PICK(t, uv) t.sample(smooth_, uv)
#define PICK_FAR(t, uv, lod) t.sample(smooth_, uv, level(lod))
#define PICK_TILE(t, uv) t.sample(tile_, uv)
#define lerp mix
#define INLINE static
)";
inline constexpr char body[] = R"(
struct Box { float4 m0, m1, m2, m3; float4 projection, camera, plastic, look, room; };

INLINE float3 linear3(float3 c) { return c * c * (0.70 * c + 0.30); }
INLINE float3 shown3(float3 c) {
    c = max(c, float3(0, 0, 0));
    float3 high = 1.0 - exp(-(c - 0.72) / 0.28) ; // The brightest parts roll off instead of clipping.
    c = float3(c.x < 0.72 ? c.x : 0.72 + 0.28 * high.x, c.y < 0.72 ? c.y : 0.72 + 0.28 * high.y, c.z < 0.72 ? c.z : 0.72 + 0.28 * high.z);
    return pow(c, float3(0.4545, 0.4545, 0.4545));
}
// A lamp: a rectangle seen in direction `d`; `soft` blurs its edges (a rougher mirror).
INLINE float lamp(float3 r, float3 d, float3 across, float2 size, float soft) {
    float3 down = cross(d, across);
    float facing = dot(r, d);
    if (facing <= 0.02) return 0.0;
    float2 p = abs(float2(dot(r, across), dot(r, down)) / facing);
    float2 edge = 1.0 - smoothstep(size - soft, size + soft, p);
    return edge.x * edge.y * min(1.0, size.x / max(size.x, soft) + 0.15);
}
INLINE float3 turned(float3 v, float a) { float c = cos(a), s = sin(a); return float3(v.x * c - v.z * s, v.y, v.x * s + v.z * c); }
INLINE float3 studio(float3 r, float soft, float drift) {
    r = turned(r, drift);
    float up = saturate(-r.y * 0.5 + 0.5);
    float3 light = lerp(float3(0.010, 0.011, 0.014), float3(0.060, 0.066, 0.080), up * up);
    // Two slanting tubes that graze the case at rest, a broad softbox further round, one over it, one behind.
    light += 4.6 * float3(0.92, 0.96, 1.00) * lamp(r, normalize(float3(0.86, -0.06, -0.52)), normalize(float3(0.50, 0.26, 0.83)), float2(0.075, 1.3), soft + 0.018);
    light += 1.5 * float3(0.90, 0.95, 1.00) * lamp(r, normalize(float3(0.74, -0.06, -0.67)), normalize(float3(0.65, 0.26, 0.72)), float2(0.020, 1.3), soft + 0.012);
    light += 4.2 * float3(1.00, 0.97, 0.92) * lamp(r, normalize(float3(-0.85, -0.10, -0.53)), normalize(float3(0.51, -0.26, -0.82)), float2(0.085, 1.3), soft + 0.018);
    light += 1.2 * float3(1.00, 0.97, 0.92) * lamp(r, normalize(float3(-0.93, -0.36, -0.06)), normalize(float3(0.06, 0.0, -0.99)), float2(0.30, 0.60), soft + 0.03);
    light += 2.6 * float3(0.92, 0.96, 1.00) * lamp(r, normalize(float3(0.10, -0.88, -0.46)), float3(1, 0, 0), float2(0.95, 0.10), soft + 0.04);
    return light;
}

INLINE float4 shade(float3 world, float3 local_normal, float2 uv, float part, Box c, TEXTURE front, TEXTURE back, TEXTURE spine, TEXTURE film) {
    float make = c.look.x, border = c.look.y, millimetre = c.look.w;
    float tall = c.camera.w; // Height of width.
    float3 ax = normalize(c.m0.xyz), ay = normalize(c.m1.xyz), az = normalize(c.m2.xyz);
    float3 n = normalize(local_normal.x * ax + local_normal.y * ay + local_normal.z * az);
    float3 v = normalize(float3(0, 0, -c.camera.x) - world);
    bool is_front = part > 0.5 && part < 1.5, is_back = part > 1.5 && part < 2.5, is_spine = part > 2.5 && part < 3.5, is_lid = part > 3.5 && part < 4.5, is_side = part > 4.5;
    bool card = make > 1.5, jewel = make > 0.5 && make < 1.5;
    // Where the surface turns within a pixel (a rounded edge far away) the lamps blur instead of flickering.
    float bend = min(0.6, 1.2 * length(fwidth(n)));
    // The way the print runs, for the film's lean.
    float3 t = is_back ? -ax : is_front || is_lid ? ax : is_spine || is_side ? az : ax;
    t = normalize(t - n * dot(n, t) + float3(1e-5, 0, 0));
    float3 b = normalize(ay - n * dot(n, ay) + float3(0, 1e-5, 0));

    // Where on the case, in cases' heights: the film has one scale all round it.
    float2 place = is_front ? float2(uv.x / tall, uv.y) : is_back ? float2(0.97 - uv.x / tall, uv.y + 0.37) : float2(uv.x * 0.08 + 0.93, uv.y + 0.11);
    float4 lean = PICK_TILE(film, place);
    float2 slope = (lean.xy - 0.5) * 2.0 * 0.35 * c.look.z;

    float3 base = c.plastic.rgb;
    float printed = 0.0, dark = 1.0;
    if (part > 0.5) {
        float margin = border / tall; // Of the height.
        printed = 1.0;
        if (is_front || is_back) {
            float2 at = uv;
            if (jewel) { // The print lies under a millimetre of clear plastic.
                float2 shift = float2(dot(v, t), dot(v, b)) / max(0.25, dot(v, n)) * millimetre * 1.3;
                at -= float2(shift.x * tall, shift.y);
            }
            base = is_front ? PICK(front, at).rgb : PICK(back, at).rgb;
            if (make < 0.5) {
                // In the shade of the rim round it.
                float right = is_front ? 1.0 - uv.x : uv.x;
                float2 d = float2((right - border) / tall, min(uv.y, 1.0 - uv.y) - margin) / millimetre;
                dark = lerp(0.62, 1.0, smoothstep(0.0, 2.2, d.x)) * lerp(0.55, 1.0, smoothstep(0.0, 2.6, d.y));
                if (min(uv.y, 1.0 - uv.y) < margin * 0.9) printed = 0.0;
            }
        } else if (is_spine || is_side) {
            base = PICK(spine, uv).rgb;
            if (make < 0.5 && min(uv.y, 1.0 - uv.y) < margin) printed = 0.0;
        } else base = PICK_FAR(front, float2(uv.x, 0.02), 4.0).rgb; // A carton's lid goes on in its front's colour.
        if (printed < 0.5) { base = c.plastic.rgb; dark = 1.0; slope *= 0.15; }
    }
    base = linear3(base);

    float3 key = normalize(turned(float3(-0.62, -0.58, -0.53), -c.camera.y));
    float3 fill = normalize(turned(float3(0.80, -0.15, -0.58), -c.camera.y));
    float lit = 0.50 + 0.62 * saturate(dot(n, key)) + 0.26 * saturate(dot(n, fill)) + 0.10 * saturate(-n.y);
    float3 colour;
    if (printed > 0.5 && !card) {
        // The print, then the clear film (or lid) over it: a mirror that is not flat.
        colour = base * lit * dark * 0.96;
        float3 m = normalize(n - t * slope.x - b * slope.y);
        float3 r = reflect(-v, m);
        float facing = saturate(dot(m, v));
        float mirror = 0.055 + 0.80 * pow(1.0 - facing, 5.0);
        float3 seen = studio(r, 0.02 + bend, c.camera.y);
        // The film's back mirrors a little too, softer.
        seen += 0.35 * studio(reflect(-v, normalize(n - (t * slope.x + b * slope.y) * 0.45)), 0.16 + bend, c.camera.y);
        colour = colour * (1.0 - mirror * 0.5) + seen * mirror * (jewel ? 0.85 : 1.0) * lerp(0.7, 1.0, dark);
    } else if (card) {
        // Varnished paper: soft reflections, a fine grain, white fibres where the edges are worn.
        float2 e = is_front || is_back ? min(uv, 1.0 - uv) * float2(1.0 / tall, 1.0) / millimetre : float2(min(uv.x, 1.0 - uv.x) * 40.0, min(uv.y, 1.0 - uv.y) / millimetre);
        float near = min(e.x, e.y), grain = PICK_TILE(film, place * 2.3).z;
        float reach = max(0.55, fwidth(near) * 1.5); // Never thinner than a pixel: it would come out dashed.
        float worn = (1.0 - smoothstep(0.0, reach, near)) * (0.10 + 0.30 * smoothstep(0.50, 0.62, PICK_TILE(film, place * 0.7).x)) * (0.55 / reach);
        base = lerp(base, float3(0.62, 0.59, 0.54), saturate(worn));
        colour = base * lit * (0.965 + 0.05 * grain);
        float3 m = normalize(n - t * slope.x - b * slope.y);
        float mirror = 0.045 + 0.50 * pow(1.0 - saturate(dot(m, v)), 5.0);
        colour += studio(reflect(-v, m), 0.30 + bend, c.camera.y) * mirror * 0.75 * (1.0 - worn);
    } else {
        // Moulded plastic: a clear one lets the light through and gathers it at its edges.
        float through = c.plastic.w, facing = saturate(dot(n, v));
        colour = base * (lit * lerp(1.0, 0.75, through) + through * (0.25 + 0.75 * pow(1.0 - facing, 2.0)));
        float3 m = normalize(n - (t * slope.x + b * slope.y) * 0.4);
        float mirror = 0.05 + 0.75 * pow(1.0 - facing, 5.0);
        colour += studio(reflect(-v, m), 0.07 + bend, c.camera.y) * mirror;
    }
    return float4(shown3(colour), 1.0);
}

INLINE float3 stand(float3 p, Box c) { return p.x * c.m0.xyz + p.y * c.m1.xyz + p.z * c.m2.xyz; }
INLINE float4 project(float3 world, Box c) {
    if (c.room.x > 0.5) world.y = 2.0 * c.room.y - world.y;
    float distance = world.z + c.camera.x;
    return float4(world.x * c.projection.x, -world.y * c.projection.y + c.camera.z * distance, distance * c.projection.z + c.projection.w, distance);
}
// In the floor: weaker, and gone a little way down.
INLINE float4 mirrored(float4 colour, float3 world, Box c) {
    if (c.room.x < 0.5) return colour;
    float down = saturate(1.0 - (c.room.y - world.y) / c.room.z);
    return colour * (c.room.w * down * down);
}
)";
inline constexpr char hlsl_main[] = R"(
cbuffer Constants : register(b0) { Box box; };
Texture2D front_ : register(t0); Texture2D back_ : register(t1); Texture2D spine_ : register(t2); Texture2D film_ : register(t3);
struct In { float3 position : POSITION; float3 normal : NORMAL; float3 place : TEXCOORD0; };
struct Out { float4 position : SV_Position; float3 world : TEXCOORD1; float3 normal : TEXCOORD2; float2 uv : TEXCOORD0; nointerpolation float part : TEXCOORD3; };
Out vs(In i) { Out o; o.world = stand(i.position, box); o.position = project(o.world, box); o.normal = i.normal; o.uv = i.place.xy; o.part = i.place.z; return o; }
float4 ps(Out i) : SV_Target { return mirrored(shade(i.world, i.normal, i.uv, i.part, box, front_, back_, spine_, film_), i.world, box); }
)";
inline constexpr char metal_main[] = R"(
struct In { packed_float3 position; packed_float3 normal; packed_float3 place; };
struct Out { float4 position [[position]]; float3 world; float3 normal; float2 uv; float part [[flat]]; };
vertex Out box_vs(uint id [[vertex_id]], constant In* in [[buffer(0)]], constant Box& box [[buffer(1)]]) {
    In i = in[id]; Out o; float3 p = i.position, place = i.place;
    o.world = stand(p, box); o.position = project(o.world, box); o.normal = i.normal; o.uv = place.xy; o.part = place.z; return o;
}
fragment float4 box_ps(Out i [[stage_in]], constant Box& box [[buffer(0)]], texture2d<float> front [[texture(0)]], texture2d<float> back [[texture(1)]],
                       texture2d<float> spine [[texture(2)]], texture2d<float> film [[texture(3)]]) {
    return mirrored(shade(i.world, i.normal, i.uv, i.part, box, front, back, spine, film), i.world, box);
}
)";
}
