// Draws one view: sort and batch, choose lights, then the scene pass (3D) and the canvas pass (2D).
//
// The canvas stores and blends sRGB values, the scene linear light. The scene is drawn first into its own
// target and laid between the layers below 0 and the others.
#include "render/rnd_internal.h"

#include <SDL3/SDL_timer.h>

#define COPY_CHUNK 4096

// Items of one kind, sorted and batched.
typedef struct item_run {
  const rnd_sort_item *items;
  rnd_batch *batches;
  int count, batch_count;
  gfx_slice instances;
} item_run;

typedef struct view {
  rnd_renderer *r;
  gfx_device *gfx;
  const rnd_list *list;
  const rnd_canvas *canvas;
  gfx_texture target;
  bool clear;
  int32_t x, y; // The whole view, which may hang off the target.
  uint32_t width, height;
  int32_t clip_x, clip_y; // The part of it on the target.
  uint32_t clip_width, clip_height;
  rnd_matrices matrices;
  rnd_gpu_frame frame;
  item_run behind, front, world, meshes; // Layers below 0, the other layers, world sprites.
  gfx_slice fill;                        // The background, if the target isn't cleared.
  bool lit_layers;
  double scale; // Pixels per point.
  bool has_grid;
  rnd_gpu_grid grid;
} view;

static bool all_finite(const void *floats, size_t bytes) {
  const float *values = floats;
  float sum = 0;
  for (size_t i = 0; i < bytes / sizeof(float); i++) sum += values[i] * 0.0f; // Infinity and NaN give NaN.
  return sum == 0.0f;
}

// ---- Sorting and batching ----

// The number of an image within this view.
static uint32_t image_number(rnd_renderer *r, gfx_texture image) {
  uint64_t number;
  if (!image.id) return 0;
  if (bas_map_get(&r->image_map, image.id, &number)) return (uint32_t)number;
  number = (uint64_t)r->images.count;
  BAS_PUSH(r->allocator, &r->images, image);
  bas_map_set(&r->image_map, image.id, number);
  return (uint32_t)number;
}

// Near things first, in 20 bits: exact enough for early depth rejection, and few passes for the sort.
static uint32_t depth_key(const view *v, float x, float y, float z) {
  const float *d = v->frame.view_depth;
  float depth = d[0] * x + d[1] * y + d[2] * z + d[3];
  uint32_t bits;
  if (!(depth > 0.0f)) return 0;
  memcpy(&bits, &depth, sizeof(bits));
  return bits >> 12;
}

static item_run make_run(view *v, const rnd_sort_item *items, const uint32_t *states, int count) {
  item_run run = {.items = items, .count = count};
  if (!count) return run;
  run.batches = bas_arena_alloc(&v->r->arena, bas_mul_size(sizeof(rnd_batch), (size_t)count));
  run.batch_count = rnd_batch_build(items, states, count, run.batches);
  return run;
}

static void sort_sprites(view *v) {
  rnd_renderer *r = v->r;
  int total = v->list->sprites.count;
  bas_map_clear(&r->image_map);
  r->images.count = 0;
  BAS_PUSH(r->allocator, &r->images, r->white);
  if (!total) return;

  size_t bytes = bas_mul_size(sizeof(rnd_sort_item), (size_t)total);
  rnd_sort_item *layers = bas_arena_alloc(&r->arena, bytes);
  rnd_sort_item *world = bas_arena_alloc(&r->arena, bytes);
  rnd_sort_item *scratch = bas_arena_alloc(&r->arena, bytes);
  uint32_t *images = bas_arena_alloc(&r->arena, bas_mul_size(sizeof(uint32_t), (size_t)total));
  int layer_count = 0, world_count = 0, behind = 0;
  gfx_texture last = {0};
  uint32_t number = 0;
  for (int i = 0; i < total; i++) {
    const rnd_sprite *s = &v->list->sprites.items[i];
    if (s->mode != RND_LAYER && s->mode != RND_WORLD) continue;
    if (!all_finite(&s->gpu, offsetof(rnd_gpu_sprite, rect))) continue; // Position and axes.
    if (s->texture.id != last.id) {
      last = s->texture;
      number = image_number(r, last);
    }
    images[i] = number;
    if (s->mode == RND_LAYER) {
      layers[layer_count++] = (rnd_sort_item){rnd_layer_key(s->layer, s->order), s->sequence, (uint32_t)i};
      behind += s->layer < 0;
      v->lit_layers |= !(s->gpu.flags & RND_SPRITE_UNLIT);
    } else {
      const float *p = s->gpu.position;
      uint64_t key = (uint64_t)number << 32 | depth_key(v, p[0], p[1], p[2]);
      world[world_count++] = (rnd_sort_item){key, s->sequence, (uint32_t)i};
    }
  }
  rnd_sort(layers, scratch, layer_count);
  rnd_sort(world, scratch, world_count);
  // Two runs, because the scene is laid between them.
  v->behind = make_run(v, layers, images, behind);
  v->front = make_run(v, layers + behind, images, layer_count - behind);
  v->world = make_run(v, world, images, world_count);
  r->sprites += (uint32_t)(layer_count + world_count);
}

static uint32_t mesh_state_number(rnd_renderer *r, const rnd_mesh_state *state) {
  uint64_t number, key = bas_hash(state, sizeof(*state), 0);
  for (;; key++) { // Two states with one hash take neighbouring keys.
    if (!key) continue;
    if (!bas_map_get(&r->mesh_map, key, &number)) break;
    if (memcmp(&r->mesh_states.items[number], state, sizeof(*state)) == 0) return (uint32_t)number;
  }
  number = (uint64_t)r->mesh_states.count;
  BAS_PUSH(r->allocator, &r->mesh_states, *state);
  bas_map_set(&r->mesh_map, key, number);
  return (uint32_t)number;
}

// True if the transform turns the object inside out, which reverses its winding.
static bool is_mirrored(const float m[12]) {
  spfx_vec3 x = {m[0], m[1], m[2]}, y = {m[4], m[5], m[6]}, z = {m[8], m[9], m[10]};
  return spfx_vec3_dot(x, spfx_vec3_cross(y, z)) < 0.0f;
}

static void sort_meshes(view *v) {
  rnd_renderer *r = v->r;
  int total = v->list->meshes.count, count = 0;
  bas_map_clear(&r->mesh_map);
  r->mesh_states.count = 0;
  if (!total) return;

  size_t bytes = bas_mul_size(sizeof(rnd_sort_item), (size_t)total);
  rnd_sort_item *items = bas_arena_alloc(&r->arena, bytes);
  rnd_sort_item *scratch = bas_arena_alloc(&r->arena, bytes);
  uint32_t *states = bas_arena_alloc(&r->arena, bas_mul_size(sizeof(uint32_t), (size_t)total));
  for (int i = 0; i < total; i++) {
    const rnd_mesh *m = &v->list->meshes.items[i];
    const float *model = m->gpu.model;
    if (!m->index_count || !m->vertices.buffer.id || !m->indices.buffer.id) continue;
    if (!all_finite(model, sizeof(m->gpu.model))) continue;
    uint32_t material = rnd_material_slot_of(r, m->material);
    rnd_mesh_pipeline pipeline = is_mirrored(model) ? RND_MESH_MIRRORED : RND_MESH_PLAIN;
    if (r->materials.items[material].double_sided) pipeline = RND_MESH_DOUBLE_SIDED;
    if (r->materials.items[material].cutout) pipeline += RND_MESH_CUTOUT;
    rnd_mesh_state state = {.vertex_buffer = m->vertices.buffer.id,
                            .index_buffer = m->indices.buffer.id,
                            .vertex_offset = m->vertices.offset,
                            .index_offset = m->indices.offset,
                            .first_index = m->first_index,
                            .index_count = m->index_count,
                            .material = material,
                            .pipeline = (uint16_t)pipeline,
                            .wide = m->wide_indices};
    uint32_t number = mesh_state_number(r, &state);
    // Cutting the state's number to 21 bits can only cost batches: they are built from `states`.
    uint64_t key = (uint64_t)pipeline << 61 | (uint64_t)material << 41 |
                   (uint64_t)(number & 0x1FFFFFu) << 20 | depth_key(v, model[3], model[7], model[11]);
    states[i] = number;
    items[count++] = (rnd_sort_item){key, m->sequence, (uint32_t)i};
  }
  rnd_sort(items, scratch, count);
  v->meshes = make_run(v, items, states, count);
  r->meshes += (uint32_t)count;
}
_Static_assert(RND_MATERIAL_INDEX_BITS == 20 && RND_MESH_PIPELINES <= 8,
               "the mesh sort key has 20 bits for the material and 3 for the pipeline");

// ---- Instances ----

typedef struct copy_job {
  const rnd_list *list;
  const rnd_sort_item *items;
  void *out;
} copy_job;

static void copy_sprites(void *user, int begin, int end, int lane) {
  const copy_job *job = user;
  rnd_gpu_sprite *out = job->out;
  (void)lane;
  for (int i = begin; i < end; i++) out[i] = job->list->sprites.items[job->items[i].item].gpu;
}

static void copy_meshes(void *user, int begin, int end, int lane) {
  const copy_job *job = user;
  rnd_gpu_mesh *out = job->out;
  (void)lane;
  for (int i = begin; i < end; i++) out[i] = job->list->meshes.items[job->items[i].item].gpu;
}

// Writes a run's instances into the frame's stream, in drawing order. Without room the run isn't drawn; gfx
// has then said why.
static void stream_run(view *v, item_run *run, uint32_t stride, plt_loop_fn copy) {
  if (!run->count) return;
  uint64_t bytes = (uint64_t)run->count * stride;
  copy_job job = {v->list, run->items, NULL};
  if (bytes <= UINT32_MAX) job.out = gfx_stream(v->gfx, false, (uint32_t)bytes, &run->instances);
  if (!job.out)
    run->batch_count = 0;
  else if (v->r->jobs)
    plt_jobs_for(v->r->jobs, run->count, COPY_CHUNK, copy, &job);
  else
    copy(&job, 0, run->count, 0);
}

static float unit(float value) {
  return value > 0.0f ? spfx_min(value, 1.0f) : 0.0f; // NaN gives 0.
}

static uint8_t to_byte(float value) {
  return (uint8_t)(unit(value) * 255.0f + 0.5f);
}

// A sprite that covers the whole view when drawn without a camera.
static void stream_fill(view *v) {
  rnd_gpu_sprite *out = gfx_stream(v->gfx, false, sizeof(*out), &v->fill);
  spfx_color c = v->list->environment.clear;
  if (out)
    *out = (rnd_gpu_sprite){.position = {0, 0, 0.5f},
                            .axis_x = {1, 0, 0},
                            .axis_y = {0, 1, 0},
                            .color = {to_byte(c.r), to_byte(c.g), to_byte(c.b), to_byte(c.a)},
                            .flags = RND_SPRITE_UNLIT};
}

// ---- Lights ----

// True if a sphere touches the inside of a view volume. The planes are sums of the matrix's rows; the 2D
// matrix has no z in any of them, so there the sphere is a circle.
static bool touches(const spfx_mat4 *view_proj, const float center[3], float radius) {
  static const struct {
    int row;
    float sign, w;
  } planes[6] = {{0, 1, 1}, {0, -1, 1}, {1, 1, 1}, {1, -1, 1}, {2, 1, 0}, {2, -1, 1}};
  const float *m = view_proj->m;
  for (int i = 0; i < 6; i++) {
    float p[4];
    for (int column = 0; column < 4; column++)
      p[column] = planes[i].w * m[column * 4 + 3] + planes[i].sign * m[column * 4 + planes[i].row];
    float distance = p[0] * center[0] + p[1] * center[1] + p[2] * center[2] + p[3];
    if (distance < -radius * sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2])) return false;
  }
  return true;
}

// How far the camera is from a light's reach, in the parts of the view it lights. Infinity if it lights none.
static float light_distance(const view *v, const rnd_gpu_light *light, bool in_scene) {
  const float *eye = v->frame.camera_position;
  float x = light->position[0] - eye[0], y = light->position[1] - eye[1], z = light->position[2] - eye[2];
  float best = INFINITY;
  if (in_scene && touches(&v->matrices.view_proj, light->position, light->range))
    best = sqrtf(x * x + y * y + z * z) - light->range;
  if (v->lit_layers && touches(&v->matrices.view_proj_2d, light->position, light->range))
    best = spfx_min(best, sqrtf(x * x + y * y) - light->range);
  return best;
}

// False for a light that makes no sense.
static bool convert_light(const rnd_light *in, rnd_gpu_light *out) {
  spfx_vec3 d = spfx_vec3_normalize(in->direction);
  *out = (rnd_gpu_light){.position = {in->position.x, in->position.y, in->position.z},
                         .range = in->range == 0.0f ? 10.0f : in->range,
                         .color = {in->color.x, in->color.y, in->color.z},
                         .kind = (float)in->kind,
                         .direction = {d.x, d.y, d.z},
                         .cos_outer = in->cos_outer,
                         .cos_inner = in->cos_inner};
  bool aimed = in->kind == RND_LIGHT_POINT || spfx_vec3_length(d) > 0.5f;
  return all_finite(out, sizeof(*out)) && out->range > 0.0f && aimed;
}

// Bits that sort like the number.
static uint32_t float_key(float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  return bits & 0x80000000u ? ~bits : bits | 0x80000000u;
}

// Fills `out` with the point and spot lights that reach this view: the nearest ones, if there are too many.
static uint32_t choose_lights(view *v, bool in_scene, rnd_gpu_light *out, uint32_t *dropped) {
  int total = v->list->lights.count, count = 0;
  size_t bytes = bas_mul_size(sizeof(rnd_sort_item), (size_t)total);
  rnd_sort_item *items = bas_arena_alloc(&v->r->arena, bytes);
  rnd_sort_item *scratch = bas_arena_alloc(&v->r->arena, bytes);
  rnd_gpu_light light;
  for (int i = 0; i < total; i++) {
    const rnd_light *in = &v->list->lights.items[i];
    if ((in->kind != RND_LIGHT_POINT && in->kind != RND_LIGHT_SPOT) || !convert_light(in, &light)) continue;
    float distance = light_distance(v, &light, in_scene);
    if (distance < INFINITY) items[count++] = (rnd_sort_item){float_key(distance), (uint32_t)i, (uint32_t)i};
  }
  if (count > (int)RND_MAX_LIGHTS) {
    rnd_sort(items, scratch, count);
    *dropped += (uint32_t)count - RND_MAX_LIGHTS;
    count = RND_MAX_LIGHTS;
  }
  for (int i = 0; i < count; i++) convert_light(&v->list->lights.items[items[i].item], &out[i]);
  return (uint32_t)count;
}

static void add_suns(view *v, uint32_t *dropped) {
  uint32_t suns = 0;
  rnd_gpu_light sun;
  for (int i = 0; i < v->list->lights.count; i++) {
    const rnd_light *in = &v->list->lights.items[i];
    if (in->kind != RND_LIGHT_SUN || !convert_light(in, &sun)) continue;
    if (suns == RND_MAX_SUNS) {
      ++*dropped;
      continue;
    }
    memcpy(v->frame.sun_direction[suns], sun.direction, sizeof(sun.direction));
    memcpy(v->frame.sun_color[suns++], sun.color, sizeof(sun.color));
  }
  v->frame.ambient_2d[3] = (float)suns;
  v->r->light_count += suns;
}

// Assigns the lights to clusters, for the scene and for the layers. Returns how many lights lost a place.
static uint32_t build_clusters(view *v, bool in_scene, const rnd_gpu_light *lights, uint32_t count,
                               uint32_t *used) {
  float (*data)[4] = v->r->light_data;
  float *indices = data[RND_DATA_INDICES];
  uint32_t capacity = (RND_DATA_TEXELS - RND_DATA_INDICES) * 4, scene_lost = 0, layers_lost = 0;
  rnd_cluster_grid grid;
  *used = 0;
  if (in_scene) {
    rnd_cluster_grid_make(&v->list->camera, v->width, v->height, false, &grid);
    rnd_cluster_slices(&grid, &v->frame.slice[0], &v->frame.slice[1]);
    v->frame.slice[2] = (float)grid.slices;
    *used =
        rnd_cluster_build(&grid, lights, count, &data[RND_DATA_CELLS_3D], indices, capacity, 0, &scene_lost);
  }
  if (v->lit_layers) {
    rnd_cluster_grid_make(&v->list->camera, v->width, v->height, true, &grid);
    *used += rnd_cluster_build(&grid, lights, count, &data[RND_DATA_CELLS_2D], indices + *used,
                               capacity - *used, *used, &layers_lost);
  }
  return BAS_MAX(scene_lost, layers_lost); // The same light may be missing from both.
}

// Chooses the view's lights and writes them to the light texture.
static void prepare_lights(view *v, bool in_scene) {
  rnd_renderer *r = v->r;
  if (!v->list->lights.count || (!in_scene && !v->lit_layers)) return;
  uint32_t dropped = 0, used;
  if (in_scene) add_suns(v, &dropped);
  rnd_gpu_light *lights = (rnd_gpu_light *)(void *)r->light_data[RND_DATA_LIGHTS];
  uint32_t count = choose_lights(v, in_scene, lights, &dropped);
  if (count) {
    dropped += build_clusters(v, in_scene, lights, count, &used);
    uint32_t texels = RND_DATA_INDICES + (used + 3) / 4;
    gfx_region region = {
        .width = RND_DATA_WIDTH, .height = (texels + RND_DATA_WIDTH - 1) / RND_DATA_WIDTH, .discard = true};
    size_t bytes = (size_t)region.width * region.height * sizeof(r->light_data[0]);
    // Without the texture the view keeps its ambient light.
    if (gfx_texture_write(v->gfx, r->lights, &region, r->light_data, bytes)) v->frame.slice[3] = (float)count;
    r->light_count += count;
  }

  r->lights_dropped += dropped;
  if (dropped && !r->reported_lights) {
    bas_report(
        r->diag,
        (spfx_diag){.severity = SPFX_WARNING,
                    .code = "render.too-many-lights",
                    .hint = "Use fewer lights, or give them a shorter range so that fewer overlap."},
        "%u lights are missing in at least part of a view. A view shows up to %u point and spot lights, "
        "%u in one place, and %u suns.",
        dropped, RND_MAX_LIGHTS, RND_MAX_LIGHTS_PER_CLUSTER, RND_MAX_SUNS);
    r->reported_lights = true;
  }
}

// ---- Passes ----

// Shows only the visible part of the view. A viewport that hangs off the target would do the same, but SDL's
// debug mode refuses those.
static void crop(const view *v, spfx_mat4 *view_proj) {
  if (v->clip_width == v->width && v->clip_height == v->height) return;
  float w = (float)v->clip_width, h = (float)v->clip_height;
  float scale_x = (float)v->width / w, scale_y = (float)v->height / h;
  float move_x = scale_x - 1.0f - 2.0f * ((float)v->clip_x - (float)v->x) / w;
  float move_y = 1.0f - scale_y + 2.0f * ((float)v->clip_y - (float)v->y) / h;
  for (int column = 0; column < 4; column++) {
    float *c = &view_proj->m[column * 4];
    c[0] = c[0] * scale_x + c[3] * move_x;
    c[1] = c[1] * scale_y + c[3] * move_y;
  }
}

// Draws into the visible part of the view, which starts at (x, y) in the current target.
static void set_pass(view *v, const spfx_mat4 *view_proj, int32_t x, int32_t y, bool canvas) {
  float on = canvas ? 1.0f : 0.0f; // Flat lighting and sRGB output belong together.
  // The light cells divide the whole view, so that is what the shader hears about.
  rnd_gpu_pass pass = {.viewport = {(float)x + (float)v->x - (float)v->clip_x,
                                    (float)y + (float)v->y - (float)v->clip_y, (float)v->width,
                                    (float)v->height},
                       .mode = {on, on, !canvas && v->r->samples > 1 ? 1.0f : 0.0f, 0}};
  spfx_mat4 cropped = *view_proj;
  crop(v, &cropped);
  memcpy(pass.view_proj, cropped.m, sizeof(pass.view_proj));
  gfx_viewport(v->gfx, x, y, v->clip_width, v->clip_height);
  gfx_set_uniforms(v->gfx, SPFX_SLOT_PASS, &pass, sizeof(pass));
}

static void bind_quad(view *v, gfx_pipeline pipeline) {
  gfx_set_pipeline(v->gfx, pipeline);
  gfx_set_vertices(v->gfx, 0, (gfx_slice){v->r->quad_vertices, 0});
  gfx_set_indices(v->gfx, (gfx_slice){v->r->quad_indices, 0}, false);
}

static void bind_image(view *v, gfx_texture image, gfx_sampler sampler) {
  gfx_set_texture(v->gfx, GFX_FRAGMENT, SPFX_TEX_ALBEDO, image.id ? image : v->r->white, sampler);
}

static void bind_lights(view *v) {
  gfx_set_texture(v->gfx, GFX_FRAGMENT, SPFX_TEX_LIGHTS, v->r->lights, (gfx_sampler){0});
}

static void draw(view *v, uint32_t first_index, uint32_t index_count, uint32_t instances) {
  gfx_draw(v->gfx, first_index, index_count, instances);
  v->r->draws++;
}

static void bind_instances(view *v, const item_run *run, const rnd_batch *batch, uint32_t stride) {
  gfx_slice at = run->instances;
  at.offset += batch->first * stride;
  gfx_set_vertices(v->gfx, 1, at);
}

static void draw_sprites(view *v, const item_run *run, gfx_pipeline pipeline) {
  if (!run->batch_count) return;
  const rnd_gpu_material *plain = &v->r->materials.items[0].gpu;
  gfx_set_uniforms(v->gfx, SPFX_SLOT_MATERIAL, plain, sizeof(*plain));
  bind_quad(v, pipeline);
  bind_lights(v);
  for (int i = 0; i < run->batch_count; i++) {
    const rnd_batch *batch = &run->batches[i];
    bind_image(v, v->r->images.items[batch->state], (gfx_sampler){.linear = true});
    bind_instances(v, run, batch, sizeof(rnd_gpu_sprite));
    draw(v, 0, 6, batch->count);
  }
}

static void draw_meshes(view *v) {
  const item_run *run = &v->meshes;
  uint32_t bound = UINT32_MAX;
  bind_lights(v);
  for (int i = 0; i < run->batch_count; i++) {
    const rnd_batch *batch = &run->batches[i];
    const rnd_mesh_state *state = &v->r->mesh_states.items[batch->state];
    if (state->material != bound) {
      const rnd_material_slot *material = &v->r->materials.items[state->material];
      gfx_set_uniforms(v->gfx, SPFX_SLOT_MATERIAL, &material->gpu, sizeof(material->gpu));
      bind_image(v, material->albedo, material->sampler);
      bound = state->material;
    }
    gfx_set_pipeline(v->gfx, v->r->scene_mesh[state->pipeline]);
    gfx_set_vertices(v->gfx, 0, (gfx_slice){{state->vertex_buffer}, state->vertex_offset});
    gfx_set_indices(v->gfx, (gfx_slice){{state->index_buffer}, state->index_offset}, state->wide);
    bind_instances(v, run, batch, sizeof(rnd_gpu_mesh));
    draw(v, state->first_index, state->index_count, batch->count);
  }
}

// Begins a pass whose picture ends up in `into`, transparent where nothing is drawn (shaders/spfx.slang).
static void begin_scene(view *v, const rnd_scene_target *scene, gfx_texture into, gfx_pass_desc *pass) {
  pass->clear_color[3] = 1;
  pass->color = into;
  if (scene->samples.id) {
    pass->color = scene->samples;
    pass->resolve = into;
  }
  gfx_pass_begin(v->gfx, pass);
}

// The 3D world in linear light, as large as the visible part of the view.
static void draw_scene(view *v, const rnd_scene_target *scene, bool keep_depth) {
  gfx_pass_desc pass = {.depth = scene->depth, .keep_depth = keep_depth, .name = "scene"};
  begin_scene(v, scene, scene->color, &pass);
  gfx_set_uniforms(v->gfx, SPFX_SLOT_FRAME, &v->frame, sizeof(v->frame));
  set_pass(v, &v->matrices.view_proj, 0, 0, false);
  draw_meshes(v);
  draw_sprites(v, &v->world, v->r->scene_sprite);
  gfx_pass_end(v->gfx);
}

// For what covers the visible part of the view and needs no camera.
static void set_cover_pass(view *v, int32_t x, int32_t y, bool canvas) {
  float on = canvas ? 1.0f : 0.0f;
  rnd_gpu_pass pass = {.viewport = {(float)x, (float)y, (float)v->clip_width, (float)v->clip_height},
                       .mode = {on, on, 0, 0}};
  spfx_mat4 identity = spfx_mat4_identity();
  memcpy(pass.view_proj, identity.m, sizeof(pass.view_proj));
  gfx_set_uniforms(v->gfx, SPFX_SLOT_PASS, &pass, sizeof(pass));
}

static void draw_grid(view *v, gfx_pipeline pipeline) {
  gfx_set_uniforms(v->gfx, SPFX_SLOT_PARAMS, &v->grid, sizeof(v->grid));
  bind_quad(v, pipeline);
  draw(v, 0, 6, 1);
}

// The ground's grid where the scene doesn't hide it. It has a target of its own, because lines blended into
// the scene's linear light would look stronger over things than over the background.
static void draw_overlay(view *v, gfx_texture overlay, const rnd_scene_target *scene) {
  gfx_pass_desc pass = {.depth = scene->depth, .depth_load = GFX_LOAD_KEEP, .name = "grid"};
  begin_scene(v, scene, overlay, &pass);
  set_cover_pass(v, 0, 0, false);
  draw_grid(v, v->r->scene_grid);
  gfx_pass_end(v->gfx);
}

// Lays a target as large as the visible part over the canvas.
static void lay_over(view *v, gfx_texture image) {
  bind_quad(v, v->canvas->composite);
  gfx_set_texture(v->gfx, GFX_FRAGMENT, 0, image, (gfx_sampler){0});
  draw(v, 0, 6, 1);
}

static void set_layer_pass(view *v) {
  set_pass(v, &v->matrices.view_proj_2d, v->clip_x, v->clip_y, true);
}

static void begin_canvas(view *v) {
  spfx_color c = v->list->environment.clear;
  float a = unit(c.a);
  gfx_pass_begin(v->gfx, &(gfx_pass_desc){.color = v->target,
                                          .color_load = v->clear ? GFX_LOAD_CLEAR : GFX_LOAD_KEEP,
                                          .clear_color = {unit(c.r) * a, unit(c.g) * a, unit(c.b) * a, a},
                                          .name = "canvas"});
}

static void draw_canvas(view *v, const rnd_scene_target *scene, gfx_texture overlay) {
  bool flat = v->list->camera.orthographic;
  begin_canvas(v);
  gfx_viewport(v->gfx, v->clip_x, v->clip_y, v->clip_width, v->clip_height);
  gfx_scissor(v->gfx, v->clip_x, v->clip_y, v->clip_width, v->clip_height);
  gfx_set_uniforms(v->gfx, SPFX_SLOT_FRAME, &v->frame, sizeof(v->frame));
  set_cover_pass(v, v->clip_x, v->clip_y, true);
  if (v->fill.buffer.id) {
    bind_quad(v, v->canvas->sprite);
    bind_image(v, v->r->white, (gfx_sampler){.linear = true});
    gfx_set_vertices(v->gfx, 1, v->fill);
    draw(v, 0, 6, 1);
  }
  if (v->has_grid && flat) draw_grid(v, v->canvas->grid);
  set_layer_pass(v);
  draw_sprites(v, &v->behind, v->canvas->sprite);
  if (scene || (v->has_grid && !flat)) {
    set_cover_pass(v, v->clip_x, v->clip_y, true);
    if (scene) lay_over(v, scene->color);
    if (overlay.id) lay_over(v, overlay);
    if (v->has_grid && !flat && !scene) draw_grid(v, v->canvas->grid);
    set_layer_pass(v);
  }
  draw_sprites(v, &v->front, v->canvas->sprite);
  gfx_pass_end(v->gfx);
}

// ---- The view ----

// Works out where the view lies on its target. False if there is nothing to draw into.
static bool place(view *v, const rnd_target *target, const gfx_texture_desc *info) {
  bool whole = !target->width || !target->height;
  v->x = whole ? 0 : target->x;
  v->y = whole ? 0 : target->y;
  v->width = whole ? info->width : target->width;
  v->height = whole ? info->height : target->height;
  int64_t left = BAS_MAX(v->x, 0), top = BAS_MAX(v->y, 0);
  int64_t right = BAS_MIN((int64_t)v->x + v->width, (int64_t)info->width);
  int64_t bottom = BAS_MIN((int64_t)v->y + v->height, (int64_t)info->height);
  if (right <= left || bottom <= top) return false;
  v->clip_x = (int32_t)left;
  v->clip_y = (int32_t)top;
  v->clip_width = (uint32_t)(right - left);
  v->clip_height = (uint32_t)(bottom - top);
  return true;
}

static void prepare_frame(view *v) {
  const rnd_environment *e = &v->list->environment;
  rnd_camera_build(&v->list->camera, v->width, v->height, &v->matrices);
  const float *m = v->matrices.view.m;
  spfx_vec3 ambient = rnd_linear(e->ambient), ambient_2d = rnd_linear(e->ambient_2d);
  v->frame = (rnd_gpu_frame){
      .ambient = {ambient.x, ambient.y, ambient.z, 0},
      .ambient_2d = {ambient_2d.x, ambient_2d.y, ambient_2d.z, 0},
      // The view matrix is rigid, so the inverse of its rotation is the transpose.
      .camera_position = {-(m[0] * m[12] + m[1] * m[13] + m[2] * m[14]),
                          -(m[4] * m[12] + m[5] * m[13] + m[6] * m[14]),
                          -(m[8] * m[12] + m[9] * m[13] + m[10] * m[14]),
                          v->list->camera.orthographic ? 1.0f : 0.0f},
      .view_depth = {-m[2], -m[6], -m[10], -m[14]},
      .slice = {0, 0, 1, 0},
  };
}

static void prepare_grid(view *v) {
  rnd_grid_view seen = {.matrices = &v->matrices,
                        .width = v->width,
                        .height = v->height,
                        .skip_x = (double)v->clip_x - v->x,
                        .skip_y = (double)v->clip_y - v->y,
                        .visible_width = v->clip_width,
                        .visible_height = v->clip_height,
                        .scale = v->scale};
  spfx_color c = v->list->environment.grid;
  c = (spfx_color){unit(c.r), unit(c.g), unit(c.b), unit(c.a)};
  v->has_grid = rnd_grid_make(&seen, c, v->list->camera.orthographic, &v->grid);
}

static void draw_view(view *v) {
  prepare_frame(v);
  prepare_grid(v);
  sort_sprites(v);
  sort_meshes(v);
  rnd_scene_target *scene = NULL;
  gfx_texture overlay = {0};
  if (v->world.count || v->meshes.count) scene = rnd_scene_acquire(v->r, v->clip_width, v->clip_height);
  if (scene && v->has_grid && !v->list->camera.orthographic) overlay = rnd_scene_overlay(v->r, scene);
  prepare_lights(v, scene != NULL);

  stream_run(v, &v->behind, sizeof(rnd_gpu_sprite), copy_sprites);
  stream_run(v, &v->front, sizeof(rnd_gpu_sprite), copy_sprites);
  if (scene) {
    stream_run(v, &v->world, sizeof(rnd_gpu_sprite), copy_sprites);
    stream_run(v, &v->meshes, sizeof(rnd_gpu_mesh), copy_meshes);
  }
  if (!v->clear) stream_fill(v);
  if (scene) draw_scene(v, scene, overlay.id != 0);
  if (overlay.id) draw_overlay(v, overlay, scene);
  draw_canvas(v, scene, overlay);
}

void rnd_draw(rnd_renderer *r, rnd_list *list, const rnd_target *target) {
  gfx_texture_desc info;
  if (gfx_lost(r->gfx) || !gfx_texture_info(r->gfx, target->texture, &info)) return;
  uint64_t start = SDL_GetTicksNS();
  view v = {.r = r,
            .gfx = r->gfx,
            .list = list,
            .target = target->texture,
            .clear = target->clear,
            .scale = target->scale > 0.0f && isfinite(target->scale) ? (double)target->scale : 1.0};
  v.canvas = rnd_canvas_for(r, info.format);
  if (v.canvas && place(&v, target, &info)) {
    bas_arena_mark mark = bas_arena_save(&r->arena);
    draw_view(&v);
    bas_arena_restore(&r->arena, mark);
  } else if (v.canvas && target->clear) {
    // The views after this one count on a cleared target.
    begin_canvas(&v);
    gfx_pass_end(r->gfx);
  }
  r->cpu_ms += (float)(SDL_GetTicksNS() - start) * 1e-6f;
}
