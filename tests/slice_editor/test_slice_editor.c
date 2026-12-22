// The editor's half of the acceptance test in tests/slice: the same project, opened, looked at, played and
// changed in the editor, on every graphics backend of this machine.
#include "editor/support.h"

#include "session/internal.h"

#include <SDL3/SDL.h>
#include <spfx/light.h>
#include <spfx/sprite.h>
#include <stdlib.h>

#define IDLE_FRAME "self.sprite.frame = math.floor(time.now * 2) % 2"

// SPFX_GPU_TESTS chooses as in tests/gpu_backends.h.
static bool is_meant(const char *name) {
#if defined(__APPLE__)
  const char *meant = "metal,gl";
#elif defined(_WIN32)
  const char *meant = "vulkan,gl";
#else
  const char *meant = "vulkan,gl,es";
#endif
  const char *chosen = getenv("SPFX_GPU_TESTS");
  size_t length = strlen(name);
  for (const char *at = chosen && chosen[0] ? chosen : meant; at; at = strchr(at, ',')) {
    if (*at == ',') at++;
    if (!strncmp(at, name, length) && (!at[length] || at[length] == ',')) return true;
  }
  return false;
}

static spfx_entity entity(desk *d, const char *path) {
  return spfx_find(ses_world(d->ses), (spfx_entity){0}, path);
}

static spfx_vec3 place_of_fox(desk *d) {
  const spfx_transform *t = spfx_transform_get(ses_world(d->ses), entity(d, "Fox"));
  return t ? t->position : SPFX_VEC3(0, 0, 0);
}

static uint32_t frame_of_fox(desk *d) {
  const spfx_sprite *sprite = spfx_sprite_get(ses_world(d->ses), entity(d, "Fox"));
  return sprite ? sprite->frame : UINT32_MAX;
}

static void check_scene(desk *d, const char *when) {
  desk_move(d, d->look->scene.x + 4, d->look->scene.y + 4);
  desk_check_drawn(d, when, "Well", SPFX_VEC2(-8.5f, 0.2f), SPFX_VEC2(-7.5f, 0.8f));
  desk_check_drawn(d, when, "Fox", SPFX_VEC2(-6.2f, 0.4f), SPFX_VEC2(-5.8f, 0.6f));
}

static void light(desk *d, bool on) {
  spfx_light_edit(ses_world(d->ses), entity(d, "Fox/Lantern"))->hidden = !on;
  spfx_app_redraw(d->app);
  desk_frames(d, 2);
}

static void put_out(desk *d) {
  light(d, false);
}

// The lantern lights the well's stones, a model, and the earth under the fox, a sprite.
static void check_light(desk *d) {
  static const spfx_vec2 lit[] = {{-7.5f, 0.5f}, {-6, -0.8f}};
  for (int i = 0; i < 2; i++) {
    spfx_vec2 p = desk_place(d, lit[i].x, lit[i].y);
    float share = desk_changed_by(d, (spfx_rect){p.x - 6, p.y - 6, 12, 12}, put_out);
    if (share < 0.5f) test_fail(__FILE__, __LINE__, "place %d: only %.2f is lit", i, (double)share);
    light(d, true);
  }
}

static bool change_script(desk *d, const char *from, const char *to) {
  char path[900];
  snprintf(path, sizeof(path), "%s/scripts/fox.luau", d->root);
  char *text = SDL_LoadFile(path, NULL), *at = text ? strstr(text, from) : NULL, *all = NULL;
  bool good = at && SDL_asprintf(&all, "%.*s%s%s", (int)(at - text), text, to, at + strlen(from)) > 0 &&
              SDL_SaveFile(path, all, strlen(all));
  if (!good) test_fail(__FILE__, __LINE__, "\"%s\" can't be changed in %s", from, path);
  SDL_free(all);
  SDL_free(text);
  return good;
}

static void check_play(desk *d) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(d, SES_PLAYING);

  // The fox runs and jumps by its script, and the coin's event sheet notices the touch.
  CHECK(entity(d, "Coins/Path coin").id != 0);
  float highest = 0;
  desk_hold(d, SPFX_KEY_RIGHT, true);
  for (int i = 0; i < 300 && place_of_fox(d).x < 8; i++) {
    if (i == 20) desk_hold(d, SPFX_KEY_SPACE, true);
    if (i == 60) desk_hold(d, SPFX_KEY_SPACE, false);
    desk_frames(d, 1);
    highest = fmaxf(highest, place_of_fox(d).y);
  }
  desk_hold(d, SPFX_KEY_RIGHT, false);
  CHECK(highest > 2);
  CHECK(entity(d, "Coins/Path coin").id == 0);
  CHECK(entity(d, "Coins/Far coin").id != 0); // Only what it touched.
  desk_frames(d, 60);                         // Until it stands still again.

  // A script saved by another program takes effect in the running game, which goes on where it was.
  float x = place_of_fox(d).x;
  if (!change_script(d, IDLE_FRAME, "self.sprite.frame = 5")) return;
  uint64_t end = SDL_GetTicks() + 20000;
  while (frame_of_fox(d) != 5 && SDL_GetTicks() < end) {
    desk_frames(d, 1);
    SDL_Delay(1);
  }
  CHECK_INT(frame_of_fox(d), 5);
  CHECK_INT(ses_play_state(d->ses), SES_PLAYING);
  CHECK_NEAR(place_of_fox(d).x, x, 0.01);
  CHECK(entity(d, "Coins/Path coin").id == 0);

  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(d, SES_EDITING);
  CHECK(entity(d, "Coins/Path coin").id != 0); // It was a copy that was played.
  CHECK(!ses_unsaved(d->ses));
}

TEST(the_editor_opens_shows_and_plays_the_sample) {
  static const struct {
    const char *name;
    spfx_graphics graphics;
  } all[] = {{"metal", SPFX_GRAPHICS_METAL},
             {"vulkan", SPFX_GRAPHICS_VULKAN},
             {"gl", SPFX_GRAPHICS_OPENGL},
             {"es", SPFX_GRAPHICS_OPENGL_ES}};
  for (size_t i = 0; i < LOOK_COUNT(all); i++) {
    if (!is_meant(all[i].name)) continue;
    desk d;
    if (!desk_open_on(&d, all[i].name, LOOK_BENCH, LOOK_DARK, 1, all[i].graphics)) continue;
    CHECK_INT(spfx_app_graphics(d.app), all[i].graphics);
    CHECK_INT(d.look->trouble_count, 1); // The one planted in the sample.
    check_scene(&d, all[i].name);
    check_light(&d);
    check_play(&d);
    char name[32];
    snprintf(name, sizeof(name), "slice-%s", all[i].name);
    CHECK(desk_picture(&d, name) > 500);
    desk_close(&d);
  }
}

TEST(the_other_arrangements_show_it_too) {
  static const look_way ways[] = {LOOK_CANVAS, LOOK_PAGES};
  for (int i = 0; i < 2; i++) {
    desk d;
    if (is_meant("none") || !desk_open(&d, "others", ways[i], LOOK_LIGHT, 1)) return;
    check_scene(&d, "at rest");
    desk_close(&d);
  }
}
