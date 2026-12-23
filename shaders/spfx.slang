// The engine shader module (shaders/spfx.slang). Every engine pass and every material imports it.
// It contains no binding numbers: the cooker assigns them from the reserved names (spfx/shader_format.h).
// The structs mirror src/render/render_list.h.
module spfx;

public static const uint SPFX_SPRITE_SHARP = 1;
public static const uint SPFX_SPRITE_UNLIT = 2;

public struct SpfxFrame {
  public float4 ambient;         // w: time
  public float4 ambient_2d;      // w: number of suns
  public float4 camera_position; // w: 1 for an orthographic camera
  public float4 view_depth;
  public float4 slice; // scale, bias, slice count, light count
  public float4 sun_direction[4];
  public float4 sun_color[4];
};

public struct SpfxPass {
  public float4x4 view_proj;
  public float4 viewport;
  // x: flat 2D lighting, y: the target is the canvas, which stores sRGB values, z: the target has several samples
  // per pixel and cut-out surfaces choose theirs by alpha
  public float4 mode;
};

public struct SpfxMaterial {
  public float4 base_color;
  public float4 emissive;
  public float4 surface; // roughness, metallic, cutout threshold, double sided
};

public ConstantBuffer<SpfxFrame> spfx_frame;
public ConstantBuffer<SpfxPass> spfx_pass;
public ConstantBuffer<SpfxMaterial> spfx_material;
public Sampler2DArray spfx_albedo;
public Sampler2D spfx_lights; // RGBA32F data: lights, cluster cells, light numbers

public float3 spfx_to_linear(float3 c) {
  float3 low = c / 12.92;
  float3 high = pow((max(c, 0.0) + 0.055) / 1.055, 2.4);
  return lerp(high, low, step(c, float3(0.04045)));
}

public float3 spfx_to_srgb(float3 c) {
  float3 low = c * 12.92;
  float3 high = 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055;
  return lerp(high, low, step(c, float3(0.0031308)));
}

// Every colour output goes through here, premultiplied. The canvas stores sRGB values and alpha. The 3D scene's
// targets store linear light and, instead of alpha, how much of what lies behind them shows: opaque surfaces
// write 0, so the blending can keep it 0 where alpha chooses the samples. Nothing in the scene is brighter than
// white, because a sample that is would outweigh its neighbours in the average and leave the edge stepped.
public float4 spfx_output(float3 rgb, float alpha) {
  if (spfx_pass.mode.y > 0.5) return float4(spfx_to_srgb(rgb) * alpha, alpha);
  return float4(saturate(rgb) * alpha, 1.0 - alpha);
}

// How much of this pixel a cut-out surface covers. The edge runs where alpha crosses the threshold. With several
// samples it is one pixel wide, whatever the size of the texels; with one sample it is hard. Takes derivatives,
// so call it outside branches.
public float spfx_cutout(float alpha, float threshold) {
  float2 slope = float2(ddx(alpha), ddy(alpha));
  float smooth_edge = saturate((alpha - threshold) / max(length(slope), 1e-4) + 0.5);
  return spfx_pass.mode.z > 0.5 ? smooth_edge : step(threshold, alpha);
}

// The output of a cut-out surface: `coverage` says which share of the samples takes the colour.
public float4 spfx_output_cutout(float3 rgb, float coverage) {
  return float4(saturate(rgb), spfx_pass.mode.z > 0.5 ? coverage : 0.0);
}

// `texel` is in texels, `bounds` the half-texel-inset rectangle of the image in its page. With `sharp`, texel
// edges stay hard and are antialiased over one screen pixel, using one linear sampler. Takes derivatives, so call
// it outside branches.
public float4 spfx_sample_image(float2 texel, float4 bounds, uint page, bool sharp) {
  uint width, height, layers;
  spfx_albedo.GetDimensions(width, height, layers);
  // The gradient's length, not fwidth, which would blur rotated sprites. At whole multiples the pixel centres
  // beside an edge land exactly where the blend ends: ending it 2 % sooner keeps rounding from leaking the
  // neighbouring texel into them.
  float2 dx = ddx(texel), dy = ddy(texel);
  float2 span = max(sqrt(dx * dx + dy * dy), float2(1e-4)) * 0.98;
  float2 cell = floor(texel - 0.5);
  float2 edge = saturate((texel - 1.0 - cell) / span + 0.5);
  float2 at = clamp(sharp ? cell + 0.5 + edge : texel, bounds.xy, bounds.zw);
  return spfx_albedo.Sample(float3(at / float2(float(width), float(height)), float(page)));
}

float4 spfx_data(uint texel) {
  return spfx_lights.Load(int3(int(texel & 1023), int(texel >> 10), 0));
}

struct Light {
  float3 position;
  float range;
  float3 color;
  uint kind;
  float3 direction;
  float cos_outer;
  float cos_inner;
};

Light spfx_light(uint number) {
  uint base = number * 4;
  float4 a = spfx_data(base), b = spfx_data(base + 1), c = spfx_data(base + 2), d = spfx_data(base + 3);
  Light l = { a.xyz, a.w, b.xyz, uint(b.w), c.xyz, c.w, d.x };
  return l;
}

// The (first index, count) of the cluster this pixel falls in.
uint2 spfx_cell(uint table, float2 pixel, uint slice) {
  float2 at = saturate((pixel - spfx_pass.viewport.xy) / spfx_pass.viewport.zw);
  uint x = min(uint(at.x * 16.0), 15u), y = min(uint(at.y * 9.0), 8u);
  float4 cell = spfx_data(table + x + 16 * (y + 9 * slice));
  return uint2(uint(cell.x), uint(cell.y));
}

uint spfx_light_number(uint index) {
  return uint(spfx_data(5120 + index / 4)[index & 3]);
}

// Bright near the light with a long soft tail: 1 at the light, and 0 with no slope at `range`.
float spfx_falloff(float distance_squared, float range) {
  float d = distance_squared / (range * range), x = saturate(1.0 - d);
  return x * x / (1.0 + 10.0 * d);
}

float spfx_cone(float along, Light l) {
  float x = saturate((along - l.cos_outer) / max(l.cos_inner - l.cos_outer, 1e-4));
  return x * x;
}

// 2D layers: ambient plus point and spot lights by distance in the XY plane. Suns do not light layers, so a
// scene's daylight never washes out its interface.
public float3 spfx_light_flat(float3 albedo, float3 world, float2 pixel) {
  float3 sum = spfx_frame.ambient_2d.rgb;
  if (spfx_frame.slice.w < 0.5) return albedo * sum; // The light texture holds nothing for this view.
  uint2 cell = spfx_cell(4480, pixel, 0);
  for (uint i = 0; i < cell.y; i++) {
    Light l = spfx_light(spfx_light_number(cell.x + i));
    float2 away = world.xy - l.position.xy;
    float power = spfx_falloff(dot(away, away), l.range);
    float2 aim = l.direction.xy; // A spot pointing along Z acts as a point light on layers.
    if (l.kind == 3 && dot(aim, aim) > 0.01)
      power *= spfx_cone(dot(away / max(length(away), 1e-4), normalize(aim)), l);
    sum += l.color * power;
  }
  return albedo * sum;
}

public struct Surface {
  public float4 albedo; // linear, straight alpha
  public float3 normal; // world space
  public float roughness;
  public float metallic;
  public float3 emissive;
  public float2 uv;            // read only
  public float2 texel;         // read only, sprites
  public float3 world_position; // read only
  public float4 custom;        // read only: the object's `custom` value
  public float time;           // read only
};

float3 spfx_to_eye(float3 world) {
  return spfx_frame.camera_position.w > 0.5 ? -spfx_frame.view_depth.xyz
                                            : spfx_frame.camera_position.xyz - world;
}

// Turns a normal towards the side of the surface that is seen. It compares with the triangle's own plane, not
// with the view direction, because a smooth normal may lean away from the eye near a silhouette. Takes
// derivatives, so call it outside branches.
public float3 spfx_face_viewer(float3 normal, float3 world) {
  float3 plane = cross(ddx(world), ddy(world));
  if (dot(plane, spfx_to_eye(world)) < 0.0) plane = -plane;
  return dot(normal, plane) < 0.0 ? -normal : normal;
}

// Lambert and GGX. Energy 1 facing a white surface head on gives white.
float3 spfx_brdf(Surface s, float3 v, float3 l, float3 radiance) {
  float ndl = saturate(dot(s.normal, l));
  if (ndl <= 0.0) return float3(0.0); // Also keeps h defined: l = -v only happens behind the surface.
  float3 h = normalize(l + v);
  float ndh = saturate(dot(s.normal, h)), ndv = max(dot(s.normal, v), 1e-4);
  float a = max(s.roughness * s.roughness, 0.002), a2 = a * a, k = a * 0.5;
  float q = ndh * ndh * (a2 - 1.0) + 1.0;
  float d = a2 / (q * q);
  float vis = 0.25 / ((ndl * (1.0 - k) + k) * (ndv * (1.0 - k) + k));
  float3 f0 = lerp(float3(0.04), s.albedo.rgb, s.metallic);
  float3 f = f0 + (1.0 - f0) * pow(1.0 - saturate(dot(v, h)), 5.0);
  return ((1.0 - s.metallic) * s.albedo.rgb + d * vis * f) * radiance * ndl;
}

// The 3D scene: ambient, suns, point and spot lights. The normal must have length 1.
public float3 spfx_light_surface(Surface s, float2 pixel) {
  float3 v = normalize(spfx_to_eye(s.world_position));
  float3 sum = spfx_frame.ambient.rgb * s.albedo.rgb + s.emissive;
  for (uint i = 0; i < uint(spfx_frame.ambient_2d.w); i++)
    sum += spfx_brdf(s, v, -spfx_frame.sun_direction[i].xyz, spfx_frame.sun_color[i].rgb);
  if (spfx_frame.slice.w < 0.5) return sum;
  float depth = max(dot(spfx_frame.view_depth, float4(s.world_position, 1.0)), 1e-4);
  float slice = clamp(log(depth) * spfx_frame.slice.x + spfx_frame.slice.y, 0.0, spfx_frame.slice.z - 1.0);
  uint2 cell = spfx_cell(1024, pixel, uint(slice));
  for (uint i = 0; i < cell.y; i++) {
    Light l = spfx_light(spfx_light_number(cell.x + i));
    float3 to = l.position - s.world_position;
    float d2 = dot(to, to);
    float3 toward = to * rsqrt(max(d2, 1e-6));
    float power = spfx_falloff(d2, l.range);
    if (l.kind == 3) power *= spfx_cone(dot(-toward, l.direction), l);
    sum += spfx_brdf(s, v, toward, l.color * power);
  }
  return sum;
}
