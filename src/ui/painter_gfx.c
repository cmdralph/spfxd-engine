// Draws the UI's lists with the graphics layer: one shader, one pipeline and one quad drawn many times.
#include "gen/engine_shaders.h"
#include "ui/paint.h"

#include <spfx/shader_format.h>

enum { SLOT_ATLAS = 0, SLOT_PICTURE = 1 }; // In the order shaders/ui.slang declares them.

typedef struct view_values { // UiView in shaders/ui.slang.
  float size[4], mode[4];
} view_values;

typedef struct painter {
  spfx_allocator allocator;
  gfx_device *gfx;
  ui_image_fn image;
  void *user;
  gfx_shader shader;
  gfx_pipeline pipeline, window_pipeline; // For RGBA8, and for windows that store blue first.
  gfx_buffer corners, indices;
  gfx_texture atlas;
  int atlas_width, atlas_height;
} painter;

static void painter_destroy(void *user) {
  painter *p = user;
  gfx_texture_destroy(p->gfx, p->atlas);
  gfx_buffer_destroy(p->gfx, p->corners);
  gfx_buffer_destroy(p->gfx, p->indices);
  gfx_pipeline_destroy(p->gfx, p->pipeline);
  gfx_pipeline_destroy(p->gfx, p->window_pipeline);
  gfx_shader_destroy(p->gfx, p->shader);
  BAS_DELETE(p->allocator, p);
}

static gfx_pipeline make_pipeline(const painter *p, gfx_format format) {
#define FIELD(kind, member)                                                                                  \
  {                                                                                                          \
    .format = (kind), .buffer = 1, .offset = offsetof(ui_quad, member)                                       \
  }
  return gfx_pipeline_create(p->gfx, &(gfx_pipeline_desc){.shader = p->shader,
                                                          .attributes = {{.format = GFX_FLOAT2},
                                                                         FIELD(GFX_FLOAT4, rect),
                                                                         FIELD(GFX_FLOAT4, radius),
                                                                         FIELD(GFX_USHORT4, uv),
                                                                         FIELD(GFX_USHORT4, clip),
                                                                         FIELD(GFX_UBYTE4_NORM, color),
                                                                         FIELD(GFX_UBYTE4_NORM, color2),
                                                                         FIELD(GFX_UBYTE4_NORM, border_color),
                                                                         FIELD(GFX_UINT, kind)},
                                                          .stride = {2 * sizeof(float), sizeof(ui_quad)},
                                                          .color_format = format,
                                                          .cull = GFX_CULL_NONE,
                                                          .blend = true,
                                                          .name = "ui"});
#undef FIELD
}

static void painter_atlas(void *user, const txt_atlas *atlas) {
  painter *p = user;
  int top = atlas->dirty_y, rows = atlas->dirty_h;
  if (!p->atlas.id || atlas->width != p->atlas_width || atlas->height != p->atlas_height) {
    gfx_texture_destroy(p->gfx, p->atlas);
    p->atlas = gfx_texture_create(p->gfx, &(gfx_texture_desc){.width = (uint32_t)atlas->width,
                                                              .height = (uint32_t)atlas->height,
                                                              .format = GFX_R8,
                                                              .name = "ui glyphs"});
    p->atlas_width = atlas->width;
    p->atlas_height = atlas->height;
    top = 0;
    rows = atlas->height;
  }
  if (rows <= 0) return;
  // Whole rows lie together in memory, so the few extra bytes cost less than copying a part out.
  size_t width = (size_t)atlas->width;
  gfx_texture_write(p->gfx, p->atlas,
                    &(gfx_region){.y = (uint32_t)top, .width = (uint32_t)width, .height = (uint32_t)rows},
                    atlas->pixels + (size_t)top * width, (size_t)rows * width);
}

static void draw_run(const painter *p, const ui_draw_list *list, const ui_cmd *cmd, gfx_slice quads) {
  ui_image_info picture = {0};
  if (cmd->image.id && p->image) picture = p->image(p->user, cmd->image);
  if (picture.texture.id)
    gfx_set_texture(p->gfx, GFX_FRAGMENT, SLOT_PICTURE, picture.texture, (gfx_sampler){.linear = true});
  view_values view = {
      .size = {(float)list->width, (float)list->height, (float)BAS_MAX(p->atlas_width, 1),
               (float)BAS_MAX(p->atlas_height, 1)},
      .mode = {list->text_weight, picture.srgb ? 1.0f : 0.0f},
  };
  gfx_set_uniforms(p->gfx, 0, &view, sizeof(view));
  // A picture that isn't loaded leaves its place empty. What else is in the run is drawn all the same.
  bool missing = cmd->image.id && !picture.texture.id;
  uint32_t end = cmd->first + cmd->count;
  for (uint32_t first = cmd->first; first < end;) {
    uint32_t last = missing ? first : end;
    while (last < end && list->quads[last].kind != UI_QUAD_IMAGE) last++;
    if (last > first) {
      uint32_t offset = quads.offset + first * (uint32_t)sizeof(ui_quad);
      gfx_set_vertices(p->gfx, 1, (gfx_slice){quads.buffer, offset});
      gfx_draw(p->gfx, 0, 6, last - first);
    }
    first = missing ? last + 1 : last;
  }
}

static void painter_draw(void *user, const ui_draw_list *list, gfx_texture target, bool clear) {
  painter *p = user;
  if (!list->quad_count && !clear) return;
  gfx_texture_desc into;
  if (!gfx_texture_info(p->gfx, target, &into)) return;
  gfx_pipeline *pipeline = into.format == GFX_BGRA8 ? &p->window_pipeline : &p->pipeline;
  if (!pipeline->id) *pipeline = make_pipeline(p, GFX_BGRA8);

  gfx_slice quads = {0};
  if (list->quad_count) {
    uint32_t bytes = list->quad_count * (uint32_t)sizeof(ui_quad);
    void *memory = gfx_stream(p->gfx, false, bytes, &quads);
    if (!memory) return; // The device is lost.
    memcpy(memory, list->quads, bytes);
  }
  gfx_pass_begin(
      p->gfx,
      &(gfx_pass_desc){.color = target, .color_load = clear ? GFX_LOAD_CLEAR : GFX_LOAD_KEEP, .name = "ui"});
  if (list->quad_count) {
    gfx_set_pipeline(p->gfx, *pipeline);
    gfx_set_vertices(p->gfx, 0, (gfx_slice){.buffer = p->corners});
    gfx_set_indices(p->gfx, (gfx_slice){.buffer = p->indices}, false);
    if (p->atlas.id)
      gfx_set_texture(p->gfx, GFX_FRAGMENT, SLOT_ATLAS, p->atlas, (gfx_sampler){.linear = true});
    for (uint32_t i = 0; i < list->cmd_count; i++) draw_run(p, list, &list->cmds[i], quads);
  }
  gfx_pass_end(p->gfx);
}

ui_painter ui_painter_gfx(gfx_device *gfx, spfx_allocator allocator, ui_image_fn image, void *user) {
  static const float corners[8] = {0, 0, 1, 0, 1, 1, 0, 1};
  static const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
  allocator = bas_allocator_or_default(allocator);
  painter *p = BAS_NEW(allocator, painter);
  *p = (painter){.allocator = allocator, .gfx = gfx, .image = image, .user = user};
  // The container comes from our own build, and the graphics layer reports whatever a driver refuses.
  gfx_container container;
  gfx_shader_desc code;
  bool ok = gfx_container_open(spfx_shader_ui, spfx_shader_ui_size, (spfx_diag_sink){0}, &container) &&
            gfx_container_variant(&container, SPFX_SHADER_GEOMETRY_CUSTOM, SPFX_SHADER_PASS_COLOR, 0,
                                  gfx_get_caps(gfx)->shader_target, &code);
  if (ok) {
    code.name = "ui";
    p->shader = gfx_shader_create(gfx, &code);
    p->pipeline = make_pipeline(p, GFX_RGBA8);
    p->corners = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = sizeof(corners), .name = "ui corners"});
    p->indices = gfx_buffer_create(
        gfx, &(gfx_buffer_desc){.bytes = sizeof(indices), .index = true, .name = "ui indices"});
    ok = p->pipeline.id && gfx_buffer_write(gfx, p->corners, 0, corners, sizeof(corners)) &&
         gfx_buffer_write(gfx, p->indices, 0, indices, sizeof(indices));
  }
  if (!ok) {
    painter_destroy(p);
    return (ui_painter){0};
  }
  return (ui_painter){.user = p, .atlas = painter_atlas, .draw = painter_draw, .destroy = painter_destroy};
}
