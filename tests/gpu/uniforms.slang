// Shows what each uniform slot holds: four strips from top to bottom, one for each slot. The left half was read
// by the vertex stage, the right half by the fragment stage.
struct Vertex {
  [[vk::location(0)]] float2 corner : CORNER; // 0 to 1, +Y down.
};

struct Varyings {
  float4 clip : SV_Position;
  float2 corner : CORNER;
  nointerpolation float4 first : FIRST;
  nointerpolation float4 second : SECOND;
  nointerpolation float4 third : THIRD;
  nointerpolation float4 fourth : FOURTH;
};

struct First {
  float4x4 transform;
  float4 value;
};
struct Small {
  float4 value;
};
struct Large {
  float4 values[256]; // All 4096 bytes. The last one is shown.
};

ConstantBuffer<First> slot0;
ConstantBuffer<Small> slot1;
ConstantBuffer<Small> slot2;
ConstantBuffer<Large> slot3;

[shader("vertex")]
Varyings vertex_main(Vertex v) {
  Varyings o;
  o.clip = mul(slot0.transform, float4(v.corner, 0.0, 1.0));
  o.corner = v.corner;
  o.first = slot0.value;
  o.second = slot1.value;
  o.third = slot2.value;
  o.fourth = slot3.values[255];
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  bool left = v.corner.x < 0.5;
  if (v.corner.y < 0.25) return left ? v.first : slot0.value;
  if (v.corner.y < 0.5) return left ? v.second : slot1.value;
  if (v.corner.y < 0.75) return left ? v.third : slot2.value;
  return left ? v.fourth : slot3.values[255];
}
