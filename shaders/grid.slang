// The editor's unit grid (shaders/grid.slang), one quad over the visible part of the view. Colours are sRGB values
// and blend as such, in the canvas as in the overlay that the canvas receives through composite.slang.
import spfx;

// Mirrors rnd_gpu_grid. A pixel p belongs to the point (dot(line_u, p), dot(line_v, p)) / dot(nearness, p) + offset
// of the plane, counted in the narrowest lines the view needs. That holds for flat and for perspective cameras.
struct Grid {
  float4 line_u;   // w: offset
  float4 line_v;   // w: offset
  float4 nearness; // One over the distance along the view axis. w: the eye's height, or 0 for a flat camera.
  float4 depth;    // The plane's depth over the quad's corners. w: pixels per point.
  float4 color;    // Straight alpha.
  float4 more;     // x: how many times ten the narrowest lines are apart, y: `nearness` at the far plane.
};
ConstantBuffer<Grid> spfx_params;

static const float ORDINARY = 0.4; // How opaque ordinary lines are, compared with every tenth one.

struct Varyings {
  float4 clip : SV_Position;
};

// Depth on a plane is linear on the screen, so the corners' depths are enough. What lies behind the horizon or
// the far plane is clipped.
[shader("vertex")]
Varyings vertex_main([[vk::location(0)]] float2 corner : CORNER) {
  Varyings o;
  o.clip = float4(corner, dot(spfx_params.depth.xyz, float3(corner, 1.0)), 1.0);
  return o;
}

// How much of this pixel the nearest line of a family covers. `slope` is the coordinate's change per pixel.
float covered(float at, float slope, float spacing) {
  float turns = at / spacing;
  float pixels = abs(turns - floor(turns + 0.5)) * spacing / slope;
  return saturate(0.5 * max(spfx_params.depth.w, 1.0) + 0.5 - pixels);
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  float3 p = float3(v.clip.xy - spfx_pass.viewport.xy, 1.0);
  float near = max(dot(spfx_params.nearness.xyz, p), 1e-12);
  float2 at = float2(dot(spfx_params.line_u.xyz, p), dot(spfx_params.line_v.xyz, p)) / near;
  float2 du = (spfx_params.line_u.xy - at.x * spfx_params.nearness.xy) / near;
  float2 dv = (spfx_params.line_v.xy - at.y * spfx_params.nearness.xy) / near;
  float2 slope = max(float2(length(du), length(dv)), float2(1e-12));
  float points = 1.0 / (max(slope.x, slope.y) * spfx_params.depth.w); // Between lines one apart, at the least.

  // The narrowest lines that are at least 8 points apart here, and the two next kinds.
  float spacing = 1.0, tens = spfx_params.more.x;
  for (int i = 0; i < 9 && points * spacing < 8.0; i++) {
    spacing *= 10.0;
    tens += 1.0;
  }
  float2 place = at + float2(spfx_params.line_u.w, spfx_params.line_v.w);
  float alpha = 0.0;
  for (int i = 0; i < 3; i++) {
    // Lines appear as they move apart. Every tenth gets stronger just as fast as the lines between them appear.
    float apart = points * spacing;
    float strength = ORDINARY * smoothstep(8.0, 24.0, apart);
    if (tens > 0.5) strength += (1.0 - ORDINARY) * smoothstep(80.0, 240.0, apart);
    alpha = max(alpha, strength * max(covered(place.x, slope.x, spacing), covered(place.y, slope.y, spacing)));
    spacing *= 10.0;
    tens += 1.0;
  }

  // Towards the horizon, and before the far plane would cut the ground off.
  if (spfx_params.nearness.w > 0.0) {
    alpha *= smoothstep(0.01, 0.06, spfx_params.nearness.w / max(length(at), 1e-12));
    alpha *= 1.0 - smoothstep(0.5, 1.0, spfx_params.more.y / near);
  }
  alpha *= spfx_params.color.a;
  float3 color = spfx_params.color.rgb;
  if (spfx_pass.mode.y > 0.5) return float4(color * alpha, alpha);
  return spfx_output(spfx_to_linear(color), alpha);
}
