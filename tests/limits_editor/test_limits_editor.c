// The screen at its limits: 5,000 things, a small and a large window, nothing but the keyboard, and
// everything that was tried or is wrong at once.
#include "editor/support.h"

#include <SDL3/SDL.h>

#define CROWD 5000

static bool open_crowd(desk *d, look_way way) {
  if (!desk_open(d, "crowd", way, LOOK_DARK, 1)) return false;
  size_t room = 128 + CROWD * 96, at = 0;
  char *text = look_grow(NULL, room, 1), file[1000];
  at += (size_t)snprintf(text, room, "spfx = \"scene 1\"\nid = \"5d0s5p8q3t1b\"\n");
  for (int i = 1; i <= CROWD; i++)
    at += (size_t)snprintf(text + at, room - at, "\n[entity.1000000%05d] # Stone %d\nname = \"Stone %d\"\n",
                           i, i, i);
  snprintf(file, sizeof(file), "%s/scenes/crowd.scene.toml", d->root);
  bool good = SDL_SaveFile(file, text, at);
  free(text);
  CHECK(good);
  if (!desk_open_again(d)) return false;
  desk_do(d, LOOK_DO_SCENES);
  CHECK(desk_press(d, "all scenes/crowd"));
  desk_settle(d);
  CHECK_INT(desk_things(d), CROWD);
  return true;
}

// Pointing, scrolling, choosing and moving something go through the few rows in view and never through all
// things.
TEST(a_crowd_is_gone_through_only_when_it_changes) {
  static const char *const lists[LOOK_WAYS] = {"outline/Outline", "Outline", "index"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!open_crowd(&d, (look_way)way)) return;
    if (way == LOOK_CANVAS) desk_do(&d, LOOK_DO_LIST);
    desk_frames(&d, 5);
    size_t before = d.look->matches;
    spfx_rect list;
    if (!desk_find(&d, lists[way], &list)) return;
    for (int i = 0; i < 30; i++) desk_move(&d, list.x + 60, list.y + 10 + (float)i * 4);
    for (int i = 0; i < 20; i++) desk_wheel(&d, 0, -3);
    char row[64];
    snprintf(row, sizeof(row), "%s/Stone 1", lists[way]);
    CHECK(!desk_has(&d, row)); // It is scrolled out of view, and not built any more.
    desk_click(&d, list.x + 100, list.y + 60);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    CHECK_INT(d.look->matches, before);
    CHECK(!d.look->filter[0]);
    desk_do(&d, LOOK_DO_FIND);
    desk_type(&d, "stone 4321");
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 5);
    CHECK_STR(desk_chosen(&d), "Stone 4321");
    CHECK(d.look->matches <= before + 12); // Once for each letter, and once for the whole list.
    desk_close(&d);
  }
}

// ---- Windows ----

static bool inside(desk *d, const char *path) {
  spfx_rect r;
  if (!desk_find(d, path, &r)) return false;
  return r.x >= -0.5f && r.y >= -0.5f && r.x + r.w <= (float)d->width + 0.5f &&
         r.y + r.h <= (float)d->height + 0.5f && r.w > 8 && r.h > 8;
}

TEST(small_and_large_windows_keep_every_control) {
  static const int sizes[][2] = {{900, 700}, {2560, 1440}};
  static const char *const names[] = {"small", "large"};
  static const char *const bars[] = {"pill/after", "top", "controls"};
  static const char *const heads[] = {"card/head", "right/head", "page/title"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    for (size_t s = 0; s < LOOK_COUNT(sizes); s++) {
      desk d;
      if (!desk_open_sized(&d, names[s], (look_way)way, sizes[s][0], sizes[s][1])) return;
      desk_select(&d, "Fox");
      desk_do(&d, LOOK_DO_SNAP); // With the size of a step, the bar is at its fullest.
      static const char *const wanted[] = {"more", "snap", "Size of a step"};
      for (size_t i = 0; i < LOOK_COUNT(wanted); i++) {
        char path[96];
        snprintf(path, sizeof(path), "%s/%s", bars[way], wanted[i]);
        if (!inside(&d, path))
          test_fail(__FILE__, __LINE__, "way %d, %s: %s is cut off", way, names[s], path);
      }
      char more[96];
      snprintf(more, sizeof(more), "%s/more", heads[way]);
      CHECK(inside(&d, more));
      CHECK(inside(&d, "scenes"));
      CHECK(d.look->scene.w > 250 && d.look->scene.h > 250);
      char picture[64];
      snprintf(picture, sizeof(picture), "%s-%s", names[s], desk_way_names[way]);
      desk_picture(&d, picture);
      desk_do(&d, LOOK_DO_MENU);
      CHECK(inside(&d, "Menu/Delete")); // The longest menu fits.
      desk_close(&d);
    }
  }
}

// ---- The keyboard alone ----

TEST(a_whole_story_without_a_pointer) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "keys", (look_way)way, LOOK_DARK, 1)) return;
    size_t before = desk_things(&d);
    desk_do(&d, LOOK_DO_FIND);
    desk_type(&d, "low le");
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 4);
    CHECK_STR(desk_chosen(&d), "Low ledge");
    CHECK(!d.look->filter[0]);
    spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
    double x = desk_number(&d, "transform.position");
    desk_do(&d, LOOK_DO_NUDGE);
    desk_key(&d, 0, SPFX_UI_KEY_RIGHT);
    CHECK(desk_number(&d, "transform.position") > x);

    desk_do(&d, LOOK_DO_ADD_PART);
    desk_frames(&d, 30);
    size_t parts = d.look->section_count;
    desk_key(&d, 0, SPFX_UI_KEY_TAB); // From the filter into the list, if there is one.
    desk_key(&d, 0, SPFX_UI_KEY_DOWN);
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 10);
    CHECK(d.look->section_count >= parts);
    CHECK(!desk_has(&d, "components to add"));

    desk_do(&d, LOOK_DO_MENU);
    CHECK(desk_has(&d, "Menu/Rename"));
    for (int i = 0; i < 14; i++) desk_key(&d, 0, SPFX_UI_KEY_DOWN); // To the last line: Delete.
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 4);
    CHECK_INT(desk_things(&d), before - 1);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 0);
    desk_do(&d, LOOK_DO_UNDO);
    CHECK_INT(desk_things(&d), before);
    desk_close(&d);
  }
}

// ---- Everything at once ----

static void try_three(desk *d) {
  static const char *const keys[] = {JUMP, "script.fox.speed", "script.fox.gravity"};
  desk_choose_fox(d);
  desk_play(d);
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  ses_properties(d->ses, all, count);
  for (size_t i = 0; i < count; i++)
    for (size_t k = 0; k < LOOK_COUNT(keys); k++)
      if (!strcmp(all[i].key, keys[k])) {
        double value = 4;
        float small = 4;
        ses_property_set(d->ses, &all[i],
                         all[i].info->kind == SPFX_KIND_F64 ? (void *)&value : (void *)&small, SES_EDIT_DONE);
      }
  free(all);
  desk_stop(d);
  desk_frames(d, 5);
  CHECK_INT(d->look->tried_count, 3);
}

TEST(all_tried_values_are_kept_or_dropped_together) {
  static const char *const keep[LOOK_WAYS] = {"changes/Keep all", "right/head/keep all", "controls/Keep all"};
  static const char *const drop[LOOK_WAYS] = {"changes/Discard all", "right/head/Discard all",
                                              "controls/Discard all"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "tried", (look_way)way, LOOK_DARK, 1)) return;
    try_three(&d);
    double was = desk_number(&d, JUMP);
    if (way == LOOK_CANVAS)
      desk_key(&d, 0, SPFX_UI_KEY_ESCAPE); // What the card shows is kept or dropped there.
    CHECK(desk_press(&d, drop[way]));
    desk_frames(&d, 5);
    desk_select(&d, "Fox");
    CHECK_INT(d.look->tried_count, 0);
    CHECK_NEAR(desk_number(&d, JUMP), was, 1e-6);
    CHECK(!ses_unsaved(d.ses));
    CHECK(!desk_has(&d, keep[way]));
    try_three(&d);
    if (way == LOOK_CANVAS) desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    CHECK(desk_press(&d, keep[way]));
    desk_frames(&d, 5);
    desk_select(&d, "Fox");
    CHECK_INT(d.look->tried_count, 0);
    CHECK_NEAR(desk_number(&d, JUMP), 4, 1e-6);
    CHECK_NEAR(desk_number(&d, "script.fox.speed"), 4, 1e-6);
    CHECK(ses_unsaved(d.ses));
    desk_close(&d);
  }
}

// A thing is shown where it is. What is about a file is said where a person reads it, and nothing opens
// unasked.
TEST(a_problem_is_shown_and_leads_on) {
  SDL_setenv_unsafe("SPFX_EDITOR", "/no/such/program {file}", 1);
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "problem", (look_way)way, LOOK_DARK, 1)) return;
    char file[1000];
    snprintf(file, sizeof(file), "%s/scripts/parallax.luau", d.root);
    static const char broken[] = "\nlocal function (\n";
    SDL_IOStream *out = SDL_IOFromFile(file, "ab");
    CHECK(out && SDL_WriteIO(out, broken, sizeof(broken) - 1) == sizeof(broken) - 1);
    if (out) SDL_CloseIO(out);
    if (!desk_open_again(&d)) return;
    // Where the processor draws the graphics, a note says so, and notes are no problems.
    size_t problems = d.look->trouble_count;
    CHECK_INT(problems, 2);
    bool thing = false, words = false;
    for (size_t i = 0; i < problems; i++) {
      desk_do(&d, LOOK_DO_PROBLEM);
      desk_frames(&d, 15);
      bool said = desk_shows(&d, "Expected the end of the file, got 'local'.");
      thing |= !strcmp(desk_chosen(&d), "Signpost");
      words |= said && desk_has(&d, "go");
      if (way != LOOK_CANVAS || !said) continue;
      desk_picture(&d, "trouble-canvas");
      desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
      CHECK(!desk_has(&d, "trouble"));
    }
    CHECK(thing);
    CHECK(words);
    CHECK_INT(d.look->trouble_count, problems); // No program was asked to open anything.
    for (size_t i = 0; i < problems && !desk_has(&d, "Open parallax.luau, line 29"); i++)
      desk_do(&d, LOOK_DO_PROBLEM);
    CHECK(desk_press(&d, "Open parallax.luau, line 29"));
    desk_check_says(&d, "It couldn't be opened. The problems say why.");
    desk_close(&d);
  }
  SDL_unsetenv_unsafe("SPFX_EDITOR");
}
