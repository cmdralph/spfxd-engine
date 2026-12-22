// The smallest shader that uses the engine's module, a file of its own folder and an image of its own.
import spfx;
#include "tint.slang"

Sampler2D picture;

struct Varyings {
  float4 clip : SV_Position;
  float2 uv : UV;
};

[shader("vertex")]
Varyings vertex_main([[vk::location(0)]] float2 corner : CORNER) {
  Varyings o;
  o.clip = mul(spfx_pass.view_proj, float4(corner, 0.0, 1.0));
  o.uv = corner;
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  return tinted(picture.Sample(v.uv));
}
