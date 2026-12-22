// From a world to a render list. The first half of each kind runs on the owning thread, because asking for
// assets may start a load; the second half only reads, and may be split over workers.
#include "render/gather.h"

#include "render/rnd_internal.h"

#include <limits.h>
#include <spfx/camera.h>
#include <spfx/environment.h>
#include <spfx/light.h>
#include <spfx/mesh.h>
#include <spfx/sprite.h>

#define CHUNK 256
// A spot light keeps its full strength over this share of its cone and fades out over the rest.
#define SPOT_FULL_SHARE 0.8f
// Things this close outside the view, as a share of its size, are kept. Covers rounding here and, at the
// sides, the widening of sharp sprite edges.
#define EDGE_MARGIN  1e-3f
#define DEPTH_MARGIN 1e-5f

typedef struct made_material {
  const ast_material *source;
  const ast_image *image;
  uint32_t source_version, image_version;
  rnd_material material;
} made_material;

typedef struct sprite_job {
  const spfx_sprite *sprite;
  const ast_image *image;
  spfx_entity entity;
} sprite_job;

typedef struct mesh_job {
  const spfx_mesh *mesh;
  const ast_mesh *model;
  spfx_entity entity;
  int first; // Its first slot; it has one per part.
} mesh_job;

struct rnd_gatherer {
  rnd_renderer *renderer;
  plt_jobs *jobs;
  spfx_allocator allocator;
  bas_map by_id; // Asset id to index in `materials`.
  BAS_ARRAY(made_material) materials;
  BAS_ARRAY(sprite_job) sprites;
  BAS_ARRAY(mesh_job) meshes;
  bool loading; // Something this view shows hasn't arrived.
};

typedef struct gather_frame { // What the workers read.
  const rnd_gatherer *gatherer;
  spfx_world *world;
  rnd_matrices matrices;
  spfx_vec3 eye;
  spfx_vec3 right, up;     // Of the camera, for sprites that face it.
  spfx_vec3 upright_right; // For those that only turn.
  float pixels_per_unit;
  rnd_sprite *sprites;
  rnd_mesh *meshes;
} gather_frame;

rnd_gatherer *rnd_gatherer_create(rnd_renderer *renderer, plt_jobs *jobs, spfx_allocator allocator) {
  spfx_allocator a = bas_allocator_or_default(allocator);
  rnd_gatherer *g = BAS_NEW(a, rnd_gatherer);
  g->renderer = renderer;
  g->jobs = jobs;
  g->allocator = a;
  bas_map_init(&g->by_id, a);
  return g;
}

void rnd_gatherer_destroy(rnd_gatherer *g) {
  if (!g) return;
  for (int i = 0; i < g->materials.count; i++)
    if (g->materials.items[i].material.id) rnd_material_destroy(g->renderer, g->materials.items[i].material);
  BAS_ARRAY_FREE(g->allocator, &g->materials);
  BAS_ARRAY_FREE(g->allocator, &g->sprites);
  BAS_ARRAY_FREE(g->allocator, &g->meshes);
  bas_map_free(&g->by_id);
  BAS_DELETE(g->allocator, g);
}

// ---- Cameras ----

spfx_entity rnd_active_camera(spfx_world *world) {
  spfx_entity best = {0};
  int32_t priority = INT32_MIN;
  spfx_camera_row row = {0};
  while (spfx_camera_next(world, &row)) {
    if (best.id && (row.camera->priority < priority ||
                    (row.camera->priority == priority &&
                     spfx_tree_order(world, row.entity) > spfx_tree_order(world, best))))
      continue;
    best = row.entity;
    priority = row.camera->priority;
  }
  return best;
}

bool rnd_camera_read(const spfx_world *world, spfx_entity camera, rnd_camera *out) {
  const spfx_camera *c = spfx_camera_get(world, camera);
  if (!c) return false;
  *out = (rnd_camera){.world_from_camera = spfx_render_matrix(world, camera),
                      .fov_y_degrees = c->fov,
                      .ortho_height = c->height,
                      .near_plane = c->near_plane,
                      .far_plane = c->far_plane,
                      .orthographic = c->projection == SPFX_PROJECTION_ORTHOGRAPHIC};
  return true;
}

// ---- Culling ----

static spfx_vec3 column(const spfx_mat4 *m, int c) {
  return SPFX_VEC3(m->m[c * 4], m->m[c * 4 + 1], m->m[c * 4 + 2]);
}

static spfx_vec4 to_clip(const spfx_mat4 *m, spfx_vec3 v, float w) {
  const float *p = m->m;
  return (spfx_vec4){
      p[0] * v.x + p[4] * v.y + p[8] * v.z + p[12] * w, p[1] * v.x + p[5] * v.y + p[9] * v.z + p[13] * w,
      p[2] * v.x + p[6] * v.y + p[10] * v.z + p[14] * w, p[3] * v.x + p[7] * v.y + p[11] * v.z + p[15] * w};
}

// How far inside each border of the view a clip position lies. Depth 0 is far and 1 near.
static float inside(spfx_vec4 c, int border) {
  switch (border) {
  case 0: return c.w + c.x;
  case 1: return c.w - c.x;
  case 2: return c.w + c.y;
  case 3: return c.w - c.y;
  case 4: return c.z;
  default: return c.w - c.z;
  }
}

// True if a box, given by its centre and half its edges, may show. False too if any of it isn't finite.
static bool may_show(const spfx_mat4 *view_proj, spfx_vec3 centre, const spfx_vec3 *halves, int half_count,
                     bool depth) {
  spfx_vec4 c = to_clip(view_proj, centre, 1), e[3];
  for (int i = 0; i < half_count; i++) e[i] = to_clip(view_proj, halves[i], 0);
  for (int border = 0; border < (depth ? 6 : 4); border++) {
    float reach = 0;
    for (int i = 0; i < half_count; i++) reach += fabsf(inside(e[i], border));
    float margin = (border < 4 ? EDGE_MARGIN : DEPTH_MARGIN) * (fabsf(c.w) + reach);
    if (!(inside(c, border) + reach >= -margin)) return false;
  }
  return true;
}

// ---- Sprites ----

static uint8_t to_byte(float v) {
  return v > 0.0f ? (uint8_t)(spfx_min(v, 1.0f) * 255.0f + 0.5f) : 0; // NaN is 0.
}

static void put_color(uint8_t out[4], spfx_color c) {
  out[0] = to_byte(c.r);
  out[1] = to_byte(c.g);
  out[2] = to_byte(c.b);
  out[3] = to_byte(c.a);
}

static uint32_t to_texel(float v, uint32_t limit) {
  return v > 0.0f ? (uint32_t)(spfx_min(v, (float)limit) + 0.5f) : 0;
}

typedef struct cell {
  uint32_t x, y, w, h;
} cell;

// The part of the picture to show. With a region, `frame` counts cells of its size from there, row by row,
// and starts over after the last whole one.
static cell cell_of(const spfx_sprite *s, const ast_image *image) {
  uint32_t x = BAS_MIN(to_texel(s->region.x, image->width), image->width - 1);
  uint32_t y = BAS_MIN(to_texel(s->region.y, image->height), image->height - 1);
  uint32_t right = image->width - x, down = image->height - y;
  uint32_t w = to_texel(s->region.w, right), h = to_texel(s->region.h, down);
  if (!w) w = right;
  if (!h) h = down;
  uint32_t columns = right / w, rows = down / h;
  uint32_t frame = s->frame % (columns * rows);
  return (cell){x + frame % columns * w, y + frame / columns * h, w, h};
}

// Half the size in the world. One missing side follows from the other, so the picture keeps its shape.
static spfx_vec2 half_size(const spfx_sprite *s, cell c, float pixels_per_unit) {
  spfx_vec2 size = s->size;
  float w = (float)c.w, h = (float)c.h;
  if (size.x == 0.0f && size.y == 0.0f)
    size = s->image.id.value ? SPFX_VEC2(w / pixels_per_unit, h / pixels_per_unit) : SPFX_VEC2(1, 1);
  else if (size.x == 0.0f)
    size.x = size.y * w / h;
  else if (size.y == 0.0f)
    size.y = size.x * h / w;
  return spfx_vec2_scale(size, 0.5f);
}

static void fill_sprite(const gather_frame *f, const sprite_job *job, rnd_sprite *out) {
  const spfx_sprite *s = job->sprite;
  const ast_image *image = job->image;
  spfx_mat4 m = spfx_render_matrix(f->world, job->entity);
  spfx_vec3 x = column(&m, 0), y = column(&m, 1), centre = column(&m, 3);
  bool in_world = s->mode == SPFX_SPRITE_MODE_WORLD;
  if (in_world && s->billboard != SPFX_SPRITE_BILLBOARD_NONE) {
    bool upright = s->billboard == SPFX_SPRITE_BILLBOARD_UPRIGHT;
    x = spfx_vec3_scale(upright ? f->upright_right : f->right, spfx_vec3_length(x));
    y = spfx_vec3_scale(upright ? SPFX_VEC3(0, 1, 0) : f->up, spfx_vec3_length(y));
  }
  cell c = cell_of(s, image);
  spfx_vec2 half = half_size(s, c, f->pixels_per_unit);
  centre =
      spfx_vec3_add(centre, spfx_vec3_add(spfx_vec3_scale(x, s->offset.x), spfx_vec3_scale(y, s->offset.y)));
  spfx_vec3 halves[2] = {spfx_vec3_scale(x, half.x), spfx_vec3_scale(y, half.y)};
  const spfx_mat4 *view_proj = in_world ? &f->matrices.view_proj : &f->matrices.view_proj_2d;
  if (!may_show(view_proj, centre, halves, 2, in_world)) return;

  bool sharp = s->filter == SPFX_SPRITE_FILTER_NEAREST ||
               (s->filter == SPFX_SPRITE_FILTER_AUTO && image->flags & SPFX_TEXTURE_SHARP);
  uint16_t x0 = (uint16_t)(image->x + c.x), x1 = (uint16_t)(x0 + c.w);
  uint16_t y0 = (uint16_t)(image->y + c.y), y1 = (uint16_t)(y0 + c.h);
  *out = (rnd_sprite){
      .gpu = {.position = {centre.x, centre.y, centre.z},
              .axis_x = {halves[0].x, halves[0].y, halves[0].z},
              .axis_y = {halves[1].x, halves[1].y, halves[1].z},
              .rect = {s->flip_x ? x1 : x0, s->flip_y ? y1 : y0, s->flip_x ? x0 : x1, s->flip_y ? y0 : y1},
              .page = (uint16_t)image->page,
              .flags = (uint16_t)((sharp ? RND_SPRITE_SHARP : 0) | (s->unlit ? RND_SPRITE_UNLIT : 0))},
      .texture = image->texture,
      .layer = s->layer,
      .order = s->order,
      .sequence = spfx_tree_order(f->world, job->entity),
      .mode = in_world ? RND_WORLD : RND_LAYER};
  put_color(out->gpu.color, s->color);
}

static void fill_sprites(void *user, int begin, int end, int lane) {
  (void)lane;
  const gather_frame *f = user;
  for (int i = begin; i < end; i++) fill_sprite(f, &f->gatherer->sprites.items[i], &f->sprites[i]);
}

static void run(plt_jobs *jobs, int count, plt_loop_fn fn, gather_frame *f) {
  if (jobs)
    plt_jobs_for(jobs, count, CHUNK, fn, f);
  else if (count)
    fn(f, 0, count, 0);
}

static void gather_sprites(rnd_gatherer *g, rnd_list *list, spfx_assets *assets, gather_frame *f) {
  g->sprites.count = 0;
  spfx_span span;
  // Neighbours mostly share a picture.
  spfx_id last = {0};
  const ast_image *image = ast_get_image(assets, last);
  for (uint32_t page = 0; spfx_page(f->world, SPFX_TYPE_SPRITE, page, &span); page++) {
    const spfx_sprite *sprites = span.data;
    BAS_RESERVE(g->allocator, &g->sprites, g->sprites.count + (int)span.count);
    for (uint32_t i = 0; i < span.count; i++) {
      if (span.skip[i] || sprites[i].hidden) continue;
      if (sprites[i].image.id.value != last.value) {
        last = sprites[i].image.id;
        image = ast_get_image(assets, last);
        g->loading = g->loading || image->state == AST_LOADING;
      }
      g->sprites.items[g->sprites.count++] = (sprite_job){&sprites[i], image, span.entities[i]};
    }
  }
  f->sprites = rnd_list_sprites(list, g->sprites.count);
  if (f->sprites) run(g->jobs, g->sprites.count, fill_sprites, f);
}

// ---- Meshes ----

// The renderer's copy of a cooked material, made on first use and brought up to date when it or its picture
// has changed.
static rnd_material material_for(rnd_gatherer *g, spfx_assets *assets, spfx_id id) {
  if (!id.value || !g->renderer) return (rnd_material){0};
  uint64_t index;
  if (!bas_map_get(&g->by_id, id.value, &index)) {
    index = (uint64_t)g->materials.count;
    BAS_PUSH(g->allocator, &g->materials, (made_material){.source = ast_get_material(assets, id)});
    bas_map_set(&g->by_id, id.value, index);
  }
  made_material *made = &g->materials.items[index];
  const ast_material *source = made->source;
  g->loading =
      g->loading || source->state == AST_LOADING || (made->image && made->image->state == AST_LOADING);
  bool same = made->image && made->source_version == source->version;
  if (same && made->image_version == made->image->version) return made->material;

  made->image = ast_get_image(assets, source->image);
  g->loading = g->loading || made->image->state == AST_LOADING;
  made->source_version = source->version;
  made->image_version = made->image->version;
  rnd_material_desc desc = {.albedo = made->image->texture,
                            .sampler = {.linear = !(made->image->flags & SPFX_TEXTURE_SHARP),
                                        .repeat = made->image->flags & SPFX_TEXTURE_REPEAT},
                            .base_color = source->color,
                            .emissive = source->emissive,
                            .roughness = source->roughness,
                            .metallic = source->metallic,
                            .double_sided = source->flags & SPFX_MATERIAL_DOUBLE_SIDED,
                            .cutout = source->flags & SPFX_MATERIAL_CUTOUT};
  if (made->material.id)
    rnd_material_update(g->renderer, made->material, &desc);
  else
    made->material = rnd_material_create(g->renderer, &desc);
  return made->material;
}

static void fill_mesh(const gather_frame *f, const mesh_job *job) {
  const spfx_mesh *mesh = job->mesh;
  const ast_mesh *model = job->model;
  spfx_mat4 m = spfx_render_matrix(f->world, job->entity);
  spfx_vec3 middle = spfx_vec3_scale(spfx_vec3_add(model->min, model->max), 0.5f);
  spfx_vec3 half = spfx_vec3_scale(spfx_vec3_sub(model->max, model->min), 0.5f);
  spfx_vec3 centre = spfx_mat4_transform_point(&m, middle);
  spfx_vec3 halves[3] = {spfx_vec3_scale(column(&m, 0), half.x), spfx_vec3_scale(column(&m, 1), half.y),
                         spfx_vec3_scale(column(&m, 2), half.z)};
  if (mesh->draw_distance > 0.0f && spfx_vec3_distance(centre, f->eye) > mesh->draw_distance) return;
  if (!may_show(&f->matrices.view_proj, centre, halves, 3, true)) return;

  rnd_gpu_mesh gpu = {0};
  for (int row = 0; row < 3; row++)
    for (int c = 0; c < 4; c++) gpu.model[row * 4 + c] = m.m[c * 4 + row];
  put_color(gpu.color, mesh->color);
  uint32_t sequence = spfx_tree_order(f->world, job->entity);
  for (uint32_t i = 0; i < model->part_count; i++) {
    rnd_mesh *out = &f->meshes[job->first + (int)i];
    out->gpu = gpu;
    out->vertices = model->vertices;
    out->indices = model->indices;
    out->wide_indices = model->wide;
    out->first_index = model->parts[i].first_index;
    out->index_count = model->parts[i].index_count;
    out->sequence = sequence;
  }
}

static void fill_meshes(void *user, int begin, int end, int lane) {
  (void)lane;
  const gather_frame *f = user;
  for (int i = begin; i < end; i++) fill_mesh(f, &f->gatherer->meshes.items[i]);
}

static void gather_meshes(rnd_gatherer *g, rnd_list *list, spfx_assets *assets, gather_frame *f) {
  g->meshes.count = 0;
  int slots = 0;
  spfx_span span;
  for (uint32_t page = 0; spfx_page(f->world, SPFX_TYPE_MESH, page, &span); page++) {
    const spfx_mesh *meshes = span.data;
    BAS_RESERVE(g->allocator, &g->meshes, g->meshes.count + (int)span.count);
    for (uint32_t i = 0; i < span.count; i++) {
      if (span.skip[i] || meshes[i].hidden) continue;
      const ast_mesh *model = ast_get_mesh(assets, meshes[i].mesh.id);
      g->loading = g->loading || (meshes[i].mesh.id.value && model->state == AST_LOADING);
      if (!model->part_count || slots > INT_MAX - (int)model->part_count) continue;
      g->meshes.items[g->meshes.count++] = (mesh_job){&meshes[i], model, span.entities[i], slots};
      slots += (int)model->part_count;
    }
  }
  f->meshes = rnd_list_meshes(list, slots);
  if (!f->meshes) return;
  for (int i = 0; i < g->meshes.count; i++) {
    const mesh_job *job = &g->meshes.items[i];
    for (uint32_t part = 0; part < job->model->part_count; part++) {
      spfx_id own = part < 8 ? job->mesh->materials[part].id : (spfx_id){0};
      f->meshes[job->first + (int)part].material =
          material_for(g, assets, own.value ? own : job->model->parts[part].material);
    }
  }
  run(g->jobs, g->meshes.count, fill_meshes, f);
}

// ---- Lights and the rest ----

static void gather_lights(rnd_list *list, const spfx_world *world) {
  spfx_light_row row = {0};
  while (spfx_light_next(world, &row)) {
    const spfx_light *l = row.light;
    if (l->hidden) continue;
    rnd_light *out = rnd_list_lights(list, 1);
    if (!out) return;
    spfx_mat4 m = spfx_render_matrix(world, row.entity);
    float half_cone = l->angle * 0.5f * SPFX_DEG_TO_RAD;
    *out = (rnd_light){.kind = l->kind == SPFX_LIGHT_KIND_SUN    ? RND_LIGHT_SUN
                               : l->kind == SPFX_LIGHT_KIND_SPOT ? RND_LIGHT_SPOT
                                                                 : RND_LIGHT_POINT,
                       .position = column(&m, 3),
                       .range = l->range,
                       .color = spfx_vec3_scale(rnd_linear(l->color), l->energy),
                       .direction = spfx_vec3_normalize(spfx_vec3_scale(column(&m, 2), -1)),
                       .cos_inner = cosf(half_cone * SPOT_FULL_SHARE),
                       .cos_outer = cosf(half_cone)};
  }
}

// The sideways axis of sprites that turn towards the camera but stay upright.
static spfx_vec3 upright_axis(spfx_vec3 right, spfx_vec3 back) {
  spfx_vec3 side = spfx_vec3_cross(SPFX_VEC3(0, 1, 0), back);
  if (spfx_vec3_length(side) < 1e-3f) side = SPFX_VEC3(right.x, 0, right.z); // Looking straight down or up.
  return spfx_vec3_length(side) < 1e-3f ? SPFX_VEC3(1, 0, 0) : spfx_vec3_normalize(side);
}

bool rnd_gather(rnd_gatherer *g, rnd_list *list, const rnd_view *view) {
  rnd_camera camera;
  if (!rnd_camera_read(view->world, view->camera, &camera)) {
    rnd_list_reset(list, NULL, NULL);
    return true;
  }
  rnd_environment environment = {.clear = spfx_camera_get(view->world, view->camera)->background,
                                 .grid = view->grid};
  spfx_environment_row row = {0};
  if (spfx_environment_next(view->world, &row)) {
    environment.ambient = row.environment->ambient;
    environment.ambient_2d = row.environment->ambient_2d;
  }
  rnd_list_reset(list, &camera, &environment);

  gather_frame f = {.gatherer = g,
                    .world = view->world,
                    .eye = column(&camera.world_from_camera, 3),
                    .pixels_per_unit = view->pixels_per_unit > 0.0f ? view->pixels_per_unit : 100.0f};
  rnd_camera_build(&camera, view->width, view->height, &f.matrices);
  const float *v = f.matrices.view.m;
  f.right = SPFX_VEC3(v[0], v[4], v[8]);
  f.up = SPFX_VEC3(v[1], v[5], v[9]);
  f.upright_right = upright_axis(f.right, SPFX_VEC3(v[2], v[6], v[10]));

  // Puts the tree in order now, so that the workers only read it.
  spfx_tree_order(view->world, view->camera);
  g->loading = false;
  gather_sprites(g, list, view->assets, &f);
  gather_meshes(g, list, view->assets, &f);
  gather_lights(list, view->world);
  return !g->loading;
}
