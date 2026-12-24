// One and the same story in each arrangement: choose the fox, change how high it jumps, take that back, play,
// try a value while the game runs, stop, and keep or discard it.
#include "support.h"

static void story(look_way way) {
  desk d;
  if (!desk_open(&d, desk_way_names[way], way, LOOK_DARK, 1)) return;
  desk_check_picture(&d, "rest");
  desk_choose_fox(&d);
  const double before = desk_number(&d, JUMP);
  CHECK_NEAR(before, 2.5, 1e-6);
  desk_check_picture(&d, "chosen");

  desk_type_number(&d, desk_jump(way), "3.1");
  CHECK_NEAR(desk_number(&d, JUMP), 3.1, 1e-6);
  CHECK(ses_unsaved(d.ses));
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
  CHECK_NEAR(desk_number(&d, JUMP), before, 1e-6);
  desk_key(&d, SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_SHIFT, 'z');
  CHECK_NEAR(desk_number(&d, JUMP), 3.1, 1e-6);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');

  // Letters that don't make a number change nothing.
  desk_type_number(&d, desk_jump(way), "high");
  CHECK_NEAR(desk_number(&d, JUMP), before, 1e-6);

  desk_play(&d);
  desk_run_and_jump(&d);
  desk_stop(&d);
  CHECK_NEAR(desk_number(&d, JUMP), before, 1e-6);

  desk_play(&d);
  desk_type_number(&d, desk_jump(way), "3.4");
  CHECK_INT(spfx_tune_list(ses_inspector(d.ses), NULL, 0), 1);
  spfx_vec2 middle = {d.look->scene.x + d.look->scene.w / 2, d.look->scene.y + d.look->scene.h / 2};
  desk_click(&d, middle.x, middle.y); // The keyboard goes back to the game.
  desk_run_and_jump(&d);
  desk_check_picture(&d, "playing");
  desk_stop(&d);
  desk_move(&d, middle.x, 60);
  desk_frames(&d, 30);
  desk_check_picture(&d, "tried");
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

TEST(what_was_arranged_is_there_again) {
  look_kept kept = {
      .side = {[LOOK_BENCH] = {250, 400}}, .strip = 222, .card_moved = true, .card_at = {30, 0}};
  look *l = look_create(&(look_desc){.kept = &kept, .way = LOOK_BENCH});
  look_kept now;
  look_get_kept(l, &now);
  CHECK(now.way == LOOK_BENCH && now.card_moved);
  CHECK_NEAR(now.side[LOOK_BENCH][0], 250, 0);
  CHECK_NEAR(now.side[LOOK_BENCH][1], 400, 0);
  CHECK_NEAR(now.strip, 222, 0);
  CHECK_NEAR(now.card_at.x, 30, 0);
  look_destroy(l);
}

TEST(what_makes_no_sense_is_as_it_comes) {
  look *fresh = look_create(&(look_desc){0});
  look_kept usual, now;
  look_get_kept(fresh, &usual);
  look_kept bad = {
      .side = {[LOOK_BENCH] = {NAN, -5}}, .strip = INFINITY, .card_moved = true, .card_at = {NAN, 4}};
  look *l = look_create(&(look_desc){.kept = &bad});
  look_get_kept(l, &now);
  CHECK_NEAR(now.side[LOOK_BENCH][0], usual.side[LOOK_BENCH][0], 0);
  CHECK_NEAR(now.side[LOOK_BENCH][1], usual.side[LOOK_BENCH][1], 0);
  CHECK_NEAR(now.strip, usual.strip, 0);
  CHECK(!now.card_moved);
  look_destroy(l);
  look_destroy(fresh);
}
