// The whole way: a project on disk, opened and run, that goes on running while its files change.
#include "app/app.h"
#include "support.h"

#include "project/fixture.h"

#include <spfx/tools/script.h>
#include <spfx/transform.h>

#define IMAGE_ID  "7e6szaeavsnt"
#define SCRIPT_ID "5th82f7ag3bc"

static const char SCENE[] =
    "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n\n"
    "[entity.59zt24mnpzx4]\nname = \"Camera\"\ntransform.position = [0.0, 0.0, 10.0]\n"
    "camera.projection = \"orthographic\"\ncamera.height = 4.0\n\n"
    "[entity.25b9ee0zbgj0]\nname = \"Picture\"\n"
    "sprite.image = \"@" IMAGE_ID " art/picture.png\"\nsprite.size = [2.0, 2.0]\n\n"
    "[entity.096q14dr9gpq]\nname = \"Walker\"\n"
    "script.walk.source = \"@" SCRIPT_ID " scripts/walk.luau\"\nscript.walk.speed = 2.0\n";

static void put_walk(const fixture *f, const char *step) {
  char text[512];
  snprintf(text, sizeof(text),
           "-- spfx:id " SCRIPT_ID "\n--!strict\nlocal fields = spfx.fields({ speed = 1 })\n"
           "type Self = typeof(fields)\nlocal Walk = { fields = fields }\n"
           "function Walk.tick(self: Self, dt: number)\n  self.entity.x %s self.speed\nend\nreturn Walk\n",
           step);
  put(f, "scripts/walk.luau", text);
}

static void put_picture(const fixture *f, const char *from) {
  size_t size = 0;
  void *bytes = SDL_LoadFile(from, &size);
  CHECK(bytes != NULL);
  if (bytes) put_bytes(f->root, "art/picture.png", bytes, size);
  SDL_free(bytes);
}

typedef struct shot {
  bool done;
  int width, height;
  uint8_t *rgba;
} shot;

static void keep(void *user, const uint8_t *rgba, int width, int height) {
  shot *s = user;
  s->done = true;
  s->width = width;
  s->height = height;
  if (!rgba) return;
  s->rgba = malloc((size_t)width * (size_t)height * 4);
  memcpy(s->rgba, rgba, (size_t)width * (size_t)height * 4);
}

static shot take(spfx_app *app) {
  shot s = {0};
  spfx_app_capture(app, keep, &s);
  for (int i = 0; i < 1000 && !s.done; i++) spfx_app_update(app, 0);
  CHECK(s.rgba != NULL);
  return s;
}

static bool same(const shot *a, const shot *b) {
  return a->rgba && b->rgba && a->width == b->width && a->height == b->height &&
         !memcmp(a->rgba, b->rgba, (size_t)a->width * (size_t)a->height * 4);
}

static float walker_x(spfx_app *app) {
  spfx_world *w = spfx_app_world(app);
  spfx_entity e = spfx_find(w, (spfx_entity){0}, "Walker");
  return e.id ? spfx_transform_get(w, e)->position.x : NAN;
}

static void count_start(spfx_app *app, void *state) {
  (void)app;
  ++*(int *)state;
}

TEST(a_project_runs_and_takes_in_changes_made_on_disk) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    fixture f;
    fixture_empty(&f, "app");
    put(&f, "project.toml",
        "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"Test\"\n"
        "start_scene = \"@" SCENE_ID " scenes/one.scene.toml\"\nwindow.size = [320, 200]\n");
    put(&f, "scenes/one.scene.toml", SCENE);
    put(&f, "art/picture.png.meta.toml", "spfx = \"asset 1\"\nid = \"" IMAGE_ID "\"\n");
    put_picture(&f, "tests/data/projects/coin-cave/art/stone.png");
    put_walk(&f, "+=");
    f.project = spfx_project_open(
        &(spfx_project_desc){.root = f.root, .user_dir = f.user, .diag = fixture_sink(&f), .watch = true});
    CHECK(f.project != NULL);
    int starts = 0;
    spfx_app *app = f.project ? spfx_app_create(&(spfx_app_desc){.assets = spfx_project_source(f.project),
                                                                 .user = &starts,
                                                                 .start = count_start,
                                                                 .graphics = g.graphics,
                                                                 .hidden = true,
                                                                 .workers = -1,
                                                                 .diag = fixture_sink(&f)})
                              : NULL;
    CHECK(app != NULL);
    if (!app) {
      fixture_end(&f);
      continue;
    }
    for (Uint64 end = SDL_GetTicks() + 10000; !starts && SDL_GetTicks() < end;) spfx_app_update(app, 0);
    CHECK_INT(spfx_get_window(app).pixel_width, 320);
    float x = walker_x(app);
    for (int i = 0; i < 5; i++) spfx_app_update(app, 1.0 / 60);
    CHECK_NEAR(walker_x(app) - x, 10, 1e-4);
    shot before = take(app), again = take(app);
    CHECK(same(&before, &again));

    put_picture(&f, "tests/data/projects/coin-cave/art/hero.png");
    shot after = take(app);
    for (Uint64 end = SDL_GetTicks() + 10000; same(&before, &after) && SDL_GetTicks() < end;) {
      free(after.rgba);
      after = take(app);
    }
    CHECK(!same(&before, &after));

    put_walk(&f, "-=");
    float step = 0;
    for (Uint64 end = SDL_GetTicks() + 10000; step >= 0 && SDL_GetTicks() < end;) {
      x = walker_x(app);
      spfx_app_update(app, 1.0 / 60);
      step = walker_x(app) - x;
    }
    CHECK_NEAR(step, -2, 1e-4);
    CHECK_INT(starts, 1); // The game was never started over.
    CHECK_STR(f.said, "");
    free(before.rgba);
    free(again.rgba);
    free(after.rgba);
    spfx_app_destroy(app);
    fixture_end(&f);
  }
}
