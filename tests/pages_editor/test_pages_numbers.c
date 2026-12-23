// The numbers in the sentences of a page, and what stands beside them, while they are being changed.
#include "editor/support.h"

#include "session/internal.h"

#include <math.h>

static bool open_page(desk *d, const char *name) {
  return desk_open(d, name, LOOK_PAGES, LOOK_LIGHT, 1);
}

static spfx_vec3 vector_of(desk *d, const char *key) {
  for (size_t i = 0; i < d->look->prop_count; i++)
    if (!strcmp(d->look->props[i].p.key, key)) return *(const spfx_vec3 *)d->look->props[i].value;
  test_fail(__FILE__, __LINE__, "nothing chosen has %s", key);
  return (spfx_vec3){NAN, NAN, NAN};
}

// ---- Numbers that a sentence leaves out at zero ----

// The Well stands behind the others, so its sentence says how deep.
TEST(a_depth_can_be_typed_through_zero) {
  desk d;
  if (!open_page(&d, "depth-typed")) return;
  desk_select(&d, "Well");
  size_t things = desk_things(&d);
  if (!desk_press(&d, "Position/Position Z")) return desk_close(&d);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_type(&d, "0");
  desk_frames(&d, 4);
  CHECK_NEAR(vector_of(&d, "transform.position").z, 0, 0);
  CHECK(desk_has(&d, "Position/Position Z"));
  desk_key(&d, 0, SPFX_UI_KEY_BACKSPACE); // It takes the digit, not the Well.
  CHECK_INT(desk_things(&d), things);
  desk_type(&d, "0");
  desk_type(&d, ".5");
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 4);
  CHECK_NEAR(vector_of(&d, "transform.position").z, 0.5, 1e-6);
  CHECK(!d.ses->live.on);
  // Left at zero, it goes as it does everywhere.
  desk_type_number(&d, "Position/Position Z", "0");
  CHECK(!d.ses->live.on);
  CHECK(!desk_has(&d, "Position/Position Z"));
  CHECK(ses_undo(d.ses) && ses_undo(d.ses));
  CHECK(!ses_undo(d.ses)); // Two values were typed, so there are two steps.
  desk_frames(&d, 4);
  CHECK_NEAR(vector_of(&d, "transform.position").z, -0.6, 1e-6);
  desk_close(&d);
}

// Each press of an arrow key is a whole change, so nothing is held between two of them.
TEST(a_depth_can_be_stepped_through_zero) {
  desk d;
  if (!open_page(&d, "depth-stepped")) return;
  desk_select(&d, "Well");
  desk_type_number(&d, "Position/Position Z", "-0.02");
  desk_press(&d, "Position/Position Y");
  desk_key(&d, 0, SPFX_UI_KEY_TAB);
  spfx_vec3 before = vector_of(&d, "transform.position");
  bool was_zero = false;
  for (int i = 0; i < 12; i++) {
    desk_key(&d, 0, SPFX_UI_KEY_UP);
    desk_frames(&d, 2);
    was_zero |= !(fabsf(vector_of(&d, "transform.position").z) > 0);
  }
  spfx_vec3 after = vector_of(&d, "transform.position");
  CHECK(was_zero); // Or this shows nothing.
  CHECK(after.z > 0);
  CHECK_NEAR(after.x, before.x, 0);
  CHECK_NEAR(after.y, before.y, 0); // The key moves the thing itself where no field has it.
  CHECK(desk_has(&d, "Position/Position Z"));
  // Back at zero it stays as long as the keyboard is in the sentence, and then goes.
  desk_type(&d, "0");
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  CHECK_NEAR(vector_of(&d, "transform.position").z, 0, 0);
  for (int i = 0; i < 3; i++) {
    desk_frames(&d, 4);
    CHECK(desk_has(&d, "Position/Position Z"));
    desk_key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_TAB); // To Y, to X, and out of it.
  }
  desk_frames(&d, 4);
  CHECK(!desk_has(&d, "Position/Position Z"));
  desk_close(&d);
}

TEST(a_flat_thing_gets_no_depth_while_it_is_dragged_by_its_number) {
  desk d;
  if (!open_page(&d, "flat")) return;
  desk_select(&d, "Low ledge");
  spfx_rect box;
  if (desk_find(&d, "Position/Position X", &box)) {
    desk_move(&d, box.x + box.w / 2, box.y + box.h / 2);
    desk_down(&d);
    for (int i = 0; i < 40; i++) desk_move(&d, d.pointer.x + 1, d.pointer.y);
    CHECK(d.ses->live.on);
    CHECK(!desk_has(&d, "Position/Position Z"));
    desk_up(&d);
  }
  desk_close(&d);
}

TEST(a_depth_can_be_dragged_through_zero_also_while_playing) {
  desk d;
  if (!open_page(&d, "depth-dragged")) return;
  desk_select(&d, "Well");
  for (int playing = 0; playing < 2; playing++) {
    if (playing) desk_play(&d);
    spfx_rect box;
    if (!desk_find(&d, "Position/Position Z", &box)) break;
    float x = box.x + box.w / 2, y = box.y + box.h / 2;
    bool was_zero = false;
    desk_move(&d, x, y);
    desk_down(&d);
    for (int i = 1; i <= 150; i++) {
      desk_move(&d, x + (float)i, y);
      was_zero |= !(fabsf(vector_of(&d, "transform.position").z) > 0);
    }
    float held = vector_of(&d, "transform.position").z;
    desk_up(&d);
    desk_frames(&d, 4);
    CHECK(was_zero); // Or this shows nothing.
    CHECK(held > 0);
    CHECK_NEAR(vector_of(&d, "transform.position").z, held, 0);
    CHECK(!d.look->held);
    CHECK(!d.ses->live.on);
    if (!playing) CHECK(ses_undo(d.ses));
    desk_frames(&d, 4);
  }
  desk_stop(&d);
  desk_close(&d);
}

// ---- Several things ----

TEST(only_the_numbers_that_differ_are_shown_as_different) {
  desk d;
  if (!open_page(&d, "ledges")) return;
  desk_select(&d, "Low ledge");
  ses_select_item(d.ses, desk_item(&d, "High ledge"), SES_SELECT_ADD);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 4);
  CHECK(!desk_shows(&d, "3.5"));
  desk_type_number(&d, "Position/Position X", "3.5");
  CHECK(desk_shows(&d, "3.5")); // It is the same for both now, though their heights aren't.
  CHECK(!desk_has(&d, "Position/Position Z"));
  // How deep they stand is said as soon as one of them stands deeper, whichever was chosen last.
  desk_select(&d, "Well");
  ses_select_item(d.ses, desk_item(&d, "Low ledge"), SES_SELECT_ADD);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 4);
  CHECK_NEAR(vector_of(&d, "transform.position").z, 0, 0);
  CHECK(desk_has(&d, "Position/Position Z"));
  desk_close(&d);
}

// Without letters a number is known by its place, so a turn is said whole or by its last number alone.
TEST(a_turn_of_several_things_reads_the_same_whichever_was_chosen_last) {
  static const char *const names[] = {"Well", "Signpost"};
  desk d;
  if (!open_page(&d, "turns")) return;
  desk_select(&d, "Well");
  bool set = false;
  for (size_t i = 0; i < d.look->prop_count && !set; i++)
    set = !strcmp(d.look->props[i].p.key, "transform.rotation") &&
          ses_property_set(d.ses, &d.look->props[i].p, &(spfx_vec3){30, 0, 0}, SES_EDIT_DONE);
  CHECK(set);
  for (int last = 0; last < 2; last++) {
    desk_select(&d, names[!last]);
    ses_select_item(d.ses, desk_item(&d, names[last]), SES_SELECT_ADD);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, 4);
    CHECK(desk_has(&d, "Rotation/Rotation X"));
    CHECK(desk_has(&d, "Rotation/Rotation Y"));
    CHECK(desk_has(&d, "Rotation/Rotation Z"));
  }
  desk_close(&d);
}

// ---- Giving up while the game runs ----

TEST(escape_in_a_running_game_leaves_the_numbers_nobody_typed) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "escape-playing", (look_way)way, LOOK_LIGHT, 1)) return;
    desk_choose_fox(&d);
    desk_play(&d);
    desk_hold(&d, SPFX_KEY_SPACE, true);
    desk_frames(&d, 14);
    desk_hold(&d, SPFX_KEY_SPACE, false);
    float x = vector_of(&d, "transform.position").x, high = vector_of(&d, "transform.position").y;
    CHECK(high > 0.3f); // In the air, or this shows nothing.
    if (!desk_press(&d, "Position X")) return desk_close(&d);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'a');
    desk_type(&d, "-5");
    desk_frames(&d, 120);
    float landed = vector_of(&d, "transform.position").y;
    CHECK(landed < 0.1f);
    CHECK_NEAR(vector_of(&d, "transform.position").x, -5, 0.01);
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    CHECK_NEAR(vector_of(&d, "transform.position").x, x, 0.01);
    CHECK_NEAR(vector_of(&d, "transform.position").y, landed, 0.05);
    desk_close(&d);
  }
}

// ---- The line under the scene ----

TEST(the_line_takes_back_its_tools_when_what_was_tried_is_gone) {
  desk d;
  if (!open_page(&d, "line-back")) return;
  desk_select(&d, "Fox");
  CHECK(desk_has(&d, "controls/zoom"));
  desk_play(&d);
  desk_type_number(&d, "Position/Position X", "-5");
  desk_stop(&d);
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 20);
  CHECK(!desk_has(&d, "controls/zoom")); // Or this shows nothing.
  CHECK(desk_press(&d, "controls/Discard"));
  desk_frames(&d, 20); // And the pointer rests.
  CHECK(!desk_has(&d, "controls/Discard"));
  CHECK(desk_has(&d, "controls/zoom"));
  desk_close(&d);
}
