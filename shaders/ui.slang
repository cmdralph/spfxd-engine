// Draws everything the UI toolkit records (src/ui/painter_gfx.c): one instanced quad per box, shadow, glyph,
// image, mark or line. Works in the values that are displayed, not in linear light, and gives premultiplied
// alpha. The locations and the kinds match ui_quad in src/ui/paint.h.
import spfx;

struct UiView {
  float4 size;  // Target width and height, atlas width and height, in pixels.
  float4 mode;  // x: glyph coverage boost, y: 1 if the picture was decoded to linear light.
};
ConstantBuffer<UiView> view;
Sampler2D atlas;
Sampler2DArray picture;

static const uint BOX = 0;
static const uint SHADOW = 1;
static const uint GLYPH = 2;
static const uint IMAGE = 3;
static const uint MARK = 4;
static const uint LINE = 5;

struct Quad {
  [[vk::location(0)]] float2 corner : CORNER; // 0..1 from the top left.
  [[vk::location(1)]] float4 rect : RECT;
  [[vk::location(2)]] float4 radius : RADIUS;
  [[vk::location(3)]] uint4 uv : UV;
  [[vk::location(4)]] uint4 clip : CLIP;
  [[vk::location(5)]] float4 color : COLOR;
  [[vk::location(6)]] float4 color2 : SECOND;
  [[vk::location(7)]] float4 border_color : BORDER;
  [[vk::location(8)]] uint what : WHAT; // kind, border, softness and shape, from the low byte up.
};

struct Varyings {
  float4 position : SV_Position;
  float2 pixel : PIXEL;
  nointerpolation float4 rect : RECT;
  nointerpolation float4 radius : RADIUS;
  nointerpolation float4 uv : UV;
  nointerpolation float4 color : COLOR;
  nointerpolation float4 color2 : SECOND;
  nointerpolation float4 border_color : BORDER;
  nointerpolation uint what : WHAT;
};

[shader("vertex")]
Varyings vertex_main(Quad q) {
  float grow = (q.what & 255) == SHADOW ? float((q.what >> 16) & 255) : 0.0;
  // Clipping moves the corners, so nothing outside is shaded and the fragment stage needs no test.
  float2 low = max(q.rect.xy - grow, float2(q.clip.xy));
  float2 high = max(min(q.rect.zw + grow, float2(q.clip.zw)), low);
  Varyings o;
  o.pixel = lerp(low, high, q.corner);
  o.position = float4(o.pixel / view.size.xy * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.5, 1.0);
  o.rect = q.rect;
  o.radius = q.radius;
  o.uv = float4(q.uv);
  o.color = q.color;
  o.color2 = q.color2;
  o.border_color = q.border_color;
  o.what = q.what;
  return o;
}

// How much of a pixel lies inside an edge that is `d` pixels away from its centre, outside being positive.
float cover(float d) {
  return saturate(0.5 - d);
}

float4 premultiplied(float4 c) {
  return float4(c.rgb * c.a, c.a);
}

// Signed distance to a box with its own radius at each corner, clockwise from the top left.
float box_distance(float2 p, float4 rect, float4 radius) {
  float2 q = p - (rect.xy + rect.zw) * 0.5;
  float2 upper = q.x < 0.0 ? radius.xw : radius.yz;
  float r = q.y < 0.0 ? upper.x : upper.y;
  float2 d = abs(q) - (rect.zw - rect.xy) * 0.5 + r;
  return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - r;
}

float4 draw_box(Varyings v, float2 p) {
  float2 along = saturate((p - v.rect.xy) / (v.rect.zw - v.rect.xy));
  bool across = ((v.what >> 16) & 255) != 0;
  float4 color = lerp(premultiplied(v.color), premultiplied(v.color2), across ? along.x : along.y);
  float outer = cover(box_distance(p, v.rect, v.radius));
  float width = float((v.what >> 8) & 255) * 0.25;
  if (width > 0.0 && outer > 0.0) {
    uint edges = v.what >> 24;
    if (edges == 0) edges = 15;
    // Which of left, top, right and bottom have the border.
    float4 on = float4((edges & 8) != 0 ? 1.0 : 0.0, (edges & 1) != 0 ? 1.0 : 0.0,
                       (edges & 2) != 0 ? 1.0 : 0.0, (edges & 4) != 0 ? 1.0 : 0.0);
    float4 inner = v.rect + float4(on.xy, -on.zw) * width;
    // Between two edges with a border the inside is rounder by its width; elsewhere it keeps the shape.
    float4 both = float4(on.x * on.y, on.y * on.z, on.z * on.w, on.w * on.x);
    float ring = saturate(1.0 - cover(box_distance(p, inner, max(v.radius - both * width, 0.0))) / outer);
    float4 edge = premultiplied(v.border_color) * ring;
    color = color * (1.0 - edge.a) + edge;
  }
  return color * outer;
}

// The area under a bell curve up to x, 0..1.
float2 bell(float2 x) {
  float2 s = sign(x), a = abs(x);
  float2 t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
  t *= t;
  return 0.5 + 0.5 * (s - s / (t * t));
}

// A blurred rounded box: exact across, summed over a few rows down.
float draw_shadow(Varyings v, float2 p) {
  float reach = max(float((v.what >> 16) & 255), 1.0);
  float sigma = reach * 0.5;
  float2 center = (v.rect.xy + v.rect.zw) * 0.5, extent = (v.rect.zw - v.rect.xy) * 0.5;
  float2 q = p - center;
  float r = v.radius.x;
  float from = clamp(-reach, q.y - extent.y, q.y + extent.y);
  float to = clamp(reach, q.y - extent.y, q.y + extent.y);
  float step = (to - from) / 6.0, y = from + step * 0.5, sum = 0.0;
  for (int i = 0; i < 6; i++) {
    float into = min(extent.y - r - abs(q.y - y), 0.0);
    float half_width = extent.x - r + sqrt(max(r * r - into * into, 0.0));
    float2 area = bell((q.x + float2(-half_width, half_width)) * (0.70710678 / sigma));
    sum += (area.y - area.x) * exp(-y * y / (2.0 * sigma * sigma)) * step;
    y += step;
  }
  float amount = sum / (2.50662827 * sigma);
  // Nothing under the box itself, so a see-through one stays clean.
  float up = float((v.what >> 8) & 255);
  return saturate(amount) * (1.0 - cover(box_distance(p, v.rect - float4(0.0, up, 0.0, up), v.radius)));
}

float segment(float2 p, float2 a, float2 b) {
  float2 along = b - a, to = p - a;
  float t = saturate(dot(to, along) / max(dot(along, along), 1e-6));
  return length(to - along * t);
}

float bar(float2 p, float2 center, float2 extent) {
  float2 d = abs(p - center) - extent;
  return max(d.x, d.y);
}

// Shapes on a square of 16 units, in the order of spfx_ui_icon. The result is a distance in pixels.
float mark_distance(uint shape, float2 pixel, float side) {
  float unit = side / 16.0;
  float2 p = pixel / unit;
  float stroke = 0.75;
  // Level and upright strokes cover whole pixels.
  float thick = max(floor(1.5 * unit + 0.5), 1.0);
  float middle = floor((side - thick) * 0.5 + 0.5) + thick * 0.5;
  float reach = floor(4.5 * unit + 0.5);
  if (shape == 1) return (min(segment(p, float2(3.5, 8.5), float2(6.5, 11.5)),
                              segment(p, float2(6.5, 11.5), float2(12.5, 4.75))) - stroke) * unit;
  if (shape == 2) return bar(pixel, middle, float2(reach, thick * 0.5));
  if (shape == 3) return (length(p - 8.0) - 2.5) * unit;
  if (shape == 4) return min(bar(pixel, middle, float2(reach, thick * 0.5)),
                             bar(pixel, middle, float2(thick * 0.5, reach)));
  if (shape == 5) return (min(segment(p, float2(4.25, 4.25), float2(11.75, 11.75)),
                              segment(p, float2(11.75, 4.25), float2(4.25, 11.75))) - stroke) * unit;
  if (shape == 6) return (min(segment(p, float2(6.25, 4.0), float2(10.25, 8.0)),
                              segment(p, float2(10.25, 8.0), float2(6.25, 12.0))) - stroke) * unit;
  if (shape == 7) return (min(segment(p, float2(4.0, 6.25), float2(8.0, 10.25)),
                              segment(p, float2(8.0, 10.25), float2(12.0, 6.25))) - stroke) * unit;
  if (shape == 8) {
    float2 q = float2(p.x, abs(p.y - 8.0));
    return max(4.5 - q.x, dot(q - float2(13.5, 0.0), float2(0.5145, 0.8575))) * unit;
  }
  if (shape == 9) return min(bar(pixel, round(float2(5.5, 8.0) * unit), round(float2(1.5, 5.0) * unit)),
                             bar(pixel, round(float2(10.5, 8.0) * unit), round(float2(1.5, 5.0) * unit)));
  return bar(pixel, round(8.0 * unit), round(4.0 * unit));
}

[shader("fragment")]
float4 fragment_main(Varyings v) : SV_Target {
  float2 p = v.pixel;
  uint kind = v.what & 255, shape = v.what >> 24;
  if (kind == BOX) return draw_box(v, p);
  float2 at = lerp(v.uv.xy, v.uv.zw, (p - v.rect.xy) / (v.rect.zw - v.rect.xy));
  float4 color = premultiplied(v.color);
  if (kind == GLYPH) {
    float a = atlas.SampleLevel(at / view.size.zw, 0.0).r;
    // Matches the weight that systems give text. Marks from the atlas are drawn as they are.
    if (shape == 0) a += a * (1.0 - a) * view.mode.x;
    return color * a;
  }
  if (kind == IMAGE) {
    float4 texel = picture.SampleLevel(float3(at / 65535.0, 0.0), 0.0);
    if (view.mode.y > 0.5) texel.rgb = spfx_to_srgb(texel.rgb);
    return premultiplied(texel * v.color) * cover(box_distance(p, v.rect, v.radius));
  }
  if (kind == SHADOW) return color * draw_shadow(v, p);
  if (kind == MARK) return color * cover(mark_distance(shape, p - v.rect.xy, v.rect.w - v.rect.y));
  float width = float((v.what >> 16) & 255) * 0.25;
  return color * cover(segment(p, v.radius.xy, v.radius.zw) - width * 0.5);
}
