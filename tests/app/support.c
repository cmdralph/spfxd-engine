#include "support.h"

#include "assets/support.c"
#include "gpu_backends.h"

#include <spfx/camera.h>
#include <spfx/cooked.h>
#include <spfx/environment.h>
#include <spfx/light.h>
#include <spfx/mesh.h>
#include <spfx/sprite.h>

// ---- The project ----

typedef struct settings_image {
  spfx_settings_payload head;
  spfx_settings_action actions[6];
  spfx_settings_binding bindings[10];
  char strings[48];
} settings_image;

blob settings_payload(uint32_t tick_rate, uint64_t start_scene) {
  static const char strings[] = "\0Test\0jump\0left\0right\0down\0up\0fire";
  settings_image image = {
      .head = {.name = 1,
               .window_width = 320,
               .window_height = 200,
               .tick_rate = tick_rate,
               .pixels_per_unit = 100,
               .start_scene = {start_scene},
               .action_count = 6,
               .actions_offset = offsetof(settings_image, actions),
               .binding_count = 9,
               .bindings_offset = offsetof(settings_image, bindings),
               .strings_size = sizeof(strings),
               .strings_offset = offsetof(settings_image, strings)},
      .actions = {{6, 0, 3, 0}, {11, 3, 2, 0}, {16, 5, 2, 0}, {22, 7, 1, 0}, {27, 8, 1, 0}, {30, 9, 0, 0}},
      .bindings = {{SPFX_BIND_KEY, 0, SPFX_KEY_SPACE},
                   {SPFX_BIND_PAD_BUTTON, 0, SPFX_PAD_SOUTH},
                   {SPFX_BIND_BUTTON, 0, SPFX_BUTTON_LEFT},
                   {SPFX_BIND_KEY, 0, SPFX_KEY_A},
                   {SPFX_BIND_PAD_AXIS, -1, SPFX_PAD_LEFT_X},
                   {SPFX_BIND_KEY, 0, SPFX_KEY_D},
                   {SPFX_BIND_PAD_AXIS, 1, SPFX_PAD_LEFT_X},
                   {SPFX_BIND_KEY, 0, SPFX_KEY_S},
                   {SPFX_BIND_KEY, 0, SPFX_KEY_W}},
  };
  memcpy(image.strings, strings, sizeof(strings));
  blob b = {malloc(sizeof(image)), sizeof(image)};
  memcpy(b.bytes, &image, sizeof(image));
  return b;
}

fake_item *play_item(play *p, uint64_t id) {
  for (int i = 0; i < p->source->count; i++)
    if (p->source->items[i].id == id) return &p->source->items[i];
  test_fail(__FILE__, __LINE__, "The project has no asset %d.", (int)id);
  exit(1);
}

static void put(play *p, uint64_t id, const char *path, blob data) {
  fake_put(p->source, id, SPFX_LOAD_READY, data);
  play_item(p, id)->path = path;
}

void play_put_settings(play *p, uint32_t tick_rate, uint64_t start_scene) {
  blob payload = settings_payload(tick_rate, start_scene);
  put(p, SETTINGS, "project.toml",
      make_blob(SPFX_BLOB_SETTINGS, SETTINGS, NULL, 0, payload.bytes, payload.size));
  free(payload.bytes);
}

static blob cook(spfx_world *world, uint64_t id, const uint64_t *needs, uint32_t need_count) {
  spfx_bytes bytes = spfx_cook(world, (spfx_entity){0}, ID(id), (spfx_allocator){0});
  blob b = make_blob(SPFX_BLOB_SCENE, id, needs, need_count, bytes.ptr, bytes.len);
  spfx_cooked_free((spfx_allocator){0}, bytes);
  spfx_world_destroy(world);
  return b;
}

static spfx_entity spawn(spfx_world *w, const char *name, spfx_vec3 position) {
  return spfx_spawn(w, &(spfx_spawn_desc){.name = name, .position = position});
}

#define WHITE {1, 1, 1, 1}

static blob first_scene(void) {
  spfx_world *w = spfx_world_create(NULL);
  spawn(w, "First", SPFX_VEC3(0, 0, 0));
  spfx_entity camera = spawn(w, "Camera", SPFX_VEC3(0, 0, 10));
  spfx_camera_add(w, camera,
                  &(spfx_camera){.projection = SPFX_PROJECTION_ORTHOGRAPHIC,
                                 .height = 4,
                                 .near_plane = 0.1f,
                                 .far_plane = 100,
                                 .background = {0.1f, 0.12f, 0.16f, 1}});
  spfx_entity sprite = spawn(w, "Picture", SPFX_VEC3(-1.5f, 0, 0));
  spfx_sprite_add(w, sprite, &(spfx_sprite){.image.id = {PICTURE}, .size = {2, 2}, .color = WHITE});
  spfx_entity mesh = spawn(w, "Model", SPFX_VEC3(0.5f, -0.5f, 0));
  spfx_mesh_add(w, mesh, &(spfx_mesh){.mesh.id = {MODEL}, .materials[0].id = {MATERIAL}, .color = WHITE});
  const uint64_t needs[] = {PICTURE, MODEL, MATERIAL};
  return cook(w, FIRST_SCENE, needs, 3);
}

static blob second_scene(void) {
  spfx_world *w = spfx_world_create(NULL);
  spawn(w, "Second", SPFX_VEC3(0, 0, 0));
  return cook(w, SECOND_SCENE, NULL, 0);
}

static blob sample_scene(void) {
  spfx_world *w = spfx_world_create(NULL);
  spfx_entity camera = spawn(w, "Camera", SPFX_VEC3(0, 0.4f, 6));
  spfx_camera_add(w, camera,
                  &(spfx_camera){.projection = SPFX_PROJECTION_PERSPECTIVE,
                                 .fov = 45,
                                 .near_plane = 0.1f,
                                 .far_plane = 100,
                                 .background = {0.1f, 0.12f, 0.16f, 1}});
  spfx_environment_add(w, spawn(w, "Surroundings", SPFX_VEC3(0, 0, 0)),
                       &(spfx_environment){.ambient = {0.15f, 0.15f, 0.2f, 1}, .ambient_2d = WHITE});
  spfx_sprite_add(
      w, spawn(w, "Lit sprite", SPFX_VEC3(-1.6f, 0, 0)),
      &(spfx_sprite){
          .image.id = {PICTURE}, .size = {2.2f, 2.2f}, .color = WHITE, .mode = SPFX_SPRITE_MODE_WORLD});
  spfx_entity cube =
      spfx_spawn(w, &(spfx_spawn_desc){.name = "Cube", .position = {1.6f, 0, 0}, .rotation = {25, 35, 0}});
  spfx_mesh_add(w, cube, &(spfx_mesh){.mesh.id = {CUBE}, .color = WHITE});
  spfx_light_add(w, spawn(w, "Lamp", SPFX_VEC3(-2.4f, 0.8f, 1)),
                 &(spfx_light){.color = {1, 0.75f, 0.4f, 1}, .energy = 4, .range = 4});
  spfx_entity sun = spfx_spawn(w, &(spfx_spawn_desc){.name = "Sun", .rotation = {-40, 30, 0}});
  spfx_light_add(w, sun, &(spfx_light){.kind = SPFX_LIGHT_KIND_SUN, .color = WHITE, .energy = 1.5f});
  const uint64_t needs[] = {PICTURE, CUBE};
  return cook(w, SAMPLE_SCENE, needs, 2);
}

// Four quarters in different colours with a dark frame, so that a wrong way round shows.
static blob picture_blob(void) {
  enum { SIDE = 64 };
  static const uint8_t quarters[4][3] = {{230, 80, 70}, {240, 200, 80}, {80, 170, 100}, {90, 130, 230}};
  size_t size = sizeof(spfx_texture_payload) + SIDE * SIDE * 4;
  uint8_t *bytes = calloc(1, size);
  spfx_texture_payload head = {.width = SIDE, .height = SIDE, .flags = SPFX_TEXTURE_SHARP};
  memcpy(bytes, &head, sizeof(head));
  for (int y = 0; y < SIDE; y++)
    for (int x = 0; x < SIDE; x++) {
      uint8_t *pixel = bytes + sizeof(head) + (y * SIDE + x) * 4;
      bool frame = x < 4 || y < 4 || x >= SIDE - 4 || y >= SIDE - 4;
      const uint8_t *color = quarters[(y >= SIDE / 2) * 2 + (x >= SIDE / 2)];
      for (int c = 0; c < 3; c++) pixel[c] = frame ? 40 : color[c];
      pixel[3] = 255;
    }
  blob b = make_blob(SPFX_BLOB_TEXTURE, PICTURE, NULL, 0, bytes, size);
  free(bytes);
  return b;
}

static blob cube_blob(void) {
  struct {
    spfx_mesh_payload head;
    spfx_mesh_part part;
    spfx_mesh_vertex vertices[24];
    uint16_t indices[36];
  } cube = {.head = {.vertex_count = 24,
                     .index_count = 36,
                     .part_count = 1,
                     .parts_offset = sizeof(spfx_mesh_payload),
                     .vertices_offset = sizeof(spfx_mesh_payload) + sizeof(spfx_mesh_part),
                     .min = {-0.8f, -0.8f, -0.8f},
                     .max = {0.8f, 0.8f, 0.8f}},
            .part = {0, 36, {CUBE_MATERIAL}}};
  cube.head.indices_offset = cube.head.vertices_offset + sizeof(cube.vertices);
  for (int face = 0; face < 6; face++) {
    int axis = face / 2, sign = face % 2 ? -1 : 1;
    int u = (axis + 1) % 3, v = (axis + 2) % 3;
    for (int corner = 0; corner < 4; corner++) {
      // Counter-clockwise from outside.
      float a = corner == 1 || corner == 2 ? 1 : -1, b = corner >= 2 ? 1 : -1;
      spfx_mesh_vertex *out = &cube.vertices[face * 4 + corner];
      out->position[axis] = 0.8f * (float)sign;
      out->position[u] = 0.8f * a * (float)sign;
      out->position[v] = 0.8f * b;
      out->normal[axis] = (int8_t)(127 * sign);
      out->uv[0] = (a + 1) / 2;
      out->uv[1] = (1 - b) / 2;
    }
    static const uint16_t order[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) cube.indices[face * 6 + i] = (uint16_t)(face * 4 + order[i]);
  }
  const uint64_t needs[] = {CUBE_MATERIAL};
  size_t size = cube.head.indices_offset + sizeof(cube.indices);
  return make_blob(SPFX_BLOB_MESH, CUBE, needs, 1, &cube, size);
}

static blob cube_material(void) {
  const uint64_t needs[] = {PICTURE};
  spfx_material_payload m = {.image = {PICTURE}, .color = WHITE, .roughness = 0.6f};
  return make_blob(SPFX_BLOB_MATERIAL, CUBE_MATERIAL, needs, 1, &m, sizeof(m));
}

// ---- The callbacks ----

static void note(play *p, char letter) {
  if (p->log_used + 1 < sizeof(p->log)) p->log[p->log_used++] = letter;
}

static void on_start(spfx_app *app, void *state) {
  play *p = state;
  p->app = app; // spfx_app_create hasn't returned yet.
  p->starts++;
  note(p, 's');
  if (p->hooks.start) p->hooks.start(p);
}

static void on_event(spfx_app *app, void *state, const spfx_event *event) {
  play *p = state;
  (void)app;
  p->events[event->kind]++;
  note(p, 'e');
  if (p->hooks.event) p->hooks.event(p, event);
}

static void on_tick(spfx_app *app, void *state, float dt) {
  play *p = state;
  (void)app;
  (void)dt;
  p->ticks++;
  note(p, 't');
  if (p->hooks.tick) p->hooks.tick(p);
}

static void on_frame(spfx_app *app, void *state, float dt) {
  play *p = state;
  (void)app;
  p->frames++;
  p->frame_seconds += dt;
  note(p, 'f');
  if (p->hooks.frame) p->hooks.frame(p);
}

static void on_stop(spfx_app *app, void *state) {
  play *p = state;
  (void)app;
  p->stops++;
  note(p, 'x');
}

// ---- The app ----

spfx_app_desc play_prepare(play *p) {
  *p = (play){.source = fake_create()};
  put(p, FIRST_SCENE, "scenes/first.scene", first_scene());
  put(p, SECOND_SCENE, "scenes/second.scene", second_scene());
  put(p, SAMPLE_SCENE, "scenes/sample.scene", sample_scene());
  put(p, PICTURE, "art/picture.png", picture_blob());
  put(p, MODEL, "art/model.obj", mesh_blob(MODEL, 4));
  put(p, 900, NULL, material_blob(900, 0)); // The model's own material.
  put(p, MATERIAL, "art/material.toml", material_blob(MATERIAL, 0));
  put(p, CUBE, "art/cube.obj", cube_blob());
  put(p, CUBE_MATERIAL, NULL, cube_material());
  play_put_settings(p, 60, FIRST_SCENE);
  return (spfx_app_desc){.assets = &p->source->source,
                         .user = p,
                         .start = on_start,
                         .event = on_event,
                         .tick = on_tick,
                         .frame = on_frame,
                         .stop = on_stop,
                         .headless = true,
                         .workers = -1,
                         .allocator = heap_allocator(&p->heap),
                         .diag = report_sink(&p->reports)};
}

void play_start(play *p, const spfx_app_desc *desc) {
  p->app = spfx_app_create(desc);
  if (!p->app) test_fail(__FILE__, __LINE__, "The app didn't start: %s", p->reports.message);
}

void play_open(play *p) {
  spfx_app_desc desc = play_prepare(p);
  play_start(p, &desc);
}

void play_close(play *p) {
  if (p->app) spfx_app_destroy(p->app);
  CHECK_INT(p->stops, p->starts);
  if (p->reports.count)
    test_fail(__FILE__, __LINE__, "unexpected %s: %s", p->reports.code, p->reports.message);
  CHECK_INT(p->heap.bytes, 0);
  fake_destroy(p->source);
}

void play_expect(play *p, const char *code) {
  CHECK_INT(p->reports.count, 1);
  CHECK_STR(p->reports.code, code);
  p->reports = (reports){0};
}

void send_key(play *p, spfx_key key, bool down) {
  spfx_input_send(p->app, &(spfx_event){.kind = down ? SPFX_EVENT_KEY_DOWN : SPFX_EVENT_KEY_UP, .key = key});
}

void send_button(play *p, spfx_button button, bool down, float x, float y) {
  spfx_input_send(p->app, &(spfx_event){.kind = down ? SPFX_EVENT_BUTTON_DOWN : SPFX_EVENT_BUTTON_UP,
                                        .button = button,
                                        .position = {x, y}});
}

bool graphics_next(graphics_test *g) {
  static const struct {
    const char *name;
    spfx_graphics graphics;
  } all[] = {{"metal", SPFX_GRAPHICS_METAL},
             {"vulkan", SPFX_GRAPHICS_VULKAN},
             {"gl", SPFX_GRAPHICS_OPENGL},
             {"es", SPFX_GRAPHICS_OPENGL_ES}};
#if defined(__APPLE__)
  const char *meant = "metal,gl";
#elif defined(_WIN32)
  const char *meant = "vulkan,gl";
#else
  const char *meant = "vulkan,gl,es";
#endif
  const char *chosen = getenv("SPFX_GPU_TESTS");
  if (chosen && chosen[0]) meant = chosen;
  if (!g->next) gpu_check_names(meant);
  while (g->next < BAS_COUNT(all)) {
    int i = g->next++;
    if (!gpu_named(meant, all[i].name)) continue;
    g->name = all[i].name;
    g->graphics = all[i].graphics;
    return true;
  }
  return false;
}

bool play_open_hidden(play *p, const graphics_test *g) {
  spfx_app_desc desc = play_prepare(p);
  desc.headless = false;
  desc.hidden = true;
  desc.graphics = g->graphics;
  play_start(p, &desc);
  return p->app != NULL;
}
