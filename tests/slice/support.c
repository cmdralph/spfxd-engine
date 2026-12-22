#include "support.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <stdlib.h>

static void hear(void *user, const spfx_diag *diag) {
  slice *s = user;
  if (s->count < MOST_HEARD) {
    heard *h = &s->all[s->count];
    h->severity = diag->severity;
    h->line = diag->line;
    snprintf(h->code, sizeof(h->code), "%s", diag->code ? diag->code : "");
    snprintf(h->path, sizeof(h->path), "%s", diag->path ? diag->path : "");
    snprintf(h->message, sizeof(h->message), "%s", diag->message ? diag->message : "");
  }
  s->count++;
}

spfx_diag_sink slice_sink(slice *s) {
  return (spfx_diag_sink){hear, s};
}

static bool remove_tree(const char *path);

static SDL_EnumerationResult remove_entry(void *user, const char *folder, const char *name) {
  char path[1400];
  snprintf(path, sizeof(path), "%s%s", folder, name);
  *(bool *)user &= remove_tree(path);
  return SDL_ENUM_CONTINUE;
}

static bool remove_tree(const char *path) {
  SDL_PathInfo info;
  if (!SDL_GetPathInfo(path, &info)) return true;
  bool good = true;
  if (info.type == SDL_PATHTYPE_DIRECTORY) SDL_EnumerateDirectory(path, remove_entry, &good);
  return SDL_RemovePath(path) && good;
}

typedef struct copying {
  const char *to;
  bool good;
} copying;

static bool copy_tree(const char *from, const char *to);

static SDL_EnumerationResult copy_entry(void *user, const char *folder, const char *name) {
  copying *c = user;
  // What the editor leaves in a project of its own accord isn't part of the sample.
  if (!strcmp(name, ".spfx") || !strcmp(name, "export")) return SDL_ENUM_CONTINUE;
  char from[1400], to[1400];
  snprintf(from, sizeof(from), "%s%s", folder, name);
  snprintf(to, sizeof(to), "%s/%s", c->to, name);
  c->good &= copy_tree(from, to);
  return SDL_ENUM_CONTINUE;
}

static bool copy_tree(const char *from, const char *to) {
  SDL_PathInfo info;
  if (!SDL_GetPathInfo(from, &info)) return false;
  if (info.type != SDL_PATHTYPE_DIRECTORY) return SDL_CopyFile(from, to);
  copying c = {to, SDL_CreateDirectory(to)};
  return SDL_EnumerateDirectory(from, copy_entry, &c) && c.good;
}

bool slice_copy(slice *s, const char *name) {
  *s = (slice){0};
  const char *output = getenv("SPFX_TEST_OUTPUT");
  snprintf(s->folder, sizeof(s->folder), "%s/slice/%s", output && output[0] ? output : "build", name);
  snprintf(s->root, sizeof(s->root), "%s/lantern", s->folder);
  snprintf(s->user, sizeof(s->user), "%s/user", s->folder);
  bool good = remove_tree(s->folder) && SDL_CreateDirectory(s->folder) && copy_tree(SAMPLE_ROOT, s->root);
  if (!good) test_fail(__FILE__, __LINE__, "the sample can't be copied to %s: %s", s->root, SDL_GetError());
  return good;
}

bool slice_open(slice *s, bool watch) {
  s->project = spfx_project_open(&(spfx_project_desc){.root = s->root,
                                                      .diag = slice_sink(s),
                                                      .user_dir = s->user,
                                                      .workers = 2,
                                                      .watch = watch});
  if (!s->project) {
    test_fail(__FILE__, __LINE__, "the copy of the sample does not open");
    slice_print(s);
  }
  return s->project != NULL;
}

void slice_close(slice *s) {
  spfx_project_close(s->project);
  s->project = NULL;
}

int slice_count(const slice *s, spfx_severity worst) {
  int count = 0;
  for (int i = 0; i < s->count && i < MOST_HEARD; i++) count += s->all[i].severity <= worst; // Errors count down from 0.
  return count;
}

const heard *slice_find(const slice *s, const char *code) {
  for (int i = 0; i < s->count && i < MOST_HEARD; i++)
    if (!strcmp(s->all[i].code, code)) return &s->all[i];
  return NULL;
}

void slice_print(const slice *s) {
  for (int i = 0; i < s->count && i < MOST_HEARD; i++)
    fprintf(stderr, "  [%d] %s %s:%d %s\n", (int)s->all[i].severity, s->all[i].code, s->all[i].path,
            s->all[i].line, s->all[i].message);
}

void slice_expect_only_the_sign(const slice *s) {
  bool fine = true;
  for (int i = 0; i < s->count && i < MOST_HEARD; i++) {
    const heard *h = &s->all[i];
    if (h->severity > SPFX_WARNING) continue;
    fine &= !strcmp(h->code, "import.scene-unknown-field") && strstr(h->message, "Signpost") != NULL;
  }
  if (fine) return;
  test_fail(__FILE__, __LINE__, "the sample has more to say than its one deliberate warning:");
  slice_print(s);
}

bool slice_edit(slice *s, const char *file, const char *from, const char *to) {
  char path[1400];
  snprintf(path, sizeof(path), "%s/%s", s->root, file);
  size_t size = 0;
  char *text = SDL_LoadFile(path, &size);
  char *at = text ? strstr(text, from) : NULL;
  bool good = at && !strstr(at + 1, from);
  if (good) {
    size_t length = size - strlen(from) + strlen(to);
    char *out = SDL_malloc(length + 1);
    snprintf(out, length + 1, "%.*s%s%s", (int)(at - text), text, to, at + strlen(from));
    good = SDL_SaveFile(path, out, length);
    SDL_free(out);
  }
  SDL_free(text);
  if (!good) test_fail(__FILE__, __LINE__, "%s does not hold \"%s\" exactly once", file, from);
  return good;
}

// ---- The plain C program, driven by hand ----

#define WAIT_MS 30000 // For a project that has everything to import first.

bool backend_next(backend *b) {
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
  while (b->next < 4) {
    int i = b->next++;
    size_t length = strlen(all[i].name);
    for (const char *at = meant; at; at = strchr(at, ',') ? strchr(at, ',') + 1 : NULL) {
      if (strncmp(at, all[i].name, length) || (at[length] && at[length] != ',')) continue;
      b->name = all[i].name;
      b->graphics = all[i].graphics;
      return true;
    }
  }
  return false;
}

bool game_run(game *g, spfx_graphics graphics, bool headless) {
  if (!g->files.project && !slice_open(&g->files, true)) return false;
  spfx_app_desc desc = lantern_desc(g->files.project);
  desc.graphics = graphics;
  desc.hidden = !headless;
  desc.headless = headless;
  desc.diag = slice_sink(&g->files);
  g->app = spfx_app_create(&desc);
  if (!g->app) {
    test_fail(__FILE__, __LINE__, "the app did not start");
    slice_print(&g->files);
    return false;
  }
  g->world = spfx_app_world(g->app);
  g->fox_script = spfx_project_find(g->files.project, "scripts/fox.luau");
  uint64_t start = SDL_GetTicks();
  while (!spfx_current_scene(g->app).value && SDL_GetTicks() - start < WAIT_MS) {
    spfx_app_update(g->app, 0);
    SDL_Delay(1);
  }
  if (!spfx_current_scene(g->app).value) {
    test_fail(__FILE__, __LINE__, "the first scene never arrived");
    slice_print(&g->files);
    return false;
  }
  game_ticks(g, 2); // `start` of every script.
  return true;
}

bool game_start(game *g, const char *name, spfx_graphics graphics, bool headless) {
  *g = (game){0};
  return slice_copy(&g->files, name) && game_run(g, graphics, headless);
}

void game_close(game *g) {
  spfx_app_destroy(g->app);
  g->app = NULL;
  slice_close(&g->files);
}

void game_ticks(game *g, int ticks) {
  uint64_t end = spfx_world_tick(g->world) + (uint64_t)ticks;
  for (int i = 0; i < ticks * 4 && spfx_world_tick(g->world) < end; i++) spfx_app_update(g->app, 1.0 / 60);
}

spfx_entity game_find(game *g, const char *path) {
  spfx_entity e = spfx_find(g->world, (spfx_entity){0}, path);
  if (!e.id) test_fail(__FILE__, __LINE__, "there is no %s in the scene", path);
  return e;
}

spfx_vec3 game_position(game *g, const char *path) {
  return spfx_world_position(g->world, game_find(g, path));
}

double game_fox(game *g, const char *field) {
  spfx_script_value value = {0};
  if (!spfx_script_get(spfx_app_scripts(g->app), game_find(g, "Fox"), g->fox_script, field, &value)) {
    test_fail(__FILE__, __LINE__, "the fox has no field %s", field);
    return 0;
  }
  return value.kind == SPFX_KIND_BOOL ? (double)value.as.boolean : value.as.number;
}

void game_set_fox(game *g, const char *field, double number) {
  spfx_script_value value = {.kind = SPFX_KIND_F64, .as.number = number};
  CHECK(spfx_script_set(spfx_app_scripts(g->app), game_find(g, "Fox"), g->fox_script, field, &value));
}

void game_put_fox(game *g, float x, float y) {
  spfx_teleport(g->world, game_find(g, "Fox"), SPFX_VEC3(x, y, 0));
  game_set_fox(g, "velocity_x", 0);
  game_set_fox(g, "velocity_y", 0);
  game_ticks(g, 90);
}

typedef struct shot {
  uint8_t *rgba;
  int width, height;
  bool done;
} shot;

static void take(void *user, const uint8_t *rgba, int width, int height) {
  shot *s = user;
  s->done = true;
  if (!rgba) return;
  size_t size = (size_t)width * (size_t)height * 4;
  s->rgba = SDL_malloc(size);
  memcpy(s->rgba, rgba, size);
  s->width = width;
  s->height = height;
}

uint8_t *game_picture(game *g, int *width, int *height) {
  shot s = {0};
  spfx_set_paused(g->app, true);
  // Pictures are asked for when they're first drawn, so a few frames go by before the one that counts.
  for (int i = 0; i < 30; i++) {
    spfx_app_update(g->app, 0);
    SDL_Delay(2);
  }
  spfx_app_capture(g->app, take, &s);
  uint64_t start = SDL_GetTicks();
  while (!s.done && SDL_GetTicks() - start < WAIT_MS) spfx_app_update(g->app, 0);
  spfx_set_paused(g->app, false);
  if (!s.rgba) test_fail(__FILE__, __LINE__, "no picture came");
  *width = s.width;
  *height = s.height;
  return s.rgba;
}
