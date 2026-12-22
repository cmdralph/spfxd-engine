// Shows the image in fragment slot 1, the one gap.slang leaves alone.
Sampler2D spfx_normal;

struct Varyings {
  float4 clip : SV_Position;
  float2 uv : UV;
};

[shader("vertex")]
Varyings vertex_main([[vk::location(0)]] float4 position : POSITION, [[vk::location(1)]] float2 uv : UV) {
  Varyings o;
  o.clip = position;
  o.uv = uv;
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  return spfx_normal.Sample(v.uv);
}
