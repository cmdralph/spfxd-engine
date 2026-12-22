// Copies a picture's texels to the target unchanged, on a mesh as the importer lays it out.
import spfx;

Sampler2DArray picture;

struct Varyings {
  float4 clip : SV_Position;
  float2 uv : TEXCOORD;
};

[shader("vertex")]
Varyings vertex_main([[vk::location(0)]] float3 position : POSITION, [[vk::location(1)]] float4 normal : NORMAL,
                     [[vk::location(2)]] float2 uv : TEXCOORD) {
  Varyings o;
  o.clip = float4(position.xy, 0.5 * normal.z, 1.0);
  o.uv = uv;
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  float4 color = picture.Load(int4(int2(v.uv * 32.0), 0, 0));
  return float4(spfx_to_srgb(color.rgb), color.a);
}
