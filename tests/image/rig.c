#include "rig.h"

#include "gpu_backends.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#define MAX_BACKENDS  4
#define MAX_RESOURCES 256

// Devices are kept for the whole program: making one compiles every shader, and the pictures of all of them
// are compared after each test.
typedef struct device {
  gpu_test gpu; // Holds what the device itself reports and allocates.
  rnd_renderer *renderer;
  rig *current;
} device;

static device devices[MAX_BACKENDS];
static int device_count = -1;
static gfx_texture textures[MAX_RESOURCES];
static gfx_buffer buffers[MAX_RESOURCES];
static int texture_count, buffer_count;

// What the renderer reports, warnings included.
static void on_diag(void *user, const spfx_diag *diag) {
  device *d = user;
  if (!d->current) {
    test_fail(__FILE__, __LINE__, "%s: %s", d->gpu.name, diag->message);
    return;
  }
  d->current->reports++;
  snprintf(d->current->code, sizeof(d->current->code), "%s", diag->code);
}

static void close_devices(void) {
  for (int i = 0; i < device_count; i++) {
    rnd_destroy(devices[i].renderer);
    gfx_destroy(devices[i].gpu.gfx);
  }
  SDL_Quit();
}

static void open_devices(void) {
  device_count = 0;
  atexit(close_devices);
  for (int next = 0; device_count < MAX_BACKENDS;) {
    device *d = &devices[device_count];
    *d = (device){.gpu = {.next = next}};
    if (!gpu_next(&d->gpu)) break;
    next = d->gpu.next;
    d->renderer =
        rnd_create(&(rnd_desc){.gfx = d->gpu.gfx, .allocator = {gpu_alloc, &d->gpu}, .diag = {on_diag, d}});
    if (d->renderer) {
      device_count++;
      continue;
    }
    test_fail(__FILE__, __LINE__, "%s: the renderer doesn't start. %s", d->gpu.name, d->gpu.diag_message);
    gfx_destroy(d->gpu.gfx);
  }
}

// ---- Pictures ----

static const char *output_folder(void) {
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  return folder && folder[0] ? folder : ".";
}

void rig_save(const char *name, const rig_picture *picture) {
  char path[1024];
  snprintf(path, sizeof(path), "%s/%s.bmp", output_folder(), name);
  SDL_Surface *surface =
      SDL_CreateSurfaceFrom((int)picture->width, (int)picture->height, SDL_PIXELFORMAT_RGBA32,
                            picture->pixels, (int)picture->width * 4);
  if (!surface || !SDL_SaveBMP(surface, path)) fprintf(stderr, "Can't write %s: %s\n", path, SDL_GetError());
  SDL_DestroySurface(surface);
}

static int largest_difference(const uint8_t *a, const uint8_t *b) {
  int largest = 0;
  for (int c = 0; c < 4; c++) largest = BAS_MAX(largest, abs(a[c] - b[c]));
  return largest;
}

// The limits of docs/modules/graphics.md: a mean of 1/255, and 0.1 % of the pixels off by more than 8.
static void compare(const char *test, int number, const device *a, const device *b, const rig_picture *left,
                    const rig_picture *right, bool exact) {
  if (left->width != right->width || left->height != right->height) {
    test_fail(__FILE__, __LINE__, "%s: picture %d has another size on %s than on %s", test, number,
              a->gpu.name, b->gpu.name);
    return;
  }
  size_t pixels = (size_t)left->width * left->height, far_off = 0, unequal = 0;
  double sum = 0;
  int largest = 0;
  for (size_t i = 0; i < pixels; i++) {
    const uint8_t *p = left->pixels + i * 4, *q = right->pixels + i * 4;
    int difference = largest_difference(p, q);
    for (int c = 0; c < 4; c++) sum += abs(p[c] - q[c]);
    unequal += difference > 0;
    far_off += difference > 8;
    largest = BAS_MAX(largest, difference);
  }
  double mean = sum / ((double)pixels * 4.0);
  bool same = exact ? !unequal : mean <= 1.0 && (double)far_off <= (double)pixels * 0.001;
  if (same) return;
  char name[256];
  test_fail(
      __FILE__, __LINE__,
      "%s: picture %d differs between %s and %s: %zu pixels, %zu of them by more than 8, at most %d, mean "
      "%.3f",
      test, number, a->gpu.name, b->gpu.name, unequal, far_off, largest, mean);
  snprintf(name, sizeof(name), "image_%s_%d_%s", test, number, a->gpu.name);
  rig_save(name, left);
  snprintf(name, sizeof(name), "image_%s_%d_%s", test, number, b->gpu.name);
  rig_save(name, right);
}

static void free_resources(gfx_device *gfx) {
  for (int i = 0; i < texture_count; i++) gfx_texture_destroy(gfx, textures[i]);
  for (int i = 0; i < buffer_count; i++) gfx_buffer_destroy(gfx, buffers[i]);
  texture_count = buffer_count = 0;
}

void rig_run(const char *name, void (*body)(rig *t)) {
  if (device_count < 0) open_devices();
  rig *rigs = calloc(MAX_BACKENDS, sizeof(rig));
  for (int i = 0; i < device_count; i++) {
    device *d = &devices[i];
    rig *t = &rigs[i];
    *t = (rig){.test = name,
               .backend = d->gpu.name,
               .gfx = d->gpu.gfx,
               .renderer = d->renderer,
               .list = rnd_view_list(d->renderer)};
    d->current = t;
    body(t);
    int reports = t->reports + d->gpu.diag_count;
    if (reports != t->expected)
      test_fail(__FILE__, __LINE__, "%s on %s: %d reports, expected %d. The last: %s %s", name, d->gpu.name,
                reports, t->expected, t->code, d->gpu.diag_message);
    d->gpu.diag_count = 0;
    if (gfx_lost(t->gfx)) test_fail(__FILE__, __LINE__, "%s: the device was lost.", d->gpu.name);
    if (t->target.id) gfx_texture_destroy(t->gfx, t->target);
    free_resources(t->gfx);
    d->current = NULL;
    if (!i) continue;
    if (t->picture_count != rigs[0].picture_count)
      test_fail(__FILE__, __LINE__, "%s drew %d pictures on %s", name, t->picture_count, d->gpu.name);
    for (int p = 0; p < BAS_MIN(t->picture_count, rigs[0].picture_count); p++)
      compare(name, p, &devices[0], d, &rigs[0].pictures[p], &t->pictures[p], t->exact);
  }
  for (int i = 0; i < MAX_BACKENDS; i++)
    for (int p = 0; p < rigs[i].picture_count; p++) free(rigs[i].pictures[p].pixels);
  free(rigs);
}

// ---- Drawing ----

rnd_camera rig_camera(uint32_t width, uint32_t height) {
  spfx_mat4 at = spfx_mat4_identity();
  at.m[12] = (float)width * 0.5f;
  at.m[13] = (float)height * 0.5f;
  at.m[14] = 100.0f;
  return (rnd_camera){.world_from_camera = at,
                      .ortho_height = (float)height,
                      .near_plane = 1.0f,
                      .far_plane = 1000.0f,
                      .orthographic = true};
}

void rig_reset(rig *t, uint32_t width, uint32_t height, const rnd_environment *environment) {
  rnd_camera camera = rig_camera(width, height);
  t->width = width;
  t->height = height;
  rnd_list_reset(t->list, &camera, environment);
}

void rig_begin(rig *t, uint32_t width, uint32_t height) {
  gfx_texture_desc desc = {0};
  if (!t->target.id || !gfx_texture_info(t->gfx, t->target, &desc) || desc.width != width ||
      desc.height != height) {
    if (t->target.id) gfx_texture_destroy(t->gfx, t->target);
    desc = (gfx_texture_desc){
        .width = width, .height = height, .format = GFX_RGBA8, .target = true, .name = "picture"};
    t->target = gfx_texture_create(t->gfx, &desc);
  }
  t->width = width;
  t->height = height;
  CHECK(gfx_frame_begin(t->gfx));
  rnd_frame_begin(t->renderer);
}

void rig_view(rig *t, rnd_list *list, int32_t x, int32_t y, uint32_t width, uint32_t height, bool clear) {
  rnd_target target = {t->target, x, y, width, height, clear};
  rnd_draw(t->renderer, list, &target);
}

void rig_end(rig *t) {
  gfx_readback readback = gfx_readback_request(t->gfx, t->target);
  CHECK(gfx_frame_end(t->gfx));
  gfx_wait_idle(t->gfx);
  uint32_t width = 0, height = 0;
  const uint8_t *pixels = NULL;
  for (int tries = 0; !pixels && tries < 2000; tries++) {
    pixels = gfx_readback_poll(t->gfx, readback, &width, &height);
    if (!pixels) SDL_Delay(1);
  }
  if (t->picture_count == RIG_PICTURES) {
    test_fail(__FILE__, __LINE__, "%s draws too many pictures", t->test);
    abort();
  }
  size_t bytes = (size_t)t->width * t->height * 4;
  rig_picture *picture = &t->pictures[t->picture_count++];
  *picture = (rig_picture){calloc(1, bytes), t->width, t->height};
  if (pixels && width == t->width && height == t->height)
    memcpy(picture->pixels, pixels, bytes);
  else
    test_fail(__FILE__, __LINE__, "%s on %s: the picture never arrived", t->test, t->backend);
  gfx_readback_release(t->gfx, readback);
}

long long rig_allocations(const rig *t) {
  for (int i = 0; i < device_count; i++)
    if (devices[i].current == t) return devices[i].gpu.allocations;
  return 0;
}

void rig_draw(rig *t) {
  rig_begin(t, t->width, t->height);
  rig_view(t, t->list, 0, 0, 0, 0, true);
  rig_end(t);
}

const uint8_t *rig_pixel(const rig *t, int x, int y) {
  const rig_picture *p = &t->pictures[t->picture_count - 1];
  return p->pixels + ((size_t)y * p->width + (size_t)x) * 4;
}

void rig_check(const char *file, int line, rig *t, int x, int y, spfx_color expected, float tolerance) {
  const uint8_t *p = rig_pixel(t, x, y);
  float worst = spfx_max(fabsf((float)p[0] - expected.r),
                         spfx_max(fabsf((float)p[1] - expected.g), fabsf((float)p[2] - expected.b)));
  if (worst <= tolerance) return;
  test_fail(file, line, "%s: pixel (%d, %d) is (%d, %d, %d), expected (%.1f, %.1f, %.1f)", t->backend, x, y,
            p[0], p[1], p[2], (double)expected.r, (double)expected.g, (double)expected.b);
  char name[256];
  snprintf(name, sizeof(name), "image_%s_%d_%s", t->test, t->picture_count - 1, t->backend);
  rig_save(name, &t->pictures[t->picture_count - 1]);
}

// ---- Colour ----

static float encode(float c) {
  c = spfx_clamp(c, 0.0f, 1.0f);
  return 255.0f * (c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f);
}

spfx_color rig_encode(spfx_vec3 c) {
  return (spfx_color){encode(c.x), encode(c.y), encode(c.z), 255};
}

float rig_to_linear(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

// ---- Things to draw ----

gfx_texture rig_image(rig *t, uint32_t width, uint32_t height, const uint8_t *rgba) {
  gfx_texture_desc desc = {
      .width = width, .height = height, .layers = 1, .format = GFX_RGBA8_SRGB, .name = "image"};
  gfx_texture image = gfx_texture_create(t->gfx, &desc);
  CHECK(gfx_texture_write(t->gfx, image, &(gfx_region){0}, rgba, (size_t)width * height * 4));
  if (texture_count == MAX_RESOURCES) abort();
  textures[texture_count++] = image;
  return image;
}

gfx_texture rig_solid(rig *t, uint32_t rgb) {
  uint8_t pixel[4] = {(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255};
  return rig_image(t, 1, 1, pixel);
}

rnd_sprite *rig_sprite(rig *t, gfx_texture image, float x, float y, float width, float height) {
  gfx_texture_desc desc = {.width = 1, .height = 1};
  if (image.id) gfx_texture_info(t->gfx, image, &desc);
  rnd_sprite *s = rnd_list_sprites(t->list, 1);
  *s = (rnd_sprite){.gpu = {.position = {x + width * 0.5f, (float)t->height - y - height * 0.5f, 0},
                            .axis_x = {width * 0.5f, 0, 0},
                            .axis_y = {0, height * 0.5f, 0},
                            .rect = {0, 0, (uint16_t)desc.width, (uint16_t)desc.height},
                            .color = {255, 255, 255, 255},
                            .flags = RND_SPRITE_UNLIT},
                    .texture = image,
                    .sequence = (uint32_t)t->list->sprites.count,
                    .mode = RND_LAYER};
  return s;
}

static gfx_buffer make_buffer(rig *t, const void *data, uint32_t bytes, bool index) {
  gfx_buffer buffer =
      gfx_buffer_create(t->gfx, &(gfx_buffer_desc){.bytes = bytes, .index = index, .name = "model"});
  CHECK(gfx_buffer_write(t->gfx, buffer, 0, data, bytes));
  if (buffer_count == MAX_RESOURCES) abort();
  buffers[buffer_count++] = buffer;
  return buffer;
}

rig_model rig_model_make(rig *t, const spfx_mesh_vertex *vertices, int vertex_count, const uint16_t *indices,
                         int index_count) {
  return (rig_model){make_buffer(t, vertices, (uint32_t)vertex_count * sizeof(*vertices), false),
                     make_buffer(t, indices, (uint32_t)index_count * sizeof(*indices), true),
                     (uint32_t)index_count};
}

rig_model rig_quad(rig *t) {
  static const spfx_mesh_vertex vertices[4] = {{{-1, -1, 0}, {0, 0, 127, 0}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 127, 0}, {1, 1}},
                                               {{1, 1, 0}, {0, 0, 127, 0}, {1, 0}},
                                               {{-1, 1, 0}, {0, 0, 127, 0}, {0, 0}}};
  static const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
  return rig_model_make(t, vertices, 4, indices, 6);
}

rnd_mesh *rig_mesh(rig *t, const rig_model *model, const spfx_mat4 *transform) {
  const float *m = transform->m;
  rnd_mesh *mesh = rnd_list_meshes(t->list, 1);
  *mesh = (rnd_mesh){
      .gpu = {.model = {m[0], m[4], m[8], m[12], m[1], m[5], m[9], m[13], m[2], m[6], m[10], m[14]},
              .color = {255, 255, 255, 255}},
      .vertices = {model->vertices, 0},
      .indices = {model->indices, 0},
      .index_count = model->index_count,
      .sequence = (uint32_t)t->list->meshes.count};
  return mesh;
}

spfx_mat4 rig_trs(spfx_vec3 position, spfx_quat rotation, spfx_vec3 scale) {
  return spfx_mat4_from_trs(position, rotation, scale);
}

rnd_light *rig_light(rig *t, rnd_light light) {
  rnd_light *l = rnd_list_lights(t->list, 1);
  *l = light;
  return l;
}

// ---- The lighting formula ----

spfx_vec3 rig_shade(const rig_surface *s, spfx_vec3 to_eye, spfx_vec3 to_light, spfx_vec3 radiance) {
  float ndl = spfx_vec3_dot(s->normal, to_light);
  if (ndl <= 0.0f) return SPFX_VEC3(0, 0, 0);
  spfx_vec3 h = spfx_vec3_normalize(spfx_vec3_add(to_eye, to_light));
  float ndv = spfx_max(spfx_vec3_dot(s->normal, to_eye), 1e-4f);
  float ndh = spfx_clamp(spfx_vec3_dot(s->normal, h), 0.0f, 1.0f);
  float vdh = spfx_clamp(spfx_vec3_dot(to_eye, h), 0.0f, 1.0f);
  float alpha = s->roughness * s->roughness, a2 = alpha * alpha, k = alpha / 2.0f;
  // The distribution without its division by pi: a light of energy 1 is meant to give white.
  float spread = ndh * ndh * (a2 - 1.0f) + 1.0f;
  float distribution = a2 / (spread * spread);
  float shadowing = (ndl / (ndl * (1.0f - k) + k)) * (ndv / (ndv * (1.0f - k) + k));
  float specular = distribution * shadowing / (4.0f * ndl * ndv);
  float grazing = powf(1.0f - vdh, 5.0f);
  const float albedo[3] = {s->albedo.x, s->albedo.y, s->albedo.z};
  const float light[3] = {radiance.x, radiance.y, radiance.z};
  float out[3];
  for (int c = 0; c < 3; c++) {
    float f0 = 0.04f + (albedo[c] - 0.04f) * s->metallic;
    float fresnel = f0 + (1.0f - f0) * grazing;
    out[c] = (albedo[c] * (1.0f - s->metallic) + specular * fresnel) * light[c] * ndl;
  }
  return SPFX_VEC3(out[0], out[1], out[2]);
}

float rig_falloff(float distance, float range) {
  float part = distance / range, x = spfx_clamp(1.0f - part * part, 0.0f, 1.0f);
  return x * x / (1.0f + 10.0f * part * part);
}

spfx_vec3 rig_shade_light(const rig_surface *s, spfx_vec3 to_eye, const rnd_light *light) {
  spfx_vec3 to_light = spfx_vec3_sub(light->position, s->position);
  float distance = spfx_vec3_length(to_light);
  to_light = spfx_vec3_normalize(to_light);
  float power = rig_falloff(distance, light->range);
  if (light->kind == RND_LIGHT_SPOT) {
    float along = -spfx_vec3_dot(to_light, spfx_vec3_normalize(light->direction));
    float x = spfx_clamp((along - light->cos_outer) / (light->cos_inner - light->cos_outer), 0.0f, 1.0f);
    power *= x * x;
  }
  return rig_shade(s, to_eye, to_light, spfx_vec3_scale(light->color, power));
}
