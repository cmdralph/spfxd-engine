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
  for (Uint64 end = SDL_GetTicks() + 10000; !s.done && SDL_GetTicks() < end;) spfx_app_update(app, 0);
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

// ---- Broken scripts ----

#define OTHER_ID "3c4k9wq0m2ht"

static const char TWO_SCRIPTS[] =
    "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n\n"
    "[entity.59zt24mnpzx4]\nname = \"Walker\"\n"
    "script.walk.source = \"@" SCRIPT_ID " scripts/walk.luau\"\nscript.walk.speed = 2.0\n\n"
    "[entity.25b9ee0zbgj0]\nname = \"Counter\"\n"
    "script.count.source = \"@" OTHER_ID " scripts/count.luau\"\n";

// Counts its ticks in its state, and shows them as its height.
#define COUNT(factor)                                                                                        \
  "function Count.tick(self: Self, dt: number)\n  self.steps += 1\n  self.entity.y = self.steps * " factor   \
  "\nend\n"

static const struct {
  const char *text, *said;
} breaks[] = {
    {"function Count.tick(self: Self, dt: number\n", " script.syntax "}, // Never becomes a payload.
    {"error('on purpose')\n", " script.error "},                         // Fails when it's loaded.
};

static void put_count(const fixture *f, const char *text) {
  char all[640];
  snprintf(all, sizeof(all),
           "-- spfx:id " OTHER_ID "\n--!strict\nlocal fields = spfx.fields({ steps = spfx.state(0) })\n"
           "type Self = typeof(fields)\nlocal Count = { fields = fields }\n%sreturn Count\n",
           text);
  put(f, "scripts/count.luau", all);
}

static spfx_app *open_two(fixture *f, const char *count, int *starts) {
  fixture_empty(f, "app");
  put(f, "project.toml",
      "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"Test\"\n"
      "start_scene = \"@" SCENE_ID " scenes/two.scene.toml\"\n");
  put(f, "scenes/two.scene.toml", TWO_SCRIPTS);
  put_walk(f, "+=");
  put_count(f, count);
  f->project = spfx_project_open(
      &(spfx_project_desc){.root = f->root, .user_dir = f->user, .diag = fixture_sink(f), .watch = true});
  CHECK(f->project != NULL);
  if (!f->project) return NULL;
  spfx_app *app = spfx_app_create(&(spfx_app_desc){.assets = spfx_project_source(f->project),
                                                   .user = starts,
                                                   .start = count_start,
                                                   .headless = true,
                                                   .workers = -1,
                                                   .diag = fixture_sink(f)});
  CHECK(app != NULL);
  for (Uint64 end = SDL_GetTicks() + 10000; app && !*starts && SDL_GetTicks() < end;) spfx_app_update(app, 0);
  return app;
}

static float counted(spfx_app *app) {
  spfx_world *w = spfx_app_world(app);
  spfx_entity e = spfx_find(w, (spfx_entity){0}, "Counter");
  return e.id ? spfx_transform_get(w, e)->position.y : NAN;
}

// Lets everything arrive that follows from a change: the script's cook, and the scene's.
static void settle(spfx_app *app) {
  for (int i = 0; i < 300; i++) {
    spfx_app_update(app, 0);
    SDL_Delay(1);
  }
}

TEST(a_broken_script_is_said_once_and_the_rest_runs_until_it_is_mended) {
  for (int i = 0; i < 2; i++) {
    fixture f;
    int starts = 0;
    spfx_app *app = open_two(&f, breaks[i].text, &starts);
    if (app) {
      settle(app);
      spfx_app_update(app, 3.0 / 60);
      CHECK_NEAR(walker_x(app), 6, 1e-4);
      CHECK_NEAR(counted(app), 0, 0);
      CHECK_STR(f.said, breaks[i].said);

      f.said[0] = 0;
      put_count(&f, COUNT("1"));
      // The scene starts over, which puts the walker back.
      for (Uint64 end = SDL_GetTicks() + 10000; walker_x(app) > 0 && SDL_GetTicks() < end;)
        spfx_app_update(app, 0);
      settle(app);
      CHECK_NEAR(walker_x(app), 0, 0);
      spfx_app_update(app, 3.0 / 60);
      CHECK_NEAR(walker_x(app), 6, 1e-4);
      CHECK_NEAR(counted(app), 3, 1e-4);
      CHECK_INT(starts, 1);
      CHECK_STR(f.said, "");
      spfx_app_destroy(app);
    }
    fixture_end(&f);
  }
}

TEST(a_script_that_breaks_during_the_game_goes_on_with_its_last_good_version) {
  for (int i = 0; i < 2; i++) {
    fixture f;
    int starts = 0;
    spfx_app *app = open_two(&f, COUNT("1"), &starts);
    if (app) {
      spfx_app_update(app, 3.0 / 60);
      CHECK_NEAR(counted(app), 3, 1e-4);
      put_count(&f, breaks[i].text);
      for (Uint64 end = SDL_GetTicks() + 10000; !f.said[0] && SDL_GetTicks() < end;) spfx_app_update(app, 0);
      settle(app);
      spfx_app_update(app, 2.0 / 60);
      CHECK_NEAR(counted(app), 5, 1e-4);
      CHECK_NEAR(walker_x(app), 10, 1e-4);
      CHECK_STR(f.said, breaks[i].said);

      f.said[0] = 0;
      put_count(&f, COUNT("10"));
      settle(app);
      for (Uint64 end = SDL_GetTicks() + 10000; counted(app) < 10 && SDL_GetTicks() < end;)
        spfx_app_update(app, 1.0 / 60);
      CHECK(counted(app) >= 60); // At least the sixth step of the same game.
      CHECK(walker_x(app) >= 12);
      CHECK_INT(starts, 1);
      CHECK_STR(f.said, "");
      spfx_app_destroy(app);
    }
    fixture_end(&f);
  }
}
