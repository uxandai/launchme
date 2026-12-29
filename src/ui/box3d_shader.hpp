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
#define frac_ frac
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
#define frac_ fract
#define INLINE static
)";
inline constexpr char body[] = R"(
struct Box { float4 m0, m1, m2, m3; float4 projection, camera, plastic, look, wear, room; };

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

// A pressed disc: its track parts white light by angle. `out_` points from its middle, `along` runs with the track.
INLINE float3 rainbow(float3 half_, float3 out_, float3 along) {
    float u = abs(dot(half_, out_)) * 2.6, e = dot(half_, along) * 1.9;
    float3 sum = float3(0, 0, 0);
    for (int order = 1; order < 5; ++order) {
        float3 q = 4.0 * (u / float(order) - float3(0.86, 0.68, 0.52));
        sum += max(float3(0, 0, 0), 1.0 - q * q) / float(order);
    }
    return sum * exp(-e * e);
}
INLINE float3 discFace(float3 v, float3 n, float3 ax, float3 ay, float2 from, float drift) {
    float2 o = from / max(0.001, length(from));
    float3 out_ = normalize(ax * o.x + ay * o.y), along = normalize(cross(n, out_));
    float3 colour = float3(0.075, 0.078, 0.085) + 0.20 * studio(reflect(-v, n), 0.22, drift);
    float3 l0 = normalize(turned(float3(0.86, -0.06, -0.52), -drift)), l1 = normalize(turned(float3(-0.85, -0.10, -0.53), -drift)), l2 = normalize(float3(0.10, -0.88, -0.46));
    colour += 1.30 * rainbow(l0 + v, out_, along) + 1.30 * rainbow(l1 + v, out_, along) + 1.10 * rainbow(l2 + v, out_, along);
    return colour;
}
// A cartridge, a card, a diskette: `print` its face with the label on it, `relief` and `material` as box3d::surface() makes them.
INLINE float4 shadeMedium(float3 world, float3 local_normal, float2 uv, float part, Box c, TEXTURE print, TEXTURE relief, TEXTURE material, TEXTURE film) {
    float3 ax = normalize(c.m0.xyz), ay = normalize(c.m1.xyz), az = normalize(c.m2.xyz);
    float3 v = normalize(float3(0, 0, -c.camera.x) - world);
    bool face = part > 0.5 && part < 1.5, foot = part > 2.5 && part < 3.5, wall = part > 2.5;
    float2 place = uv * float2(1.0 / c.camera.w, 1.0);
    float3 l = local_normal, base = c.plastic.rgb, kind = float3(0, 0, 0);
    float hollow = 1.0;
    if (face) {
        float3 r = PICK(relief, uv).xyz;
        l = normalize(float3((r.xy - 0.5) * 3.4, -1.0));
        hollow = r.z;
        kind = PICK(material, uv).xyz;
        base = lerp(c.plastic.rgb, PICK(print, uv).rgb, kind.x);
    }
    bool umd = c.plastic.w > 1.5;
    float2 round_ = float2((uv.x - 0.5) / c.camera.w, uv.y) / c.look.w - float2(0.0, 32.5); // From a UMD's middle, millimetres.
    float3 n = normalize(l.x * ax + l.y * ay + l.z * az);
    float bend = min(0.6, 1.2 * length(fwidth(n)));
    float label = kind.x, steel = kind.y, reel = saturate(kind.z * 2.0 - 1.0), hole = saturate(1.0 - abs(kind.z * 2.0 - 1.0) * 2.0);
    // The mould's fine grain; the sticker is smooth and a little wavy.
    float2 grain = PICK_TILE(film, place * 5.0).zz - PICK_TILE(film, place * 5.0 + float2(0.004, 0.0)).zz;
    float rough = (1.0 - label) * (1.0 - steel) * (1.0 - reel);
    float2 wave = (PICK_TILE(film, place * 0.6).xy - 0.5) * 0.10 * label;
    float3 m = normalize(n + (ax * (grain.x * 0.07 * rough + wave.x) + ay * (grain.y * 0.07 * rough + wave.y)));

    float gold = 0.0;
    if (wall) {
        hollow = 0.80;
        float across = uv.x - 0.5;
        if (foot && c.look.y > 0.0 && abs(across) < c.look.y) { // The slot in its foot, the contacts on their board inside.
            float mouth = smoothstep(0.24, 0.27, uv.y) * (1.0 - smoothstep(0.73, 0.76, uv.y));
            float pin = frac_((across + c.look.y) / (2.0 * c.look.y) * c.look.z);
            gold = mouth * smoothstep(0.16, 0.24, pin) * (1.0 - smoothstep(0.76, 0.84, pin)) * smoothstep(0.40, 0.43, uv.y) * (1.0 - smoothstep(0.57, 0.60, uv.y));
            base = lerp(base, float3(0.02, 0.03, 0.025), mouth);
            base = lerp(base, float3(0.86, 0.66, 0.30), gold);
        } else if (c.look.y > 0.0) hollow *= 1.0 - 0.55 * (1.0 - smoothstep(0.012, 0.035, abs(uv.y - 0.55))); // Where its two halves meet.
    }
    base = linear3(base);
    float3 key = normalize(turned(float3(-0.62, -0.58, -0.53), -c.camera.y));
    float3 fill = normalize(turned(float3(0.80, -0.15, -0.58), -c.camera.y));
    float lit = 0.34 + 0.84 * saturate(dot(m, key)) + 0.26 * saturate(dot(m, fill)) + 0.10 * saturate(-m.y);
    float facing = saturate(dot(m, v)), edge = pow(1.0 - facing, 5.0);
    // Plastic: a wide, dull shine. Sticker: varnish. Steel: only its reflection, drawn out along the brushing.
    float3 r = reflect(-v, m);
    float3 dull = studio(r, 0.30 + bend, c.camera.y), clear_ = studio(r, 0.07 + bend, c.camera.y);
    float3 colour = base * lit * hollow;
    colour += dull * (0.095 + 0.50 * edge) * hollow * hollow * rough;
    colour += clear_ * (0.035 + 0.55 * edge) * label;
    if (steel > 0.0) {
        float scratch = PICK_TILE(film, float2(place.x * 0.35, place.y * 9.0)).z - 0.5;
        float3 s = float3(0, 0, 0);
        s += studio(reflect(-v, normalize(n + ay * (0.10 * scratch - 0.35))), 0.20, c.camera.y);
        s += studio(reflect(-v, normalize(n + ay * (0.10 * scratch))), 0.20, c.camera.y);
        s += studio(reflect(-v, normalize(n + ay * (0.10 * scratch + 0.35))), 0.20, c.camera.y);
        colour = lerp(colour, (s * 0.15 + 0.18 * lit + 0.03 * scratch) * float3(0.92, 0.94, 0.98) * hollow, steel);
    }
    colour = lerp(colour, base * 0.0 + float3(0.012, 0.009, 0.007) + clear_ * 0.10, reel);
    colour = lerp(colour, float3(0.002, 0.002, 0.002), hole);
    if (c.plastic.w > 0.0 && !umd) { // Clear plastic: the light goes through, the board and its chip show dimly.
        float through = c.plastic.w * (1.0 - label);
        float2 at = uv + (face ? float2(dot(v, ax), dot(v, ay)) / max(0.3, dot(v, n)) * 0.03 : float2(0, 0));
        float2 q = abs(at - float2(0.5, 0.52)) - float2(0.40, 0.42);
        float board = face ? 1.0 - smoothstep(-0.012, 0.012, max(q.x, q.y)) : 0.0;
        float2 chip = abs(at - float2(0.68, 0.24)) - float2(0.15, 0.055);
        float dark_ = face ? 1.0 - smoothstep(-0.008, 0.008, max(chip.x, chip.y)) : 0.0;
        float traces = 0.5 + 0.5 * smoothstep(0.35, 0.65, frac_(at.x * 17.0)) * smoothstep(0.52, 0.50, at.y);
        float3 inner = lerp(base * 1.05, linear3(float3(0.20, 0.44, 0.34)) * traces + base * 0.16, 0.80 * board);
        inner = lerp(inner, float3(0.018, 0.020, 0.022) + base * 0.10, 0.88 * dark_);
        float speck = pow(PICK_TILE(film, place * 3.0).z, 24.0);
        colour = lerp(colour, inner * (0.34 + 0.52 * lit) + base * 0.9 * pow(1.0 - facing, 2.0) + clear_ * (0.05 + 0.6 * edge) + speck * 0.10 * lit, through);
    }
    if (umd && face && label > 0.0) {
        // The disc lies a millimetre under its window; a white cap over its hub.
        float2 shift = float2(dot(v, ax), dot(v, ay)) / max(0.3, dot(v, n)) * 1.1;
        float2 on = round_ - shift;
        float cap = 1.0 - smoothstep(14.4, 14.7, length(round_)), rim = smoothstep(27.4, 29.2, length(round_));
        float2 under = float2(on.x * c.look.w * c.camera.w + 0.5, (on.y + 32.5) * c.look.w);
        float3 art = linear3(PICK(print, lerp(under, uv, cap)).rgb);
        float3 disc = art * lit * 0.92 + discFace(v, n, ax, ay, on, c.camera.y) * 0.20 * (0.35 + art);
        disc *= (1.0 - 0.55 * rim) * lerp(1.0, 0.55, smoothstep(17.2, 14.7, length(round_)) * (1.0 - cap));
        disc = lerp(disc, art * (0.25 + 0.80 * lit), cap);
        float2 wavy = (PICK_TILE(film, place * 0.35).xy - 0.5) * 0.02;
        disc = disc * 0.95 + studio(reflect(-v, normalize(n + ax * wavy.x + ay * wavy.y)), 0.025 + bend, c.camera.y) * (0.050 + 0.70 * edge);
        colour = lerp(colour, disc, label);
    }
    if (umd && part > 1.5 && part < 2.5) {
        // Its back: open over the hub and, for the laser, from there to the edge.
        float hub = length(round_) - 9.2;
        float2 slot = abs(round_ - float2(0.0, 19.4)) - float2(8.2, 8.6);
        float opening = min(hub, length(max(slot + 1.6, float2(0, 0))) + min(max(slot.x, slot.y) + 1.6, 0.0) - 1.6);
        float soft = max(0.10, fwidth(opening));
        float open = 1.0 - smoothstep(-soft, soft, opening);
        float shade_ = lerp(0.35, 1.0, smoothstep(0.0, 1.5, -opening));
        float3 inside_ = discFace(v, n, ax, ay, round_, c.camera.y) * shade_;
        float plate = 1.0 - smoothstep(7.0, 7.3, length(round_)); // The steel its drive holds it by.
        float3 metal = (0.20 * lit + 0.17 * studio(r, 0.26, c.camera.y)) * float3(0.95, 0.96, 1.0) * (0.85 + 0.15 * smoothstep(0.0, 0.3, abs(length(round_) - 4.0))) * lerp(0.10, 1.0, smoothstep(1.4, 1.7, length(round_)));
        inside_ = lerp(inside_, metal, plate);
        float ridge = exp(-pow(opening - 0.7, 2.0) * 9.0);
        colour = lerp(colour * (1.0 - 0.22 * ridge), inside_, open);
        colour *= 1.0 - 0.16 * exp(-pow(length(round_) - 29.6, 2.0) * 7.0); // Where the two halves are welded.
    }
    colour += dull * float3(0.95, 0.70, 0.30) * 0.35 * gold;
    return float4(shown3(colour), 1.0);
}

// Uneven values between 0 and 1, the same for the same place: where a carton is worn must be there from its first frame.
INLINE float speck(float2 p) { return frac_(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }
INLINE float uneven(float2 p) {
    float2 i = floor(p), f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(speck(i), speck(i + float2(1, 0)), f.x), lerp(speck(i + float2(0, 1)), speck(i + float2(1, 1)), f.x), f.y);
}

INLINE float4 shade(float3 world, float3 local_normal, float2 uv, float part, Box c, TEXTURE front, TEXTURE back, TEXTURE spine, TEXTURE film) {
    if (c.look.x > 2.5) return shadeMedium(world, local_normal, uv, part, c, front, back, spine, film);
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
        float pixel = max(fwidth(e.x), fwidth(e.y)), old = c.wear.y;
        float reach = max(0.55, fwidth(near) * 1.5); // Never thinner than a pixel: it would come out dashed.
        float worn = (1.0 - smoothstep(0.0, reach, near)) * (0.10 + 0.30 * smoothstep(0.50, 0.62, PICK_TILE(film, place * 0.7).x)) * (0.55 / reach);
        if (old > 0.0) {
            // Millimetres on this face, its own part of the noise; the paper goes from the edges in stretches, from the
            // corners always, and most where one is crushed.
            float2 on = (is_front || is_back ? uv * float2(1.0 / tall, 1.0) / millimetre : float2(uv.x * 40.0, uv.y / millimetre)) + c.wear.x * 3.7 + part * 61.0;
            float right_ = is_back ? 1.0 - uv.x : is_spine ? 0.0 : is_side ? 1.0 : uv.x;
            float back_ = is_front ? 0.0 : is_back ? 1.0 : is_side ? 1.0 - uv.x : is_spine ? uv.x : uv.y;
            float foot = is_lid ? step(0.0, local_normal.y) : uv.y;
            float corner = step(0.5, right_) + 2.0 * step(0.5, foot) + 4.0 * step(0.5, back_);
            float crushed = max(1.0 - step(0.5, abs(corner - c.wear.z)), 1.0 - step(0.5, abs(corner - c.wear.w)));
            float stretch = uneven(on / 17.0), fray = uneven(on * 1.3) * 0.6 + uneven(on * 3.1) * 0.4;
            float far_ = length(e), soft = max(0.22, pixel);
            float wide = old * (0.22 + 2.1 * smoothstep(0.52, 0.92, stretch)) * (0.35 + 1.3 * fray);
            float rubbed = 1.0 - smoothstep(wide - soft * 0.5, wide + soft * 0.5, near);
            float round_ = old * lerp(1.6 + 2.4 * uneven(on / 9.0 + 7.0), 6.5, crushed) * (0.45 + 1.1 * fray);
            rubbed = max(rubbed, 1.0 - smoothstep(round_ - soft, round_ + soft, far_));
            // Where the crushed corner folded: a broken line round it, and scuffs behind it.
            float fold = abs(far_ - (8.5 + 3.5 * uneven(on / 5.0)));
            float line_ = crushed * old * (1.0 - smoothstep(0.10, 0.10 + soft, fold)) * smoothstep(0.35, 0.60, uneven(on / 3.0 + 31.0)) * min(1.0, 0.45 / soft);
            float scuff = old * smoothstep(0.80, 0.92, uneven(on * float2(0.9, 0.35))) * (1.0 - smoothstep(0.0, 7.0, near)) * 0.35;
            worn = saturate(max(max(worn, rubbed * 0.92), max(line_ * 0.7, scuff)));
        }
        base = lerp(base, float3(0.62, 0.59, 0.54) * (1.0 - 0.18 * old * uneven(e * 2.3 + 5.0)), saturate(worn));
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
