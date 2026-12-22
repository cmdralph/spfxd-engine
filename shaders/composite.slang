// Lays the 3D scene over the 2D canvas (shaders/composite.slang). The scene holds linear light, premultiplied, and
// in alpha how much of what lies behind shows. The canvas holds sRGB values and blends them as they are, so
// encoding happens here.
import spfx;

Sampler2D scene;

struct Varyings {
  float4 clip : SV_Position;
};

[shader("vertex")]
Varyings vertex_main([[vk::location(0)]] float2 corner : CORNER) {
  Varyings o;
  o.clip = float4(corner, 0.5, 1.0);
  return o;
}

// The scene is as large as the visible part of the view, so every pixel has its own texel.
[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  float4 color = scene.Load(int3(int2(v.clip.xy - spfx_pass.viewport.xy), 0));
  float alpha = 1.0 - color.a;
  // The colour itself is encoded, not its share of the pixel: smooth edges would get a bright rim.
  return float4(spfx_to_srgb(color.rgb / max(alpha, 1e-4)) * alpha, alpha);
}
