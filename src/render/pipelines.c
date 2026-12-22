// The engine's shaders and pipelines. All are made when the renderer is, except those for a window's own
// format, so nothing is compiled because something became visible.
#include "render/rnd_internal.h"

#include "gen/engine_shaders.h"

static bool load_shader(rnd_renderer *r, const char *name, const unsigned char *bytes, size_t size,
                        spfx_shader_geometry geometry, uint32_t flags, gfx_shader *out) {
  gfx_container container;
  gfx_shader_desc desc = {0};
  if (!gfx_container_open(bytes, size, r->diag, &container)) return false;
  if (!gfx_container_variant(&container, geometry, SPFX_SHADER_PASS_COLOR, flags,
                             gfx_get_caps(r->gfx)->shader_target, &desc)) {
    bas_report(r->diag,
               (spfx_diag){.code = "render.shader-missing",
                           .hint = "The engine was built for another graphics system. Build it again."},
               "The engine's %s shader has no code for this graphics device.", name);
    return false;
  }
  desc.name = name;
  *out = gfx_shader_create(r->gfx, &desc);
  return out->id != 0;
}

#define AT(type, field) (uint16_t)offsetof(type, field)

// Locations as in shaders/sprite.slang, which doesn't read `custom`.
static void sprite_layout(gfx_pipeline_desc *desc) {
  desc->attributes[0] = (gfx_attribute){GFX_FLOAT2, 0, 0};
  desc->attributes[1] = (gfx_attribute){GFX_FLOAT3, 1, AT(rnd_gpu_sprite, position)};
  desc->attributes[2] = (gfx_attribute){GFX_FLOAT3, 1, AT(rnd_gpu_sprite, axis_x)};
  desc->attributes[3] = (gfx_attribute){GFX_FLOAT3, 1, AT(rnd_gpu_sprite, axis_y)};
  desc->attributes[4] = (gfx_attribute){GFX_USHORT4, 1, AT(rnd_gpu_sprite, rect)};
  desc->attributes[5] = (gfx_attribute){GFX_UBYTE4_NORM, 1, AT(rnd_gpu_sprite, color)};
  desc->attributes[6] = (gfx_attribute){GFX_USHORT2, 1, AT(rnd_gpu_sprite, page)}; // And flags.
  desc->stride[0] = 2 * sizeof(float);
  desc->stride[1] = sizeof(rnd_gpu_sprite);
}
_Static_assert(offsetof(rnd_gpu_sprite, flags) == offsetof(rnd_gpu_sprite, page) + 2,
               "page and flags are read as one attribute");

// Locations as in shaders/mesh.slang, which doesn't read `custom` and `bone_base`.
static void mesh_layout(gfx_pipeline_desc *desc) {
  desc->attributes[0] = (gfx_attribute){GFX_FLOAT3, 0, AT(spfx_mesh_vertex, position)};
  desc->attributes[1] = (gfx_attribute){GFX_BYTE4_NORM, 0, AT(spfx_mesh_vertex, normal)};
  desc->attributes[2] = (gfx_attribute){GFX_FLOAT2, 0, AT(spfx_mesh_vertex, uv)};
  for (int row = 0; row < 3; row++)
    desc->attributes[3 + row] =
        (gfx_attribute){GFX_FLOAT4, 1, (uint16_t)(offsetof(rnd_gpu_mesh, model) + (size_t)row * 16)};
  desc->attributes[6] = (gfx_attribute){GFX_UBYTE4_NORM, 1, AT(rnd_gpu_mesh, color)};
  desc->stride[0] = sizeof(spfx_mesh_vertex);
  desc->stride[1] = sizeof(rnd_gpu_mesh);
}

static bool make(rnd_renderer *r, const gfx_pipeline_desc *desc, gfx_pipeline *out) {
  *out = gfx_pipeline_create(r->gfx, desc);
  return out->id != 0;
}

// Makes those that are still missing.
static bool create_canvas(rnd_renderer *r, gfx_format format, rnd_canvas *canvas) {
  gfx_pipeline_desc sprite = {.shader = r->sprite_shader,
                              .color_format = format,
                              .cull = GFX_CULL_NONE,
                              .blend = true,
                              .name = "layer sprites"};
  sprite_layout(&sprite);
  gfx_pipeline_desc composite = {.shader = r->composite_shader,
                                 .attributes[0] = {GFX_FLOAT2, 0, 0},
                                 .stride[0] = 2 * sizeof(float),
                                 .color_format = format,
                                 .cull = GFX_CULL_NONE,
                                 .blend = true,
                                 .name = "scene composite"};
  gfx_pipeline_desc grid = composite;
  grid.shader = r->grid_shader;
  grid.name = "grid";
  canvas->failed = !((canvas->sprite.id || make(r, &sprite, &canvas->sprite)) &&
                     (canvas->composite.id || make(r, &composite, &canvas->composite)) &&
                     (canvas->grid.id || make(r, &grid, &canvas->grid)));
  return !canvas->failed;
}

static bool create_scene(rnd_renderer *r) {
  gfx_pipeline_desc sprite = {.shader = r->sprite_cutout_shader,
                              .color_format = r->scene_format,
                              .depth_format = GFX_DEPTH,
                              .depth = GFX_DEPTH_TEST_WRITE,
                              .cull = GFX_CULL_NONE,
                              .samples = r->samples,
                              .alpha_to_coverage = r->samples > 1,
                              .name = "world sprites"};
  sprite_layout(&sprite);
  gfx_pipeline_desc grid = {.shader = r->grid_shader,
                            .attributes[0] = {GFX_FLOAT2, 0, 0},
                            .stride[0] = 2 * sizeof(float),
                            .color_format = r->scene_format,
                            .depth_format = GFX_DEPTH,
                            .depth = GFX_DEPTH_TEST,
                            .cull = GFX_CULL_NONE,
                            .samples = r->samples,
                            .name = "grid among meshes"};
  if (!make(r, &sprite, &r->scene_sprite) || !make(r, &grid, &r->scene_grid)) return false;

  static const struct {
    gfx_cull cull;
    const char *name, *cutout_name;
  } kinds[RND_MESH_CUTOUT] = {
      [RND_MESH_PLAIN] = {GFX_CULL_BACK, "meshes", "cut-out meshes"},
      [RND_MESH_MIRRORED] = {GFX_CULL_FRONT, "mirrored meshes", "mirrored cut-out meshes"},
      [RND_MESH_DOUBLE_SIDED] = {GFX_CULL_NONE, "double-sided meshes", "double-sided cut-out meshes"}};
  gfx_pipeline_desc mesh = {.color_format = r->scene_format,
                            .depth_format = GFX_DEPTH,
                            .depth = GFX_DEPTH_TEST_WRITE,
                            .samples = r->samples};
  mesh_layout(&mesh);
  for (int i = 0; i < RND_MESH_PIPELINES; i++) {
    bool cutout = i >= RND_MESH_CUTOUT;
    mesh.shader = cutout ? r->mesh_cutout_shader : r->mesh_shader;
    mesh.cull = kinds[i % RND_MESH_CUTOUT].cull;
    mesh.alpha_to_coverage = cutout && r->samples > 1;
    mesh.name = cutout ? kinds[i % RND_MESH_CUTOUT].cutout_name : kinds[i].name;
    if (!make(r, &mesh, &r->scene_mesh[i])) return false;
  }
  return true;
}

bool rnd_pipelines_create(rnd_renderer *r) {
  return load_shader(r, "sprite", spfx_shader_sprite, spfx_shader_sprite_size, SPFX_SHADER_GEOMETRY_SPRITE, 0,
                     &r->sprite_shader) &&
         load_shader(r, "sprite", spfx_shader_sprite, spfx_shader_sprite_size, SPFX_SHADER_GEOMETRY_SPRITE,
                     SPFX_SHADER_VARIANT_CUTOUT, &r->sprite_cutout_shader) &&
         load_shader(r, "mesh", spfx_shader_mesh, spfx_shader_mesh_size, SPFX_SHADER_GEOMETRY_MESH, 0,
                     &r->mesh_shader) &&
         load_shader(r, "mesh", spfx_shader_mesh, spfx_shader_mesh_size, SPFX_SHADER_GEOMETRY_MESH,
                     SPFX_SHADER_VARIANT_CUTOUT, &r->mesh_cutout_shader) &&
         load_shader(r, "composite", spfx_shader_composite, spfx_shader_composite_size,
                     SPFX_SHADER_GEOMETRY_CUSTOM, 0, &r->composite_shader) &&
         load_shader(r, "grid", spfx_shader_grid, spfx_shader_grid_size, SPFX_SHADER_GEOMETRY_CUSTOM, 0,
                     &r->grid_shader) &&
         create_scene(r) && create_canvas(r, GFX_RGBA8, &r->canvas_rgba);
}

static void destroy_canvas(rnd_renderer *r, rnd_canvas *canvas) {
  if (canvas->sprite.id) gfx_pipeline_destroy(r->gfx, canvas->sprite);
  if (canvas->composite.id) gfx_pipeline_destroy(r->gfx, canvas->composite);
  if (canvas->grid.id) gfx_pipeline_destroy(r->gfx, canvas->grid);
}

void rnd_pipelines_destroy(rnd_renderer *r) {
  destroy_canvas(r, &r->canvas_rgba);
  destroy_canvas(r, &r->canvas_bgra);
  if (r->scene_sprite.id) gfx_pipeline_destroy(r->gfx, r->scene_sprite);
  if (r->scene_grid.id) gfx_pipeline_destroy(r->gfx, r->scene_grid);
  for (int i = 0; i < RND_MESH_PIPELINES; i++)
    if (r->scene_mesh[i].id) gfx_pipeline_destroy(r->gfx, r->scene_mesh[i]);
  const gfx_shader shaders[] = {r->sprite_shader,      r->sprite_cutout_shader, r->mesh_shader,
                                r->mesh_cutout_shader, r->composite_shader,     r->grid_shader};
  for (int i = 0; i < BAS_COUNT(shaders); i++)
    if (shaders[i].id) gfx_shader_destroy(r->gfx, shaders[i]);
}

const rnd_canvas *rnd_canvas_for(rnd_renderer *r, gfx_format format) {
  if (format != GFX_RGBA8 && format != GFX_BGRA8) {
    if (!r->reported_target)
      bas_report(r->diag,
                 (spfx_diag){.code = "render.target-format",
                             .hint = "Draw into a window image or a texture of the format RGBA8."},
                 "A view can't be drawn into a texture of this format.");
    r->reported_target = true;
    return NULL;
  }
  rnd_canvas *canvas = format == GFX_BGRA8 ? &r->canvas_bgra : &r->canvas_rgba;
  // The grid's is made last, so the others are there if it is.
  if (canvas->grid.id || (!canvas->failed && create_canvas(r, format, canvas))) return canvas;
  return NULL;
}
