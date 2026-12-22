// A tinted, textured rectangle: enough to see which bytes a draw read.
struct Tint {
  float4 color;
};
ConstantBuffer<Tint> tint;
Sampler2D image;

struct Varyings {
  float4 clip : SV_Position;
  [[vk::location(0)]] float2 uv : UV;
};

// The instance holds the scale and the offset of a square that reaches from -1 to 1.
[shader("vertex")]
Varyings vertex_main([[vk::location(0)]] float2 corner : CORNER, [[vk::location(1)]] float4 place : PLACE) {
  Varyings o;
  o.clip = float4(corner * place.xy + place.zw, 0.5, 1.0);
  o.uv = corner * float2(0.5, -0.5) + 0.5;
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  return tint.color * image.Sample(v.uv);
}
