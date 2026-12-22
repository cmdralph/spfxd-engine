// One and the same story in each arrangement: choose the fox, change how high it jumps, take that back, play,
// try a value while the game runs, stop, and keep or discard it.
#include "support.h"

#define JUMP "script.fox.jump_height"

static const char *const names[LOOK_WAYS] = {"canvas", "bench", "pages"};

// Where a value's control is in each arrangement.
static const char *control(look_way way) {
  static const char *const paths[LOOK_WAYS] = {JUMP "/value/Jump height", JUMP "/now/Jump height",
                                               JUMP "/Jump height"};
  return paths[way];
}

static const char *chosen(desk *d) {
  static char name[64];
  ses_item item;
  ses_row row;
  if (ses_selection(d->ses, &item, 1) != 1 || !ses_row_of(d->ses, item, &row)) return "";
  snprintf(name, sizeof(name), "%s", row.name);
  return name;
}

static void choose_fox(desk *d) {
  spfx_vec2 fox = desk_place(d, -6, 0.8f);
  desk_click(d, fox.x, fox.y);
  CHECK_STR(chosen(d), "Fox");
  desk_frames(d, 20);
}

static void type_number(desk *d, const char *path, const char *text) {
  if (!desk_press(d, path)) return;
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_type(d, text);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 4);
}

static void play(desk *d) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(d, SES_PLAYING);
  desk_frames(d, 10);
}

static void stop(desk *d) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_frames(d, 10);
  CHECK_INT(ses_play_state(d->ses), SES_EDITING);
}

static void hold(desk *d, spfx_key key, int frames) {
  desk_hold(d, key, true);
  desk_frames(d, frames);
  desk_hold(d, key, false);
}

// Runs to the right and jumps, long enough to land again.
static void run_and_jump(desk *d) {
  desk_hold(d, SPFX_KEY_RIGHT, true);
  desk_frames(d, 12);
  hold(d, SPFX_KEY_SPACE, 40);
  desk_frames(d, 40);
  desk_hold(d, SPFX_KEY_RIGHT, false);
  desk_frames(d, 20);
}

static void check_picture(desk *d, const char *what) {
  char name[64];
  snprintf(name, sizeof(name), "%s-%s", names[look_get_way(d->look)], what);
  CHECK(desk_picture(d, name) > 500);
}

static void story(look_way way) {
  desk d;
  if (!desk_open(&d, names[way], way, LOOK_DARK, 1)) return;
  check_picture(&d, "rest");
  choose_fox(&d);
  const double before = desk_number(&d, JUMP);
  CHECK_NEAR(before, 2.5, 1e-6);
  check_picture(&d, "chosen");

  type_number(&d, control(way), "3.1");
  CHECK_NEAR(desk_number(&d, JUMP), 3.1, 1e-6);
  CHECK(ses_unsaved(d.ses));
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
  CHECK_NEAR(desk_number(&d, JUMP), before, 1e-6);
  desk_key(&d, SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_SHIFT, 'z');
  CHECK_NEAR(desk_number(&d, JUMP), 3.1, 1e-6);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');

  // Letters that don't make a number change nothing.
  type_number(&d, control(way), "high");
  CHECK_NEAR(desk_number(&d, JUMP), before, 1e-6);

  play(&d);
  run_and_jump(&d);
  stop(&d);
  CHECK_NEAR(desk_number(&d, JUMP), before, 1e-6);

  play(&d);
  type_number(&d, control(way), "3.4");
  CHECK_INT(spfx_tune_list(ses_inspector(d.ses), NULL, 0), 1);
  spfx_vec2 middle = {d.look->scene.x + d.look->scene.w / 2, d.look->scene.y + d.look->scene.h / 2};
  desk_click(&d, middle.x, middle.y); // The keyboard goes back to the game.
  run_and_jump(&d);
  check_picture(&d, "playing");
  stop(&d);
  desk_move(&d, middle.x, 60);
  desk_frames(&d, 30);
  check_picture(&d, "tried");
  CHECK_INT(spfx_tune_list(ses_inspector(d.ses), NULL, 0), 1);
  CHECK_NEAR(desk_number(&d, JUMP), before, 1e-6); // The scene is as it was until the value is kept.
  desk_close(&d);
}

TEST(the_story_on_canvas) {
  story(LOOK_CANVAS);
}

TEST(the_story_on_the_workbench) {
  story(LOOK_BENCH);
}

TEST(the_story_on_pages) {
  story(LOOK_PAGES);
}

static void pictures(desk *d, const char *moment) {
  for (int way = 0; way < LOOK_WAYS; way++)
    for (int light = 0; light < 2; light++) {
      look_set_way(d->look, (look_way)way);
      look_set_shade(d->look, light ? LOOK_LIGHT : LOOK_DARK);
      desk_frames(d, 12);
      char what[40];
      snprintf(what, sizeof(what), "%s-%s-2x", light ? "light" : "dark", moment);
      check_picture(d, what);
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
  choose_fox(&d);
  play(&d);
  run_and_jump(&d);
  stop(&d);
  play(&d);
  type_number(&d, control(LOOK_CANVAS), "3.4");
  spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
  run_and_jump(&d);
  pictures(&d, "playing");
  stop(&d);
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
    check_picture(&d, "problem-2x");
    desk_close(&d);
  }
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, sizes[i].name, LOOK_CANVAS, sizes[i].width, sizes[i].height)) return;
    for (int way = 0; way < LOOK_WAYS; way++) {
      look_set_way(d.look, (look_way)way);
      desk_frames(&d, 12);
      choose_fox(&d);
      check_picture(&d, sizes[i].name);
      bring_up(&d, control((look_way)way));
      type_number(&d, control((look_way)way), "3.1");
      CHECK_NEAR(desk_number(&d, JUMP), 3.1, 1e-6);
      desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
      CHECK_NEAR(desk_number(&d, JUMP), 2.5, 1e-6);
      spfx_rect scene = d.look->scene;
      CHECK(scene.w > 280 && scene.h > 200);
    }
    desk_close(&d);
  }
}
