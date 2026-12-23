// The engine's sprite shader (shaders/sprite.slang). One source for 2D layers and for sprites in the 3D
// world: the cooker builds it plain and with SPFX_CUTOUT. Locations match rnd_gpu_sprite.
import spfx;

struct Vertex {
  [[vk::location(0)]] float2 corner : CORNER; // (-1,-1) (1,-1) (1,1) (-1,1); indices 0 1 2 0 2 3
  [[vk::location(1)]] float3 position : POSITION;
  [[vk::location(2)]] float3 axis_x : AXIS_X;
  [[vk::location(3)]] float3 axis_y : AXIS_Y;
  [[vk::location(4)]] uint4 rect : RECT;
  [[vk::location(5)]] float4 color : COLOR;
  [[vk::location(6)]] uint2 page_flags : PAGE;
};

struct Varyings {
  float4 clip : SV_Position;
  float2 texel : TEXEL;
  float3 world : WORLD;
  float3 normal : NORMAL;
  float4 color : COLOR;
  nointerpolation float4 bounds : BOUNDS;
  nointerpolation uint2 page_flags : PAGE;
};

[shader("vertex")]
Varyings vertex_main(Vertex v) {
  Varyings o;
  o.world = v.position + v.axis_x * v.corner.x + v.axis_y * v.corner.y;
  o.clip = mul(spfx_pass.view_proj, float4(o.world, 1.0));
  float4 r = float4(v.rect);
  o.texel = float2(v.corner.x > 0.0 ? r.z : r.x, v.corner.y > 0.0 ? r.y : r.w);
  o.bounds = float4(min(r.xy, r.zw) + 0.5, max(r.xy, r.zw) - 0.5);
  o.normal = cross(v.axis_x, v.axis_y);
  o.color = float4(spfx_to_linear(v.color.rgb), v.color.a);
  o.page_flags = v.page_flags;
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  bool sharp = (v.page_flags.y & SPFX_SPRITE_SHARP) != 0;
  float4 base = spfx_sample_image(v.texel, v.bounds, v.page_flags.x, sharp) * v.color;
  float3 normal = spfx_face_viewer(normalize(v.normal), v.world);
#ifdef SPFX_CUTOUT
  float coverage = spfx_cutout(base.a, spfx_material.surface.z);
  if (coverage <= 0.0) discard;
  base.a = 1.0;
#endif
  float3 rgb = base.rgb;
  if ((v.page_flags.y & SPFX_SPRITE_UNLIT) == 0 && base.a > 0.0) {
    if (spfx_pass.mode.x > 0.5) {
      rgb = spfx_light_flat(base.rgb, v.world, v.clip.xy);
    } else {
      Surface s = {};
      s.albedo = base;
      s.normal = normal;
      s.roughness = spfx_material.surface.x;
      s.world_position = v.world;
      rgb = spfx_light_surface(s, v.clip.xy);
    }
  }
#ifdef SPFX_CUTOUT
  return spfx_output_cutout(rgb, coverage);
#else
  return spfx_output(rgb, base.a);
#endif
}
