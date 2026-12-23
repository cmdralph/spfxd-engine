// Going through the problems, and where the strip leads.
#include "helpers.h"
#include "ui/internal.h"

#include <SDL3/SDL.h>

// A problem that leads nowhere: its file isn't in the project.
static void lost(desk *d, const char *text) {
  say(d, SPFX_ERROR, text, text, 0);
}

static void next(desk *d) {
  desk_do(d, LOOK_DO_PROBLEM);
  desk_frames(d, 4);
}

static void press_first_row(desk *d) {
  spfx_ui_focus(d->look->ui, spfx_ui_find(d->look->ui, d->look->screen, "strip/lines"));
  desk_frames(d, 4);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 4);
}

TEST(a_problem_without_a_way_there_has_no_link) {
  desk d;
  if (!desk_open(&d, "nowhere", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  char file[1000];
  snprintf(file, sizeof(file), "%s/art/coin.png", d.root);
  CHECK(SDL_SaveFile(file, "no picture", 10));
  if (!desk_open_again(&d)) return;
  desk_settle(&d);
  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "coin.png")); // Where it is, but nothing here opens a picture.
  CHECK(!desk_has(&d, "lines/Open coin.png"));
  CHECK(!desk_has(&d, "scene/notice"));
  press_first_row(&d);
  CHECK(!desk_has(&d, "scene/notice")); // Nor does the keyboard try to.
  desk_close(&d);
}

// Reported by the running game, so it stays when the thing goes.
TEST(a_problem_of_a_deleted_thing_leads_nowhere) {
  desk d;
  if (!desk_open(&d, "gone", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_play(&d);
  spfx_diag_sink sink = ses_diag(d.ses);
  sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                  .code = "script.broke",
                                  .message = "The well ran dry.",
                                  .entity = desk_item(&d, "Well").entity});
  desk_stop(&d);
  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "The well ran dry."));
  CHECK(desk_has(&d, "lines/Show Well"));
  desk_select(&d, "Well");
  size_t things = desk_things(&d);
  CHECK(ses_delete_selection(d.ses));
  redraw(&d);
  CHECK(desk_shows(&d, "The well ran dry."));
  CHECK(!desk_has(&d, "lines/Show Well"));
  press_first_row(&d);
  CHECK(!desk_has(&d, "scene/notice"));
  CHECK_STR(desk_chosen(&d), "");
  CHECK_INT(desk_things(&d), things - 1);
  desk_close(&d);
}

TEST(the_next_problem_is_the_next_one_after_one_was_solved) {
  for (look_way way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "solved", way, LOOK_LIGHT, 1)) return;
    lost(&d, "Problem B.");
    lost(&d, "Problem C.");
    redraw(&d);
    CHECK_INT(d.look->trouble_count, 3);
    next(&d);
    CHECK_STR(desk_chosen(&d), "Signpost");
    CHECK(ses_delete_selection(d.ses)); // And its problem with it.
    redraw(&d);
    CHECK_INT(d.look->trouble_count, 2);
    static const char *const order[] = {"Problem B.", "Problem C.", "Problem B."};
    for (int i = 0; i < 3; i++) {
      next(&d);
      CHECK(d.look->problem_at < d.look->problem_count);
      CHECK_STR(d.look->problems[d.look->problem_at].what, order[i]);
    }
    desk_close(&d);
  }
}

// The one that is solved isn't the first, so going on isn't beginning again.
TEST(the_problem_after_a_solved_one_in_the_middle_is_next) {
  desk d;
  if (!desk_open(&d, "middle", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  // A second thing that points at something that isn't there.
  char file[1000];
  snprintf(file, sizeof(file), "%s/scenes/dusk.scene.toml", d.root);
  char *scene = SDL_LoadFile(file, NULL), *part = scene ? strstr(scene, ":mesh/well ") : NULL;
  CHECK(part != NULL);
  if (part) memcpy(part, ":mesh/wall ", 11);
  CHECK(scene && SDL_SaveFile(file, scene, strlen(scene)));
  SDL_free(scene);
  if (!desk_open_again(&d)) return;
  lost(&d, "Problem C.");
  redraw(&d);
  CHECK_INT(d.look->trouble_count, 3);
  next(&d);
  CHECK(desk_chosen(&d)[0] != 0);
  next(&d);
  CHECK(desk_chosen(&d)[0] != 0);
  CHECK(ses_delete_selection(d.ses));
  redraw(&d);
  CHECK_INT(d.look->trouble_count, 2);
  next(&d);
  CHECK(d.look->problem_at < d.look->problem_count);
  CHECK_STR(d.look->problems[d.look->problem_at].what, "Problem C.");
  desk_close(&d);
}

// The scene's file is another one from now on: the first `from` in it became `to`.
static void change_scene(desk *d, const char *from, const char *to) {
  char file[1000];
  snprintf(file, sizeof(file), "%s/scenes/dusk.scene.toml", d->root);
  char *scene = SDL_LoadFile(file, NULL), *at = scene ? strstr(scene, from) : NULL;
  CHECK(at != NULL);
  if (at) {
    size_t size = strlen(scene) + strlen(to) + 1;
    char *text = SDL_malloc(size);
    snprintf(text, size, "%.*s%s%s", (int)(at - scene), scene, to, at + strlen(from));
    CHECK(SDL_SaveFile(file, text, strlen(text)));
    SDL_free(text);
  }
  SDL_free(scene);
}

// A thing with two problems takes both of them along. The next one is what came after them, and not the first
// of the list again.
TEST(the_next_problem_is_right_when_several_go_at_once) {
  desk d;
  if (!desk_open(&d, "at-once", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  change_scene(&d, "name = \"Lantern\"\n", "name = \"Lantern\"\nlight.colour = 3\nlight.rnge = 3\n");
  if (!desk_open_again(&d)) return;
  lost(&d, "Problem C.");
  redraw(&d);
  CHECK_INT(d.look->trouble_count, 4);
  for (int i = 0; i < 5 && strcmp(desk_chosen(&d), "Lantern") != 0; i++) next(&d);
  next(&d); // To its second one, so that one before it goes too.
  CHECK_STR(desk_chosen(&d), "Lantern");
  CHECK_INT(d.look->problem_at, 2);
  CHECK(ses_delete_selection(d.ses));
  redraw(&d);
  CHECK_INT(d.look->trouble_count, 2);
  next(&d);
  CHECK(d.look->problem_at < d.look->problem_count);
  CHECK_STR(d.look->problems[d.look->problem_at].what, "Problem C.");
  desk_close(&d);
}

TEST(the_closed_strip_says_what_is_wrong_with_what_was_gone_to) {
  desk d;
  if (!desk_open(&d, "closed", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  char sign[300];
  snprintf(sign, sizeof(sign), "%s", d.look->problems[0].what);
  lost(&d, "Problem B.");
  redraw(&d);
  CHECK(desk_shows(&d, "Problem B."));
  next(&d);
  CHECK_STR(desk_chosen(&d), "Signpost");
  CHECK(!d.look->strip_open);
  CHECK(desk_shows(&d, sign));
  CHECK(!desk_shows(&d, "Problem B."));
  CHECK(desk_has(&d, "latest/fix")); // The way out of this one.
  lost(&d, "Problem C.");            // What is new comes first.
  redraw(&d);
  CHECK(desk_shows(&d, "Problem C."));
  next(&d); // Problem B, then C, then the sign's again.
  CHECK(d.look->strip_open);
  CHECK_STR(desk_chosen(&d), ""); // Nothing in the scene is wrong with this one.
  CHECK(desk_press(&d, "strip/latest"));
  next(&d);
  next(&d);
  CHECK_STR(desk_chosen(&d), "Signpost");
  if (d.look->strip_open) CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, sign));
  desk_select(&d, "Fox"); // About something else, so the newest one is as good as any.
  CHECK(!desk_shows(&d, sign));
  CHECK(desk_shows(&d, "Problem C."));
  desk_close(&d);
}

// "Expected the end of the file" doesn't say of which one, and its place was only in the open list.
TEST(the_closed_strip_says_where_it_is_and_leads_there) {
  desk d;
  if (!desk_open_sized(&d, "strip-place", LOOK_BENCH, 900, 700)) return;
  spfx_rect what, place, fix, row;
  if (desk_find(&d, "latest/what", &what) && desk_find(&d, "latest/place/go", &place) &&
      desk_find(&d, "latest/fix", &fix) && desk_find(&d, "strip/latest", &row)) {
    CHECK(what.x + what.w <= place.x && place.x + place.w <= fix.x && fix.x + fix.w <= row.x + row.w);
  }
  CHECK(desk_shows(&d, "Show Signpost"));
  CHECK(desk_press(&d, "latest/place/go"));
  desk_frames(&d, 4);
  CHECK_STR(desk_chosen(&d), "Signpost");
  CHECK(!d.look->strip_open); // The rest of the line opens it.
  lost(&d, "Problem B.");
  redraw(&d);
  CHECK(desk_shows(&d, "Problem B.") && !desk_has(&d, "latest/place/go")); // Nothing leads there.
  desk_close(&d);
}

TEST(the_only_problem_is_brought_back_into_view_each_time) {
  desk d;
  if (!desk_open(&d, "again", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Signpost");
  CHECK(ses_delete_selection(d.ses));
  lost(&d, "The only one.");
  char text[32];
  for (int i = 0; i < 200; i++) {
    snprintf(text, sizeof(text), "Line %d", i);
    print(&d, text);
  }
  redraw(&d);
  CHECK_INT(d.look->trouble_count, 1);
  next(&d);
  CHECK(d.look->strip_open);
  desk_frames(&d, 10);
  for (int round = 0; round < 2; round++) {
    CHECK(desk_shows(&d, "The only one."));
    spfx_rect lines = rect(&d, "strip/lines");
    desk_move(&d, lines.x + lines.w / 2, lines.y + lines.h / 2);
    for (int i = 0; i < 10; i++) desk_wheel(&d, 0, -10);
    desk_frames(&d, 30);
    CHECK(!desk_has(&d, "lines/The only one."));
    next(&d);
    desk_frames(&d, 30);
  }
  desk_close(&d);
}

// Beside the words of a line in the open strip, where only its ground is.
static spfx_rect beside(desk *d, const char *line) {
  spfx_rect words = rect(d, line);
  return (spfx_rect){words.x + words.w + 40, words.y, 100, words.h};
}

static void choose_the_fox(desk *d) {
  desk_select(d, "Fox");
}

// Two lines that were in view all the time look as before while one goes from the first to the second, unless
// it is said which of them it is about.
TEST(the_line_that_was_gone_to_stands_out) {
  desk d;
  if (!desk_open(&d, "stands-out", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  char sign[300];
  snprintf(sign, sizeof(sign), "lines/%s", d.look->problems[0].what);
  lost(&d, "Problem B.");
  lost(&d, "Problem C.");
  redraw(&d);
  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  spfx_rect first = beside(&d, sign), b = beside(&d, "lines/Problem B."), c = beside(&d, "lines/Problem C.");
  spfx_rect todo = {first.x + 400, first.y + 22, 100, first.h}; // Its second row, behind the button there.
  CHECK(desk_changed_by(&d, first, next) > 0.9f);
  CHECK_STR(desk_chosen(&d), "Signpost");
  CHECK(desk_changed_by(&d, todo, choose_the_fox) > 0.9f); // Both rows, for as long as the thing is chosen.
  CHECK(desk_changed_by(&d, b, next) > 0.9f);
  CHECK(desk_changed_by(&d, b, next) > 0.9f); // On to the next one.
  CHECK(desk_changed_by(&d, c, next) > 0.9f); // And around to the first.
  desk_close(&d);
}

TEST(unfolding_the_tried_values_leaves_the_strip_closed) {
  desk d;
  if (!desk_open(&d, "unfold", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  desk_play(&d);
  static const char *const keys[] = {"Speed", "Acceleration", "Braking"};
  for (int i = 0; i < 3; i++) {
    char path[64];
    snprintf(path, sizeof(path), "%s/value/%s", keys[i], keys[i]);
    desk_type_number(&d, path, "9");
  }
  desk_stop(&d);
  ses_select_none(d.ses);
  redraw(&d);
  CHECK_INT(d.look->tried_count, 3);
  CHECK(desk_press(&d, "changes/open"));
  desk_frames(&d, 4);
  CHECK(desk_has(&d, "changes/change"));
  look_set_way(d.look, LOOK_BENCH);
  redraw(&d);
  CHECK(!desk_has(&d, "strip/lines"));
  desk_close(&d);
}

TEST(a_note_that_nobody_printed_is_a_sentence_with_its_hint) {
  desk d;
  if (!desk_open(&d, "note", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  char from[1000], to[1000];
  snprintf(from, sizeof(from), "%s/art/coin.png", d.root);
  snprintf(to, sizeof(to), "%s/art/gold.png", d.root);
  CHECK(SDL_RenamePath(from, to)); // As in the file manager.
  if (!desk_open_again(&d)) return;
  desk_settle(&d);
  bool found = false;
  for (size_t i = 0; i < d.look->problem_count; i++)
    found |= !strcmp(d.look->problems[i].where ? d.look->problems[i].where : "", "gold.png");
  CHECK(found);
  CHECK_INT(d.look->printed_count, 0);
  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "1 problem")); // The signpost's, and no printed line.
  CHECK(desk_shows(&d, "Saving moves its settings file too."));
  // A triangle, in whatever colour, would say that something is wrong. The signpost's is above it.
  spfx_ui_id first = spfx_ui_find(d.look->ui, d.look->screen, "lines/sign");
  const ui_node *sign = ui_find_node(d.look->ui, first.id, NULL);
  CHECK(sign && sign->decl.box.icon == SPFX_UI_ICON_PROBLEM);
  desk_select(&d, "Signpost");
  CHECK(ses_delete_selection(d.ses));
  redraw(&d);
  first = spfx_ui_find(d.look->ui, d.look->screen, "lines/sign");
  sign = ui_find_node(d.look->ui, first.id, NULL);
  CHECK(sign && sign->decl.box.icon == SPFX_UI_ICON_INFO);
  CHECK(desk_press(&d, "latest/clear"));
  desk_frames(&d, 4);
  CHECK(!desk_shows(&d, "Saving moves its settings file too."));
  CHECK(!desk_has(&d, "latest/clear"));
  desk_close(&d);
}

// A computer without a graphics card, or without fonts for every script. No script printed that.
TEST(a_note_about_the_computer_is_no_printed_line) {
  desk d;
  if (!desk_open(&d, "computer", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Signpost");
  CHECK(ses_delete_selection(d.ses));
  spfx_diag_sink sink = ses_diag(d.ses);
  sink.fn(sink.user, &(spfx_diag){.severity = SPFX_NOTE,
                                  .code = "gfx.software-driver",
                                  .message = "The processor draws the graphics, which is slow.",
                                  .hint = "Install the driver."});
  redraw(&d);
  CHECK(desk_shows(&d, "No problems"));
  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "No problems"));
  CHECK(desk_shows(&d, "The processor draws the graphics, which is slow."));
  CHECK(desk_shows(&d, "Install the driver."));
  CHECK(!desk_has(&d, "latest/clear"));
  // It is as true after two plays, and stands under what they printed.
  for (int i = 0; i < 2; i++) {
    desk_play(&d);
    print(&d, "from a play");
    desk_stop(&d);
  }
  desk_frames(&d, 10);
  CHECK(desk_shows(&d, "2 printed lines"));
  CHECK(rect(&d, "lines/hint").y > rect(&d, "lines/played").y);
  CHECK(desk_press(&d, "latest/clear"));
  desk_frames(&d, 4);
  CHECK(!desk_has(&d, "lines/played"));
  CHECK(!desk_has(&d, "latest/clear"));
  CHECK(desk_shows(&d, "The processor draws the graphics, which is slow."));
  desk_close(&d);
}
