// Shows one layer of an array texture for each instance.
struct Vertex {
  [[vk::location(0)]] float4 position : POSITION;
  [[vk::location(1)]] float2 uv : UV;
  [[vk::location(3)]] float2 offset : OFFSET; // Per instance. Location 2 stays empty.
  [[vk::location(4)]] uint2 layer : LAYER;    // Per instance.
};

struct Varyings {
  float4 clip : SV_Position;
  float2 uv : UV;
  nointerpolation uint2 layer : LAYER;
};

Sampler2DArray images;

[shader("vertex")]
Varyings vertex_main(Vertex v) {
  Varyings o;
  o.clip = float4(v.position.xy + v.offset, v.position.zw);
  o.uv = v.uv;
  o.layer = v.layer;
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  return images.Sample(float3(v.uv, float(v.layer.x)));
}
