// The engine's mesh shader (shaders/mesh.slang): instanced and lit. The cooker builds it plain, which keeps early
// depth rejection, and with SPFX_CUTOUT. Locations match spfx_mesh_vertex and rnd_gpu_mesh.
import spfx;

struct Vertex {
  [[vk::location(0)]] float3 position : POSITION;
  [[vk::location(1)]] float4 normal : NORMAL;
  [[vk::location(2)]] float2 uv : TEXCOORD;
  [[vk::location(3)]] float4 row_x : ROW_X; // Object to world, three rows.
  [[vk::location(4)]] float4 row_y : ROW_Y;
  [[vk::location(5)]] float4 row_z : ROW_Z;
  [[vk::location(6)]] float4 color : COLOR;
};

struct Varyings {
  float4 clip : SV_Position;
  float3 world : WORLD;
  float3 normal : NORMAL;
  float2 uv : TEXCOORD;
  nointerpolation float4 color : COLOR;
};

// Normals follow the cofactor matrix, which is the inverse transpose times the determinant. It stays correct
// under uneven scale and still exists when an object is flattened. A mirrored object has a negative
// determinant, which would turn its normals inside out.
float3 world_normal(Vertex v) {
  float3 x = v.row_x.xyz, y = v.row_y.xyz, z = v.row_z.xyz;
  float3 yz = cross(y, z);
  float3 n = float3(dot(yz, v.normal.xyz), dot(cross(z, x), v.normal.xyz), dot(cross(x, y), v.normal.xyz));
  n *= rsqrt(max(dot(n, n), 1e-30));
  return dot(x, yz) < 0.0 ? -n : n;
}

[shader("vertex")]
Varyings vertex_main(Vertex v) {
  Varyings o;
  float4 local = float4(v.position, 1.0);
  o.world = float3(dot(v.row_x, local), dot(v.row_y, local), dot(v.row_z, local));
  o.clip = mul(spfx_pass.view_proj, float4(o.world, 1.0));
  o.normal = world_normal(v);
  o.uv = v.uv;
  o.color = float4(spfx_to_linear(v.color.rgb), v.color.a);
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  float3 facing = spfx_face_viewer(v.normal, v.world);
  float4 base = spfx_albedo.Sample(float3(v.uv, 0.0)) * spfx_material.base_color * v.color;
#ifdef SPFX_CUTOUT
  float coverage = spfx_cutout(base.a, spfx_material.surface.z);
  if (coverage <= 0.0) discard;
#endif
  Surface s = {};
  s.albedo = float4(base.rgb, 1.0);
  s.normal = normalize(spfx_material.surface.w > 0.5 ? facing : v.normal);
  s.roughness = spfx_material.surface.x;
  s.metallic = spfx_material.surface.y;
  s.emissive = spfx_material.emissive.rgb;
  s.uv = v.uv;
  s.world_position = v.world;
  float3 rgb = spfx_light_surface(s, v.clip.xy);
#ifdef SPFX_CUTOUT
  return spfx_output_cutout(rgb, coverage);
#else
  return spfx_output(rgb, 1.0);
#endif
}
