float4 tinted(float4 color) {
  return float4(color.rgb * 0.5, color.a);
}
