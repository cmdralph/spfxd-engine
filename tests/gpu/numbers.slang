// Shows vertex attributes of every format, and numbers fetched from a float texture in both stages. Each
// instance is one cell of a row and shows what `which` says.
struct Vertex {
  [[vk::location(0)]] float2 corner : CORNER; // 0 to 1
  [[vk::location(1)]] uint which : WHICH;     // The rest is per instance.
  [[vk::location(2)]] uint2 pair : PAIR;
  [[vk::location(3)]] uint4 four : FOUR;
  [[vk::location(4)]] float4 bytes : BYTES;
  [[vk::location(5)]] float4 signed_bytes : SIGNED;
  [[vk::location(6)]] float3 three : THREE;
  [[vk::location(7)]] uint whole : WHOLE;
};

struct Varyings {
  float4 clip : SV_Position;
  nointerpolation float4 color : COLOR;
  nointerpolation uint which : WHICH;
};

Sampler2D numbers;

[shader("vertex")]
Varyings vertex_main(Vertex v) {
  Varyings o;
  o.clip = float4((float(v.which) + v.corner.x) / 4.0 - 1.0, v.corner.y * 2.0 - 1.0, 0.5, 1.0);
  o.which = v.which;
  o.color = float4(0.0);
  if (v.which == 0) o.color = float4(float(v.pair.x) / 65535.0, float(v.pair.y) / 255.0, 0.0, 1.0);
  if (v.which == 1) o.color = float4(v.four) / 255.0;
  if (v.which == 2) o.color = v.bytes;
  if (v.which == 3) o.color = float4(-v.signed_bytes.x, v.signed_bytes.yzw);
  if (v.which == 4) o.color = float4(v.three, 1.0);
  if (v.which == 5)
    o.color = float4(float(v.whole & 255), float((v.whole >> 8) & 255), float((v.whole >> 16) & 255),
                     float(v.whole >> 24)) / 255.0;
  if (v.which == 6) o.color = numbers.Load(int3(2, 1, 0)) / 1000000.0;
  return o;
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  if (v.which == 7) return numbers.Load(int3(int(v.clip.x) & 3, int(v.clip.y) & 1, 0)) / 1000000.0;
  return v.color;
}
