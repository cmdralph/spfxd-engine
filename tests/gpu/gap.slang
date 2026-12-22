// Reads fragment slots 0 and 2 and leaves slot 1 alone, like the engine's sprite and mesh shaders.
Sampler2D spfx_albedo;
Sampler2D spfx_lights;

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
  return spfx_albedo.Sample(v.uv) * spfx_lights.Sample(v.uv);
}
