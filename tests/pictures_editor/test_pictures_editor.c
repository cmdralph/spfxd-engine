// Pictures of the editor's screen at the resolution of a Retina screen, and of small windows. The tests check
// that everything can be used there; how it looks, a person has to judge.
#include "editor/support.h"

static void pictures(desk *d, const char *moment) {
  for (int way = 0; way < LOOK_WAYS; way++)
    for (int light = 0; light < 2; light++) {
      look_set_way(d->look, (look_way)way);
      look_set_shade(d->look, light ? LOOK_LIGHT : LOOK_DARK);
      desk_frames(d, 12);
      char what[40];
      snprintf(what, sizeof(what), "%s-%s-2x", light ? "light" : "dark", moment);
      desk_check_picture(d, what);
    }
}

// The same moments of one session in all three, light and dark, on a Retina screen. A person has to look at
// these.
TEST(pictures_of_all_three) {
  desk d;
  if (!desk_open(&d, "pictures", LOOK_CANVAS, LOOK_DARK, 2)) return;
  pictures(&d, "rest");
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 12);
  desk_choose_fox(&d);
  desk_play(&d);
  desk_run_and_jump(&d);
  desk_stop(&d);
  desk_play(&d);
  desk_type_number(&d, desk_jump(LOOK_CANVAS), "3.4");
  spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
  desk_run_and_jump(&d);
  pictures(&d, "playing");
  desk_stop(&d);
  pictures(&d, "tried");
  desk_close(&d);
}

// Scrolls what holds the control until it can be reached.
static void bring_up(desk *d, const char *path) {
  spfx_rect r;
  for (int i = 0; i < 40 && desk_find(d, path, &r) && r.y + r.h > (float)d->height - 60; i++) {
    desk_move(d, r.x + 10, (float)d->height - 30);
    desk_wheel(d, 0, -1);
    desk_frames(d, 4);
  }
}

// What went wrong, opened, and the fox in windows that are small. A person has to look at these, too.
TEST(problems_and_small_windows) {
  static const struct {
    int width, height;
    const char *name;
  } sizes[] = {{1280, 720, "small"}, {900, 700, "narrow"}};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "wrong", (look_way)way, way == LOOK_BENCH ? LOOK_LIGHT : LOOK_DARK, 2)) return;
    desk_key(&d, 0, SPFX_UI_KEY_F8);
    if (way == LOOK_BENCH) CHECK(desk_press(&d, "strip/latest"));
    desk_frames(&d, 40);
    CHECK(desk_has(&d, "hint"));
    desk_check_picture(&d, "problem-2x");
    desk_close(&d);
  }
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, sizes[i].name, LOOK_CANVAS, sizes[i].width, sizes[i].height)) return;
    for (int way = 0; way < LOOK_WAYS; way++) {
      look_set_way(d.look, (look_way)way);
      desk_frames(&d, 12);
      desk_choose_fox(&d);
      desk_check_picture(&d, sizes[i].name);
      bring_up(&d, desk_jump((look_way)way));
      desk_type_number(&d, desk_jump((look_way)way), "3.1");
      CHECK_NEAR(desk_number(&d, JUMP), 3.1, 1e-6);
      desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
      CHECK_NEAR(desk_number(&d, JUMP), 2.5, 1e-6);
      spfx_rect scene = d.look->scene;
      CHECK(scene.w > 280 && scene.h > 200);
    }
    desk_close(&d);
  }
}
