// Timothy Lottes' public domain CRT filter, as in src/ui/crt_filter.cpp and src/mac/render/shaders.inc.
#include <flutter/runtime_effect.glsl>

uniform vec4 screen; // size, warp
uniform vec4 mask;   // pattern, dark, light, scale
uniform vec4 scan;   // hardness, pitch, glow, boost
uniform vec4 trail;  // decay, history valid, scan mix, flip Y (rendered textures)
uniform sampler2D scene;
uniform sampler2D previous;
out vec4 frag_color;

vec2 uv(vec2 p) {
  vec2 t = clamp(p, vec2(0.5), screen.xy - 0.5) / screen.xy;
  if (trail.w > 0.5) t.y = 1.0 - t.y;
  return t;
}

vec3 linearLight(vec2 p) {
  return pow(max(texture(scene, uv(p)).rgb, vec3(0.0)), vec3(2.2));
}

float gauss(float d, float scale) { return exp2(scale * d * d); }
vec3 triad(float x) { return x < 0.333 ? mask.zyy : x < 0.666 ? mask.yzy : mask.yyz; }

vec3 pattern(vec2 at) {
  if (mask.x < 1.5) {
    float odd = fract(at.x / 6.0) < 0.5 ? 1.0 : 0.0;
    return triad(fract(at.x / 3.0)) * (fract((at.y + odd) * 0.5) < 0.5 ? mask.y : mask.z);
  }
  if (mask.x < 2.5) return triad(fract(at.x / 3.0));
  if (mask.x > 3.5) at = floor(at * vec2(1.0, 0.5));
  return triad(fract((at.x + at.y * 3.0) / 6.0));
}

void main() {
  vec2 here = FlutterFragCoord().xy;
  vec2 bent = here / screen.xy * 2.0 - 1.0;
  bent *= 1.0 + bent.yx * bent.yx * screen.zw;
  vec2 q = (bent * 0.5 + 0.5) * screen.xy;
  vec3 color = vec3(0.0);
  if (all(greaterThanEqual(q, vec2(0.0))) && all(lessThanEqual(q, screen.xy))) {
    vec2 grid = q / scan.y;
    vec2 base = floor(grid) + 0.5;
    vec2 d = base - grid;
    vec3 lines = vec3(0.0);
    for (int i = -1; i <= 1; ++i)
      lines += linearLight(vec2(q.x, (base.y + float(i)) * scan.y)) * gauss(d.y + float(i), scan.x);
    color = mix(linearLight(q), lines, trail.z);
    if (scan.z > 0.0) {
      vec3 bloom = vec3(0.0);
      for (int y = -2; y <= 2; ++y) {
        vec3 row = vec3(0.0);
        float weight = 0.0;
        for (int x = -3; x <= 3; ++x) {
          float w = gauss(d.x + float(x), -1.5);
          row += linearLight((base + vec2(float(x), float(y))) * scan.y) * w;
          weight += w;
        }
        bloom += row / weight * gauss(d.y + float(y), -2.0);
      }
      color += bloom * scan.z;
    }
    if (mask.x > 0.5) color *= pattern(floor(here / mask.w) + 0.5);
    vec2 edge = min(q, screen.xy - q);
    color *= scan.w * clamp(min(edge.x, edge.y) * 0.5, 0.0, 1.0);
  }
  vec3 shown = pow(max(color, vec3(0.0)), vec3(1.0 / 2.2));
  if (trail.y > 0.5) shown = max(shown, texture(previous, uv(here)).rgb * trail.x);
  frag_color = vec4(clamp(shown, 0.0, 1.0), 1.0);
}
