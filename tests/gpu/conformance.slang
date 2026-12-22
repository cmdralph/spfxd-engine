// Paints quads for the conformance tests. The mode says what a pixel shows.
import spfx;

struct Vertex {
  [[vk::location(0)]] float4 position : POSITION; // Clip space.
  [[vk::location(1)]] float2 uv : UV;
  [[vk::location(2)]] float4 color : COLOR;
};

struct Varyings {
  float4 clip : SV_Position;
  float2 uv : UV;
  float4 color : COLOR;
};

struct Params {
  float4 mode; // x: 0 colour, 1 image times colour, 2 pixel position, 3 image encoded to sRGB
};

ConstantBuffer<Params> params;
Sampler2D image;

[shader("vertex")]
Varyings vertex_main(Vertex v) {
  Varyings o;
  o.clip = v.position;
  o.uv = v.uv;
  o.color = v.color;
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  float4 texel = image.Sample(v.uv);
  if (params.mode.x > 2.5) return float4(spfx_to_srgb(texel.rgb), texel.a);
  if (params.mode.x > 1.5) return float4(floor(v.clip.xy) / 255.0, 0.0, 1.0);
  if (params.mode.x > 0.5) return texel * v.color;
  return v.color;
}
