// The renderer's lifetime: fixed resources, materials, scene targets and statistics. Drawing is in draw.c.
#include "render/rnd_internal.h"

// ---- Materials ----

static float linear_channel(float c) {
  if (!(c > 0.0f)) return 0.0f; // Also catches NaN.
  if (c > 1.0f) c = 1.0f;
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

spfx_vec3 rnd_linear(spfx_color color) {
  return SPFX_VEC3(linear_channel(color.r), linear_channel(color.g), linear_channel(color.b));
}

static bool is_zero(spfx_color c) {
  return c.r == 0.0f && c.g == 0.0f && c.b == 0.0f && c.a == 0.0f;
}

static void fill_material(rnd_material_slot *slot, const rnd_material_desc *desc) {
  spfx_color base = is_zero(desc->base_color) ? SPFX_RGB(0xffffff) : desc->base_color;
  spfx_vec3 albedo = rnd_linear(base), emissive = rnd_linear(desc->emissive);
  float roughness = desc->roughness > 0.0f ? spfx_clamp(desc->roughness, 0.04f, 1.0f) : 0.8f;
  float metallic = desc->metallic > 0.0f ? spfx_min(desc->metallic, 1.0f) : 0.0f;
  slot->gpu = (rnd_gpu_material){
      .base_color = {albedo.x, albedo.y, albedo.z, base.a},
      .emissive = {emissive.x, emissive.y, emissive.z, 0},
      .surface = {roughness, metallic, RND_CUTOUT_ALPHA, desc->double_sided ? 1.0f : 0.0f}};
  slot->albedo = desc->albedo;
  slot->sampler = desc->sampler;
  slot->double_sided = desc->double_sided;
  slot->cutout = desc->cutout;
}

rnd_material rnd_material_create(rnd_renderer *r, const rnd_material_desc *desc) {
  uint32_t index = r->free_material;
  if (index) {
    r->free_material = r->materials.items[index].next_free;
  } else if ((uint32_t)r->materials.count > RND_MATERIAL_INDEX_MASK) {
    bas_report(r->diag,
               (spfx_diag){.code = "render.too-many-materials",
                           .hint = "Share materials between objects, and destroy those no longer used."},
               "There are more than %u materials.", RND_MATERIAL_INDEX_MASK);
    return (rnd_material){0};
  } else {
    index = (uint32_t)r->materials.count;
    BAS_PUSH(r->allocator, &r->materials, (rnd_material_slot){0});
  }
  rnd_material_slot *slot = &r->materials.items[index];
  slot->live = true;
  fill_material(slot, desc);
  return (rnd_material){slot->generation << RND_MATERIAL_INDEX_BITS | index};
}

// Speaks about each dead handle at most once, and about several that die together only once.
static void report_dead_material(rnd_renderer *r, rnd_material material) {
  for (int i = 0; i < r->dead_material_count; i++)
    if (r->dead_materials[i] == material.id) return;
  if (r->dead_material_count == RND_DEAD_MATERIALS) return;
  r->dead_materials[r->dead_material_count++] = material.id;
  if (r->reported_material) return;
  r->reported_material = true;
  bas_report(r->diag,
             (spfx_diag){.code = "render.dead-material",
                         .hint = "Create the material again, or stop using it before destroying it."},
             "A material is used that no longer exists. Plain white takes its place.");
}

uint32_t rnd_material_slot_of(rnd_renderer *r, rnd_material material) {
  if (!material.id) return 0;
  uint32_t index = material.id & RND_MATERIAL_INDEX_MASK;
  if (index && index < (uint32_t)r->materials.count) {
    const rnd_material_slot *slot = &r->materials.items[index];
    if (slot->live && slot->generation == material.id >> RND_MATERIAL_INDEX_BITS) return index;
  }
  report_dead_material(r, material);
  return 0;
}

bool rnd_material_update(rnd_renderer *r, rnd_material material, const rnd_material_desc *desc) {
  uint32_t index = rnd_material_slot_of(r, material);
  if (index) fill_material(&r->materials.items[index], desc);
  return index != 0;
}

void rnd_material_destroy(rnd_renderer *r, rnd_material material) {
  uint32_t index = rnd_material_slot_of(r, material);
  if (!index) return;
  rnd_material_slot *slot = &r->materials.items[index];
  slot->live = false;
  r->reported_material = false; // There may be new handles to warn about.
  // A slot whose generations are used up retires, so an old handle never comes back to life.
  if (++slot->generation >> (32u - RND_MATERIAL_INDEX_BITS)) return;
  slot->next_free = r->free_material;
  r->free_material = index;
}

// ---- Scene targets ----

static void destroy_scene(rnd_renderer *r, rnd_scene_target *scene) {
  if (scene->samples.id) gfx_texture_destroy(r->gfx, scene->samples);
  if (scene->color.id) gfx_texture_destroy(r->gfx, scene->color);
  if (scene->depth.id) gfx_texture_destroy(r->gfx, scene->depth);
  if (scene->overlay.id) gfx_texture_destroy(r->gfx, scene->overlay);
  *scene = (rnd_scene_target){0};
}

static void free_unused_scenes(rnd_renderer *r, uint64_t frames) {
  for (int i = 0; i < RND_SCENE_TARGETS; i++)
    if (r->scenes[i].color.id && r->scenes[i].last_used + frames < r->frame) destroy_scene(r, &r->scenes[i]);
}

rnd_scene_target *rnd_scene_acquire(rnd_renderer *r, uint32_t width, uint32_t height) {
  for (int i = 0; i < RND_SCENE_TARGETS; i++) {
    rnd_scene_target *scene = &r->scenes[i];
    // Views of one size share a target within a frame too: each is composited before the next is drawn.
    if (scene->color.id && scene->width == width && scene->height == height) {
      scene->last_used = r->frame;
      return scene;
    }
  }
  if (r->failed_width == width && r->failed_height == height) return NULL;

  // Dragging a window's edge asks for a new size every frame. Waiting the usual time for the old ones would
  // pile up gigabytes.
  free_unused_scenes(r, 1);
  rnd_scene_target *scene = &r->scenes[0];
  for (int i = 1; i < RND_SCENE_TARGETS; i++)
    if (r->scenes[i].last_used < scene->last_used) scene = &r->scenes[i];
  destroy_scene(r, scene);

  gfx_texture_desc desc = {
      .width = width, .height = height, .format = r->scene_format, .target = true, .name = "scene"};
  scene->color = gfx_texture_create(r->gfx, &desc);
  desc.samples = r->samples;
  if (r->samples > 1) {
    desc.name = "scene samples";
    scene->samples = gfx_texture_create(r->gfx, &desc);
  }
  desc.format = GFX_DEPTH;
  desc.name = "scene depth";
  scene->depth = gfx_texture_create(r->gfx, &desc);
  bool made = scene->color.id && scene->depth.id && (r->samples == 1 || scene->samples.id);
  r->failed_width = made ? 0 : width;
  r->failed_height = made ? 0 : height;
  if (!made) {
    destroy_scene(r, scene);
    return NULL;
  }
  scene->width = width;
  scene->height = height;
  scene->last_used = r->frame;
  return scene;
}

gfx_texture rnd_scene_overlay(rnd_renderer *r, rnd_scene_target *scene) {
  if (scene->overlay.id || scene->overlay_failed) return scene->overlay;
  gfx_texture_desc desc = {.width = scene->width,
                           .height = scene->height,
                           .format = r->scene_format,
                           .target = true,
                           .name = "scene overlay"};
  scene->overlay = gfx_texture_create(r->gfx, &desc);
  scene->overlay_failed = !scene->overlay.id;
  return scene->overlay;
}

// ---- Lifetime ----

static bool create_resources(rnd_renderer *r) {
  static const float corners[8] = {-1, -1, 1, -1, 1, 1, -1, 1};
  static const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
  static const uint8_t white[4] = {255, 255, 255, 255};
  gfx_device *gfx = r->gfx;
  gfx_buffer_desc vertex_desc = {.bytes = sizeof(corners), .name = "quad corners"};
  gfx_buffer_desc index_desc = {.bytes = sizeof(indices), .index = true, .name = "quad indices"};
  gfx_texture_desc white_desc = {
      .width = 1, .height = 1, .layers = 1, .format = GFX_RGBA8_SRGB, .name = "white"};
  gfx_texture_desc light_desc = {
      .width = RND_DATA_WIDTH, .height = RND_DATA_ROWS, .format = GFX_RGBA32F, .name = "lights"};
  r->quad_vertices = gfx_buffer_create(gfx, &vertex_desc);
  r->quad_indices = gfx_buffer_create(gfx, &index_desc);
  r->white = gfx_texture_create(gfx, &white_desc);
  r->lights = gfx_texture_create(gfx, &light_desc);
  return r->quad_vertices.id && r->quad_indices.id && r->white.id && r->lights.id &&
         gfx_buffer_write(gfx, r->quad_vertices, 0, corners, sizeof(corners)) &&
         gfx_buffer_write(gfx, r->quad_indices, 0, indices, sizeof(indices)) &&
         gfx_texture_write(gfx, r->white, &(gfx_region){0}, white, sizeof(white));
}

rnd_renderer *rnd_create(const rnd_desc *desc) {
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  rnd_renderer *r = BAS_NEW(a, rnd_renderer);
  r->gfx = desc->gfx;
  r->jobs = desc->jobs;
  r->allocator = a;
  r->diag = desc->diag;
  r->scene_format = gfx_get_caps(r->gfx)->hdr_target ? GFX_RGBA16F : GFX_RGBA8_SRGB;
  // Only RGBA16F holds linear light and can have several samples.
  bool one = desc->single_sample || r->scene_format != GFX_RGBA16F;
  r->samples = one ? 1 : gfx_get_caps(r->gfx)->samples;
  r->light_data = bas_alloc_zero(a, sizeof(r->light_data[0]) * RND_DATA_TEXELS);
  r->list = rnd_list_create(a);
  bas_arena_init(&r->arena, a, 1u << 20);
  bas_map_init(&r->image_map, a);
  bas_map_init(&r->mesh_map, a);
  BAS_PUSH(a, &r->materials, (rnd_material_slot){.live = true});
  fill_material(&r->materials.items[0], &(rnd_material_desc){0});

  if (create_resources(r) && rnd_pipelines_create(r)) return r;
  bas_report(
      r->diag,
      (spfx_diag){.code = "render.create",
                  .hint = "The problems reported before this one say what the graphics device refused."},
      "The renderer couldn't start.");
  rnd_destroy(r);
  return NULL;
}

void rnd_destroy(rnd_renderer *r) {
  if (!r) return;
  rnd_pipelines_destroy(r);
  for (int i = 0; i < RND_SCENE_TARGETS; i++) destroy_scene(r, &r->scenes[i]);
  if (r->quad_vertices.id) gfx_buffer_destroy(r->gfx, r->quad_vertices);
  if (r->quad_indices.id) gfx_buffer_destroy(r->gfx, r->quad_indices);
  if (r->white.id) gfx_texture_destroy(r->gfx, r->white);
  if (r->lights.id) gfx_texture_destroy(r->gfx, r->lights);
  rnd_list_destroy(r->list);
  bas_free(r->allocator, r->light_data, sizeof(r->light_data[0]) * RND_DATA_TEXELS);
  BAS_ARRAY_FREE(r->allocator, &r->materials);
  BAS_ARRAY_FREE(r->allocator, &r->images);
  BAS_ARRAY_FREE(r->allocator, &r->mesh_states);
  bas_map_free(&r->image_map);
  bas_map_free(&r->mesh_map);
  bas_arena_free(&r->arena);
  BAS_DELETE(r->allocator, r);
}

// ---- Frames ----

void rnd_frame_begin(rnd_renderer *r) {
  r->frame++;
  bas_arena_reset(&r->arena);
  r->draws = r->sprites = r->meshes = r->light_count = r->lights_dropped = 0;
  r->cpu_ms = 0;
  // What couldn't be made for want of memory is tried again now and then, not in every frame.
  if (r->frame % RND_SCENE_UNUSED_FRAMES == 0) {
    r->failed_width = r->failed_height = 0;
    r->canvas_rgba.failed = r->canvas_bgra.failed = false;
    for (int i = 0; i < RND_SCENE_TARGETS; i++) r->scenes[i].overlay_failed = false;
  }
  free_unused_scenes(r, RND_SCENE_UNUSED_FRAMES);
}

rnd_list *rnd_view_list(rnd_renderer *r) {
  return r->list;
}

spfx_render_stats rnd_stats(const rnd_renderer *r) {
  gfx_stats gfx = gfx_get_stats(r->gfx);
  return (spfx_render_stats){.draws = r->draws,
                             .sprites = r->sprites,
                             .meshes = r->meshes,
                             .lights = r->light_count,
                             .lights_dropped = r->lights_dropped,
                             .pipelines_created = gfx.pipelines_created,
                             .uploaded_bytes = gfx.uploaded_bytes,
                             .cpu_ms = r->cpu_ms};
}
