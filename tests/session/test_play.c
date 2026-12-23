// Playing: a copy of the scene, its trails, and values changed while it runs.
#include "support.h"

#include <SDL3/SDL.h>
#include <spfx/transform.h>
#include <stdlib.h>

#define MAYFLY_ID "3pm5q1nxw1rn"

static const char PLAYED[] =
    "\n[entity." FOX "]\nname = \"Fox\"\nscript.walker.source = \"@" WALKER " scripts/walker.luau\"\n"
    "script.walker.speed = 3.0\n"
    "\n[entity." TREES "]\nname = \"Mayfly\"\nscript.mayfly.source = \"@" MAYFLY_ID " scripts/mayfly.luau\"\n"
    "\n[entity." ELM "]\nname = \"Stone\"\n"
    "\n[entity." CAMERA "]\nname = \"Camera\"\ntransform.position = [0.0, 0.0, 10.0]\n"
    "camera.projection = \"orthographic\"\ncamera.height = 18.75\n";

static const char MAYFLY[] = "-- spfx:id " MAYFLY_ID "\nlocal fields = spfx.fields({ age = 0 })\n"
                             "local Mayfly = { fields = fields }\n"
                             "function Mayfly.tick(self, dt)\n"
                             "    self.age += dt\n"
                             "    if self.age > 0.5 then self.entity:despawn() end\n"
                             "end\nreturn Mayfly\n";

static void start(rig *r, const char *name) {
  rig_start_with(r, name, PLAYED);
  rig_write(r, "scripts/mayfly.luau", MAYFLY);
  rig_close(r);
  rig_open(r);
  rig_ready(r);
  rig_play(r);
}

static void play(rig *r) {
  CHECK(ses_play_start(r->ses));
  CHECK(ses_play_state(r->ses) != SES_EDITING);
  rig_playing(r);
}

static float running_x(rig *r, const char *name) {
  const spfx_world *world = spfx_app_world(r->app);
  spfx_entity e = spfx_find(world, (spfx_entity){0}, name);
  return e.id ? spfx_transform_get(world, e)->position.x : NAN;
}

TEST(nothing_a_game_does_reaches_the_documents) {
  rig r;
  start(&r, "play-copy");
  CHECK(ses_rename(r.ses, item_of(ELM), "Rock")); // Unsaved changes are played too.
  char *before = scene_text(&r);
  select_only(&r, FOX);
  play(&r);
  CHECK(ses_busy(r.ses));
  CHECK(ses_world(r.ses) == spfx_app_world(r.app));
  CHECK(!isnan(running_x(&r, "Rock")));
  rig_frames(&r, 60);
  CHECK(running_x(&r, "Fox") > 2);
  CHECK_VEC3(local_of(&r, FOX), 0, 0, 0, 0);
  CHECK_STR(only_selected(&r), "Fox"); // The same one, in the game's world.
  // Whatever would change the documents is refused.
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(!ses_undo(r.ses));
  CHECK(!ses_redo(r.ses));
  CHECK(!ses_rename(r.ses, item_of(FOX), "Vixen"));
  CHECK(!ses_create(r.ses, "empty", (ses_item){0}, NULL));
  CHECK(!ses_move_item(r.ses, item_of(FOX), item_of(ELM), (ses_item){0}));
  CHECK(!ses_delete_selection(r.ses));
  CHECK(!ses_duplicate_selection(r.ses));
  CHECK(!ses_add_component(r.ses, "light"));
  CHECK(!ses_remove_component(r.ses, SPFX_TYPE_TRANSFORM));
  CHECK(!ses_open_scene(r.ses, id_of(SECOND)));
  ses_view_nudge(r.ses, 1, 0, false);
  spfx_vec2 fox = {0};
  CHECK(ses_view_to_pixel(r.ses, SPFX_VEC3(running_x(&r, "Fox"), 0, 0), &fox));
  drag(&r, fox.x, fox.y, fox.x + 100, fox.y);
  char *during = scene_text(&r);
  CHECK_STR(during, before);
  select_only(&r, FOX);
  ses_play_stop(r.ses);
  CHECK_INT(ses_play_state(r.ses), SES_EDITING);
  CHECK(ses_world(r.ses) == r.ses->edit);
  CHECK_STR(only_selected(&r), "Fox");
  rig_frames(&r, 5);
  CHECK_INT(spfx_current_scene(r.app).value, 0);
  char *after = scene_text(&r);
  CHECK_STR(after, before);
  CHECK_FRESH(&r, "playing");
  CHECK_STR(ses_undo_label(r.ses), "Rename Stone");
  CHECK(ses_undo(r.ses));
  free(after);
  free(during);
  free(before);
  rig_end(&r);
}

TEST(play_stop_and_undo_in_any_order) {
  rig r;
  start(&r, "play-order");
  ses_play_stop(r.ses);
  ses_play_stop(r.ses); // Once more does nothing.
  ses_play_pause(r.ses, true);
  ses_play_step(r.ses);
  CHECK_INT(ses_play_state(r.ses), SES_EDITING);
  select_only(&r, FOX);
  for (int round = 0; round < 6; round++) {
    char *before = scene_text(&r);
    // A drag that is still going on becomes part of what is played.
    press(&r, 400, 300);
    move(&r, 432, 300);
    CHECK(ses_play_start(r.ses));
    CHECK(ses_play_start(r.ses)); // It is on already.
    CHECK(!spfx_doc_step_open(r.ses->store));
    rig_frames(&r, round); // Stopped while it starts, too.
    if (round == 5) play(&r);
    ses_play_stop(r.ses);
    if (round & 1) rig_frames(&r, 3);
    if (ses_undo_label(r.ses) && !strncmp(ses_undo_label(r.ses), "Move ", 5)) CHECK(ses_undo(r.ses));
    char *after = scene_text(&r);
    CHECK_STR(after, before);
    free(after);
    free(before);
  }
  play(&r); // Straight after a stop, the new game still starts from the scene.
  rig_frames(&r, 10);
  ses_play_stop(r.ses);
  play(&r);
  CHECK(running_x(&r, "Fox") < 0.5f);
  rig_end(&r); // Closing while playing.
}

TEST(pausing_and_stepping) {
  rig r;
  start(&r, "play-pause");
  play(&r);
  rig_frames(&r, 10);
  ses_play_pause(r.ses, true);
  CHECK_INT(ses_play_state(r.ses), SES_PAUSED);
  rig_frames(&r, 2);
  float x = running_x(&r, "Fox");
  rig_frames(&r, 10);
  CHECK_NEAR(running_x(&r, "Fox"), x, 0);
  ses_play_step(r.ses);
  rig_frames(&r, 3);
  CHECK_NEAR(running_x(&r, "Fox"), x + 3.0f / 60, 1e-4); // One tick.
  ses_play_pause(r.ses, false);
  rig_frames(&r, 10);
  CHECK(running_x(&r, "Fox") > x + 0.2f);
  ses_play_step(r.ses); // From a running game it pauses first.
  CHECK_INT(ses_play_state(r.ses), SES_PAUSED);
  ses_play_stop(r.ses);
  play(&r); // The next game isn't paused.
  x = running_x(&r, "Fox");
  rig_frames(&r, 10);
  CHECK(running_x(&r, "Fox") > x);
  rig_end(&r);
}

TEST(a_selected_thing_can_vanish_in_the_game) {
  rig r;
  start(&r, "play-vanish");
  select_only(&r, TREES);
  select_also(&r, FOX);
  play(&r);
  uint64_t version = ses_outline_version(r.ses);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2);
  ses_set_hovered(r.ses, item_of(TREES));
  rig_frames(&r, 60);
  CHECK(isnan(running_x(&r, "Mayfly")));
  CHECK_INT(ses_selection(r.ses, NULL, 0), 1);
  CHECK_INT(ses_hovered(r.ses).entity.id, 0);
  CHECK(ses_outline_version(r.ses) != version);
  ses_row row;
  CHECK(!ses_row_of(r.ses, item_of(TREES), &row));
  ses_play_stop(r.ses);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2); // Both are still in the scene.
  rig_end(&r);
}

TEST(what_the_game_makes_is_there_only_while_it_runs) {
  rig r;
  start(&r, "play-made");
  play(&r);
  spfx_world *world = spfx_app_world(r.app);
  spfx_entity made = spfx_spawn(world, &(spfx_spawn_desc){.name = "Spark"});
  rig_frames(&r, 1);
  ses_item spark = {.entity = made};
  ses_row row;
  CHECK(ses_row_of(r.ses, spark, &row));
  CHECK_STR(row.name, "Spark");
  CHECK_INT(row.item.id.value, 0);
  ses_select_item(r.ses, spark, SES_SELECT_ONLY);
  select_also(&r, FOX);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2);
  ses_play_stop(r.ses);
  CHECK_STR(only_selected(&r), "Fox");
  CHECK(!ses_row_of(r.ses, spark, &row)); // Its handle means nothing in the edited world.
  ses_select_item(r.ses, spark, SES_SELECT_ONLY);
  CHECK_STR(only_selected(&r), "(none)");
  rig_end(&r);
}

// ---- Tuning ----

static double shown_number(rig *r, const spfx_property *p) {
  const void *value = ses_property_get(r->ses, p, NULL);
  double out = -1;
  float small = 0;
  if (value && p->info->kind == SPFX_KIND_F64) memcpy(&out, value, sizeof(out));
  if (value && p->info->kind == SPFX_KIND_F32) {
    memcpy(&small, value, sizeof(small));
    out = (double)small;
  }
  return out;
}

static bool set_number(rig *r, const spfx_property *p, double value, ses_edit edit) {
  float small = (float)value;
  return ses_property_set(r->ses, p, p->info->kind == SPFX_KIND_F64 ? (const void *)&value : &small, edit);
}

TEST(values_changed_in_the_game_are_kept_or_discarded) {
  rig r;
  start(&r, "tune");
  char *before = scene_text(&r);
  select_only(&r, FOX);
  play(&r);
  spfx_property p;
  size_t index = 99;
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_NEAR(shown_number(&r, &p), 3, 0);
  CHECK_INT(ses_property_tuned(r.ses, &p, &index, 1), 0);
  CHECK(set_number(&r, &p, 5, SES_EDIT_LIVE));
  CHECK(set_number(&r, &p, 10, SES_EDIT_LIVE));
  CHECK_NEAR(shown_number(&r, &p), 10, 0);
  CHECK(ses_property_set(r.ses, &p, NULL, SES_EDIT_CANCEL));
  CHECK_NEAR(shown_number(&r, &p), 3, 0);
  CHECK_INT(ses_property_tuned(r.ses, &p, &index, 1), 0);
  CHECK(set_number(&r, &p, 12, SES_EDIT_DONE));
  float x = running_x(&r, "Fox");
  rig_frames(&r, 30);
  CHECK(running_x(&r, "Fox") > x + 5); // It acts at once.
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_INT(ses_property_tuned(r.ses, &p, &index, 1), 1);
  CHECK_INT(index, 0);
  CHECK_INT(spfx_tune_list(ses_inspector(r.ses), NULL, 0), 1);
  char *during = scene_text(&r);
  CHECK_STR(during, before);
  free(during);

  ses_tune_discard(r.ses, 0);
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_NEAR(shown_number(&r, &p), 3, 0);
  CHECK(set_number(&r, &p, 8, SES_EDIT_DONE));
  ses_play_stop(r.ses);
  CHECK_INT(spfx_tune_list(ses_inspector(r.ses), NULL, 0), 1); // Still there after the game.
  during = scene_text(&r);
  CHECK_STR(during, before);
  free(during);
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_NEAR(shown_number(&r, &p), 3, 0);
  CHECK(ses_tune_keep(r.ses, SPFX_TUNED_ALL));
  CHECK_INT(spfx_tune_list(ses_inspector(r.ses), NULL, 0), 0);
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_NEAR(shown_number(&r, &p), 8, 0);
  char label[64];
  snprintf(label, sizeof(label), "Keep %s", p.label);
  CHECK_UNDO(&r, before, label);
  free(before);
  rig_end(&r);
}

// ---- A value typed by hand replaces a tuned one ----

static size_t waiting(rig *r) {
  return spfx_tune_list(ses_inspector(r->ses), NULL, 0);
}

// Tunes the fox's speed in a game of its own and leaves it undecided.
static void tune_in_a_game(rig *r, double value) {
  spfx_property p;
  play(r);
  CHECK(property_of(r, "script.walker.speed", &p));
  CHECK(set_number(r, &p, value, SES_EDIT_DONE));
  ses_play_stop(r->ses);
  rig_frames(r, 2);
  CHECK_INT(waiting(r), 1);
}

TEST(a_value_typed_by_hand_replaces_the_tuned_one) {
  rig r;
  start(&r, "tune-typed");
  select_only(&r, FOX);
  spfx_property p, other;
  tune_in_a_game(&r, 12);
  // Another property, and a change that is given up, leave it waiting.
  CHECK(property_of(&r, "transform.position", &other));
  CHECK(ses_property_set(r.ses, &other, &SPFX_VEC3(1, 0, 0), SES_EDIT_DONE));
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK(set_number(&r, &p, 7, SES_EDIT_LIVE));
  CHECK(ses_property_set(r.ses, &p, NULL, SES_EDIT_CANCEL));
  CHECK_INT(waiting(&r), 1);
  CHECK(set_number(&r, &p, 5, SES_EDIT_DONE));
  CHECK_INT(waiting(&r), 0);
  play(&r);
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_NEAR(shown_number(&r, &p), 5, 0);
  ses_play_stop(r.ses);
  tune_in_a_game(&r, 9);
  CHECK(ses_undo(r.ses)); // The typed 5 goes back.
  CHECK_INT(waiting(&r), 0);
  tune_in_a_game(&r, 9);
  CHECK(ses_redo(r.ses));
  CHECK_INT(waiting(&r), 0);
  tune_in_a_game(&r, 9);
  CHECK(ses_save(r.ses)); // And a file changed by another program.
  char *text = scene_text(&r), changed[4096];
  char *speed = strstr(text, "script.walker.speed = 5.0");
  CHECK(speed != NULL);
  if (speed) {
    snprintf(changed, sizeof(changed), "%.*sscript.walker.speed = 6.0%s", (int)(speed - text), text,
             speed + strlen("script.walker.speed = 5.0"));
    rig_write(&r, "scenes/one.scene.toml", changed);
    for (Uint64 end = SDL_GetTicks() + 20000; waiting(&r) && SDL_GetTicks() < end; SDL_Delay(5))
      ses_update(r.ses, 0.01f);
  }
  CHECK_INT(waiting(&r), 0);
  free(text);
  rig_end(&r);
}

TEST(keeping_a_value_in_the_game_asks_for_no_restart) {
  rig r;
  start(&r, "keep-playing");
  select_only(&r, FOX);
  play(&r);
  spfx_property p;
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK(set_number(&r, &p, 12, SES_EDIT_DONE));
  CHECK(ses_tune_keep(r.ses, SPFX_TUNED_ALL));
  // Long enough for the scene to be cooked again and for the app to notice.
  for (Uint64 end = SDL_GetTicks() + 3000; SDL_GetTicks() < end; SDL_Delay(5)) rig_frames(&r, 1);
  CHECK_INT(problems_with(&r, "changed while the game is running", NULL), 0);
  rig_end(&r);
}

// ---- Trails ----

static void push(rig *r, const spfx_entity *things, int count) {
  for (int i = 0; i < count; i++)
    if (things[i].id) spfx_transform_edit(spfx_app_world(r->app), things[i])->position.x += 0.5f;
}

static size_t trail_length(rig *r, spfx_entity thing) {
  ses_select_item(r->ses, (ses_item){.entity = thing}, SES_SELECT_ONLY);
  return ses_view_trail(r->ses, 0, NULL, 0);
}

TEST(things_made_late_in_a_game_still_get_a_trail) {
  rig r;
  start(&r, "trail-late");
  play(&r);
  spfx_world *world = spfx_app_world(r.app);
  static spfx_entity bullet[1100];
  for (int i = 0; i < 1100; i++) bullet[i] = spfx_spawn(world, &(spfx_spawn_desc){.name = "Bullet"});
  rig_frames(&r, 2);
  push(&r, bullet, 1100);
  rig_frames(&r, 2);
  for (int i = 0; i < 1100; i++) spfx_despawn(world, bullet[i]);
  rig_frames(&r, 2);
  spfx_entity boss = spfx_spawn(world, &(spfx_spawn_desc){.name = "Boss"});
  for (int i = 0; i < 30; i++) {
    push(&r, &boss, 1);
    rig_frames(&r, 1);
  }
  CHECK(trail_length(&r, boss) > 20);
  rig_end(&r);
}

TEST(trails_stay_with_their_things_in_a_crowd) {
  rig r;
  start(&r, "trail-crowd");
  play(&r);
  spfx_world *world = spfx_app_world(r.app);
  static spfx_entity thing[1500];
  for (int i = 0; i < 1500; i++) thing[i] = spfx_spawn(world, &(spfx_spawn_desc){.name = "Sheep"});
  rig_frames(&r, 2);
  for (int i = 0; i < 20; i++) {
    push(&r, thing, 1500);
    rig_frames(&r, 1);
    if (i == 10) { // What comes and goes early in the tree changes the place of everything after it.
      spfx_despawn(world, thing[0]);
      thing[0] = (spfx_entity){0};
      spfx_spawn(world, &(spfx_spawn_desc){.name = "Lamb"});
    }
  }
  size_t length = trail_length(&r, thing[1]);
  CHECK(length >= 18);
  CHECK_INT(trail_length(&r, thing[900]), length);
  CHECK_INT(trail_length(&r, thing[1499]), 0); // There is no room for all of them.
  rig_end(&r);
}

TEST(trails_show_this_play_and_the_last) {
  rig r;
  start(&r, "trail");
  static spfx_vec2 now[SES_TRAIL_POINTS], last[SES_TRAIL_POINTS];
  select_only(&r, FOX);
  CHECK_INT(ses_view_trail(r.ses, 0, now, SES_TRAIL_POINTS), 0);
  play(&r);
  rig_frames(&r, 60);
  size_t count = ses_view_trail(r.ses, 0, now, SES_TRAIL_POINTS);
  CHECK(count > 50);
  for (size_t i = 1; i < count && i < SES_TRAIL_POINTS; i++) CHECK(now[i].x > now[i - 1].x);
  select_only(&r, ELM);
  CHECK_INT(ses_view_trail(r.ses, 0, now, SES_TRAIL_POINTS), 0); // It never moved.
  select_only(&r, FOX);
  ses_play_stop(r.ses);
  CHECK_INT(ses_view_trail(r.ses, 0, now, SES_TRAIL_POINTS),
            count); // It stays, seen through the editor's camera.
  spfx_vec2 origin = {0};
  CHECK(ses_view_to_pixel(r.ses, SPFX_VEC3(0, 0, 0), &origin));
  CHECK_NEAR(now[0].x, origin.x, 10);
  CHECK_NEAR(now[0].y, origin.y, 0.1);
  play(&r);
  rig_frames(&r, 10);
  CHECK_INT(ses_view_trail(r.ses, 1, last, SES_TRAIL_POINTS), count);
  CHECK(ses_view_trail(r.ses, 0, now, SES_TRAIL_POINTS) < count);
  CHECK_INT(ses_view_trail(r.ses, 2, now, SES_TRAIL_POINTS), 0);
  CHECK_INT(ses_view_trail(r.ses, -1, now, SES_TRAIL_POINTS), 0);
  rig_frames(&r, 600); // Only the last four seconds.
  count = ses_view_trail(r.ses, 0, now, SES_TRAIL_POINTS);
  CHECK(count >= 235 && count <= 245);
  rig_end(&r);
}

// ---- An app that draws only when asked to ----

typedef struct editor { // As the real one does it: the session is updated once for each picture.
  ses_session *ses;
  int frames;
} editor;

static void editor_frame(spfx_app *app, void *state, float dt) {
  (void)app;
  editor *e = *(editor **)state;
  if (e->ses) ses_update(e->ses, dt);
  e->frames++;
}

static int frames_of(rig *r, editor *e, int updates) {
  int before = e->frames;
  for (int i = 0; i < updates; i++) spfx_app_update(r->app, 1.0 / 60);
  return e->frames - before;
}

TEST(pictures_go_on_while_the_game_runs_and_rest_otherwise) {
  rig r;
  rig_start(&r, "on-demand"); // Nothing in this scene moves by itself.
  editor e = {.ses = r.ses};
  editor *state = &e;
  r.app = spfx_app_create(&(spfx_app_desc){.assets = ses_assets(r.ses),
                                           .scene = "",
                                           .diag = ses_diag(r.ses),
                                           .user = &state,
                                           .frame = editor_frame,
                                           .manual_views = true,
                                           .on_demand = true,
                                           .headless = true,
                                           .workers = -1});
  CHECK(r.app != NULL && ses_attach(r.ses, r.app));
  frames_of(&r, &e, 50);
  CHECK_INT(frames_of(&r, &e, 50), 0); // Editing, with nobody doing anything.
  CHECK(ses_rename(r.ses, item_of(FOX), "Vixen"));
  CHECK(frames_of(&r, &e, 5) >= 1);
  frames_of(&r, &e, 50);
  CHECK_INT(frames_of(&r, &e, 50), 0);
  ses_pointer p = at_pixel(400, 300);
  p.command = true;
  ses_view_scroll(r.ses, &p, SPFX_VEC2(0, 200), 0); // A zoom that glides needs every picture until it's done.
  spfx_app_redraw(r.app);
  frames_of(&r, &e, 60);
  CHECK(!ses_busy(r.ses));
  CHECK_NEAR(ses_view_zoom(r.ses), 2, 0.02);
  CHECK(ses_play_start(r.ses));
  spfx_app_redraw(r.app);
  for (Uint64 end = SDL_GetTicks() + 20000; ses_play_state(r.ses) != SES_PLAYING && SDL_GetTicks() < end;) {
    frames_of(&r, &e, 1);
    SDL_Delay(1);
  }
  CHECK_INT(ses_play_state(r.ses), SES_PLAYING);
  CHECK_INT(frames_of(&r, &e, 50), 50);
  ses_play_stop(r.ses);
  frames_of(&r, &e, 50);
  CHECK_INT(frames_of(&r, &e, 50), 0);
  e.ses = NULL;
  rig_end(&r);
}

// ---- When it can't play ----

TEST(without_an_app_or_a_good_scene_it_says_why) {
  rig r;
  rig_start(&r, "play-none");
  CHECK(!ses_play_start(r.ses));
  CHECK_INT(ses_play_state(r.ses), SES_EDITING);
  CHECK_INT(problems_with(&r, "nothing to play", NULL), 1);
  CHECK(!ses_attach(r.ses, NULL));
  rig_play(&r);
  CHECK(!ses_attach(r.ses, r.app)); // Only once.
  rig_end(&r);
}

TEST(a_scene_that_cannot_be_read_does_not_start) {
  rig r;
  rig_start_with(&r, "play-broken", "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = [\n");
  CHECK_INT(ses_scene(r.ses).value, id_of(SCENE).value);
  rig_play(&r);
  CHECK(ses_play_start(r.ses)); // Only loading tells.
  for (Uint64 end = SDL_GetTicks() + 20000; ses_play_state(r.ses) == SES_STARTING && SDL_GetTicks() < end;
       SDL_Delay(1))
    rig_frames(&r, 1);
  CHECK_INT(ses_play_state(r.ses), SES_EDITING);
  CHECK_INT(problems_with(&r, "could not be started", NULL), 1);
  CHECK(problems_with(&r, "can't be read", NULL) >= 1);
  rig_end(&r);
}
