#pragma once
// The light Gablota's consoles stand in (console3d.hpp): a photographer's studio, y up, the viewer at +z. Rough plastic takes it
// softly, piano black and chrome mirror its lamps; the key lamp throws a shadow.
namespace console3d {
inline constexpr char shader[] = R"(
cbuffer Constants : register(b0) {
    float4 turn0, turn1, turn2;   // The model turned, a row each.
    float4 lens;                  // Across, up, the eye's distance, half a shadow texel.
    float4 lit0, lit1, lit2;      // The turned model as the key lamp sees it, 0..1.
    float4 light;                 // The way to the key lamp.
    float4 looks[512];            // A material: its colour and roughness; then how much of a metal it is and its texture (-1: none).
};
Texture2D shadow_ : register(t0);
SamplerComparisonState inside_ : register(s0);
Texture2DArray pictures_ : register(t1);
SamplerState smooth_ : register(s1);
struct In { float3 position : POSITION; float3 normal : NORMAL; float open : TEXCOORD0; uint material : TEXCOORD1; float2 spot : TEXCOORD2; };
struct Out {
    float4 position : SV_Position;
    centroid float3 world : TEXCOORD0;
    centroid float3 normal : TEXCOORD1;
    centroid float open : TEXCOORD2;
    nointerpolation float4 look : TEXCOORD3;
    nointerpolation float2 metal : TEXCOORD4;
    centroid float2 spot : TEXCOORD5;
};
float3 turned(float3 p) { return float3(dot(turn0.xyz, p), dot(turn1.xyz, p), dot(turn2.xyz, p)); }
float3 lamplit(float3 p) { return float3(dot(lit0, float4(p, 1)), dot(lit1, float4(p, 1)), dot(lit2, float4(p, 1))); }
Out vs(In i) {
    Out o;
    o.world = turned(i.position); o.normal = turned(i.normal); o.open = i.open;
    o.look = looks[i.material * 2]; o.metal = looks[i.material * 2 + 1].xy; o.spot = i.spot;
    float distance = lens.z - o.world.z;
    o.position = float4(o.world.x * lens.x, o.world.y * lens.y, (distance - (lens.z - 1.1)) / 2.2 * distance, distance);
    return o;
}
float4 vsShadow(In i) : SV_Position { float3 p = lamplit(turned(i.position)); return float4(p.x * 2 - 1, 1 - p.y * 2, p.z, 1); }

// A softbox seen in direction `r`: `d` the way to it, `across` its width; brighter in its middle, its edge as soft as the surface is rough.
float lamp(float3 r, float3 d, float3 across, float2 size, float soft) {
    float facing = dot(r, d);
    if (facing <= 0.02) return 0.0;
    float2 p = abs(float2(dot(r, across), dot(r, cross(d, across))) / facing);
    float2 edge = 1.0 - smoothstep(max(size - soft, 0.0), size + soft, p);
    edge *= edge; // Fades out like cloth over a lamp, with no line to show a surface's smallest wave.
    float2 q = p / (size + soft);
    float whole = min(1.0, size.x / (size.x + soft * 0.7)) * min(1.0, size.y / (size.y + soft * 0.7));
    return edge.x * edge.y * whole * (1.0 - 0.45 * saturate(dot(q, q)));
}
float3 studio(float3 r, float rough) {
    float soft = 0.11 + rough * 0.8;
    float3 floor_ = float3(0.130, 0.126, 0.122), wall = float3(0.270, 0.278, 0.295), ceiling = float3(0.090, 0.096, 0.108);
    float wide = 0.16 + 0.6 * rough;
    float3 c = lerp(floor_, wall, smoothstep(-wide, wide * 0.6, r.y + 0.04));
    c = lerp(c, ceiling, smoothstep(0.15 - rough * 0.3, 0.95, r.y));
    c += 3.40 * float3(1.00, 0.98, 0.95) * lamp(r, normalize(float3(-0.30, 0.86, 0.05)), normalize(float3(0.94, 0.33, 0.0)), float2(0.62, 0.34), soft);
    c += 3.00 * float3(0.93, 0.97, 1.00) * lamp(r, normalize(float3(-0.92, 0.22, 0.30)), normalize(float3(0.31, 0.0, 0.95)), float2(0.16, 0.95), soft);
    c += 3.40 * float3(0.95, 0.98, 1.00) * lamp(r, normalize(float3(0.88, 0.26, 0.10)), normalize(float3(-0.11, 0.0, 0.99)), float2(0.11, 1.10), soft);
    c += 2.60 * float3(1.00, 0.99, 0.97) * lamp(r, normalize(float3(0.10, 0.42, -0.90)), float3(1, 0, 0), float2(1.30, 0.13), soft);
    return c;
}
float shadowed(float3 world, float3 n) {
    float3 p = lamplit(world + n * 0.012);
    float step = lens.w * 2.0 * 2.2, sum = 0;
    [unroll] for (int y = -2; y <= 2; ++y)
        [unroll] for (int x = -2; x <= 2; ++x) sum += shadow_.SampleCmpLevelZero(inside_, p.xy + float2(x, y) * step, p.z - 0.0015);
    return sum / 25.0;
}
float3 shown(float3 c) {
    c = max(c, 0.0);
    c = c < 0.60 ? c : 0.60 + 0.40 * (1.0 - exp(-(c - 0.60) / 0.40)); // The brightest parts roll off instead of clipping.
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}
float4 ps(Out i) : SV_Target {
    float3 v = normalize(float3(0, 0, lens.z) - i.world), n = normalize(i.normal);
    clip(dot(n, v) + 0.2); // The inside of a thin wall, a hair behind it.
    if (dot(n, v) < 0) n = normalize(n - v * dot(n, v) * 1.02); // Smoothed past its own horizon.
    float3 painted = pictures_.Sample(smooth_, float3(i.spot, max(i.metal.y, 0.0))).rgb;
    float3 base = i.look.rgb * (i.metal.y < 0.0 ? float3(1, 1, 1) : painted);
    float metal = i.metal.x, open = saturate(i.open), facing = saturate(dot(n, v));
    // Where it bends within a pixel the mirror blurs instead of glittering.
    float bend = min(0.5, 0.8 * length(fwidth(n)));
    float rough = saturate(sqrt(i.look.a * i.look.a + bend * bend));
    float sun = shadowed(i.world, n);
    float key = saturate(dot(n, light.xyz)) * sun;
    float fill = saturate(dot(n, normalize(float3(0.78, 0.18, 0.60)))), front = saturate(dot(n, normalize(float3(-0.25, 0.10, 0.96))));
    float around = lerp(0.26, 0.50, n.y * 0.5 + 0.5);
    float3 soft_light = key * 1.75 * float3(1.00, 0.985, 0.96) + (fill * 0.34 * float3(0.92, 0.96, 1.0) + front * 0.22 + around) * open;
    float3 colour = base * soft_light * (1.0 - metal);
    // Reflections: what plastic or metal sends back straight on, more at a grazing angle, less from rough surfaces.
    float3 f0 = lerp(float3(0.05, 0.05, 0.05), base, metal);
    float graze = pow(1.0 - facing, 5.0);
    float3 back = f0 + (max(float3(1, 1, 1) * (1.0 - rough), f0) - f0) * graze;
    float3 seen = studio(reflect(-v, n), rough);
    float hidden = saturate(pow(facing + open, exp2(-6.0 * rough - 1.0)) - 1.0 + open); // Reflections die in corners sooner than light does.
    float reached = lerp(open, 1.0, sun); // Down a slot, out of the lamps' sight.
    colour += seen * back * lerp(hidden, 1.0, 0.12) * reached * reached;
    // The key lamp's own glint, on the rougher ones.
    float3 h = normalize(light.xyz + v);
    float a = max(0.02, rough * rough), nh = saturate(dot(n, h)), d = nh * nh * (a * a - 1.0) + 1.0;
    colour += back * min(6.0, a * a / (3.14159 * d * d)) * 0.35 * key * smoothstep(0.12, 0.35, rough);
    return float4(shown(colour), 1.0);
}
)";
}
