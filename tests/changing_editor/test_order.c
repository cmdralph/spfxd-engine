// The order of things by dragging, what several at once do, and switching things off.
#include "editor/support.h"

static void open_list(desk *d) {
  if (look_get_way(d->look) == LOOK_CANVAS) desk_do(d, LOOK_DO_LIST);
}

static bool row(desk *d, const char *name, spfx_rect *out) {
  char path[96];
  snprintf(path, sizeof(path), "Outline/%s", name);
  return desk_find(d, path, out);
}

// Lets go at a part of the row of `to`: 0 is its upper edge and 1 its lower.
static void drop(desk *d, const char *what, const char *to, float part) {
  spfx_rect a, b;
  if (!row(d, what, &a) || !row(d, to, &b)) return;
  desk_drag(d, a.x + a.w / 2, a.y + a.h / 2, a.x + a.w / 2, b.y + b.h * part);
  desk_frames(d, 4);
}

TEST(things_are_dragged_to_another_place_in_the_outline) {
  for (int way = LOOK_CANVAS; way <= LOOK_BENCH; way++) {
    desk d;
    if (!desk_open(&d, "dragged", (look_way)way, LOOK_DARK, 1)) return;
    open_list(&d);
    int first = desk_place_in_order(&d, "Low ledge");
    drop(&d, "Well", "Low ledge", 0.02f);
    CHECK_INT(desk_place_in_order(&d, "Well"), first);
    CHECK_STR(desk_parent(&d, "Well"), "Level");
    drop(&d, "Well", "Coins", 0.5f); // Into it.
    CHECK_STR(desk_parent(&d, "Well"), "Coins");
    CHECK_STR(desk_chosen(&d), "Well");
    desk_do(&d, LOOK_DO_UNDO);
    desk_do(&d, LOOK_DO_UNDO);
    CHECK(ses_undo_label(d.ses) == NULL);
    CHECK_STR(desk_parent(&d, "Well"), "Level");
    desk_close(&d);
  }
}

TEST(a_drop_that_cannot_be_says_why) {
  desk d;
  if (!desk_open(&d, "cannot", LOOK_BENCH, LOOK_DARK, 1)) return;
  drop(&d, "Level", "Signpost", 0.5f); // Into something that lies in it, which only the pointer refuses.
  CHECK(ses_undo_label(d.ses) == NULL);
  CHECK_STR(desk_parent(&d, "Level"), "");

  CHECK(desk_press(&d, "tools/Filter"));
  desk_type(&d, "ledge");
  desk_frames(&d, 4);
  drop(&d, "High ledge", "Low ledge", 0.02f);
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_check_says(&d, "Clear the filter first, to see where it goes.");
  desk_close(&d);
}

static void choose_two(desk *d, const char *a, const char *b) {
  ses_select_item(d->ses, desk_item(d, a), SES_SELECT_ONLY);
  ses_select_item(d->ses, desk_item(d, b), SES_SELECT_ADD);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 4);
}

TEST(several_things_move_together) {
  desk d;
  if (!desk_open(&d, "several", LOOK_BENCH, LOOK_DARK, 1)) return;
  choose_two(&d, "Low ledge", "Well"); // With others between them.
  desk_do(&d, LOOK_DO_UP);
  CHECK_INT(desk_place_in_order(&d, "Low ledge"), 0);
  CHECK_INT(desk_place_in_order(&d, "Well"), 1); // Now they stand together.
  desk_do(&d, LOOK_DO_UNDO);
  CHECK(ses_undo_label(d.ses) == NULL); // It was one step.

  choose_two(&d, "Well", "Path coin");
  desk_do(&d, LOOK_DO_UP);
  desk_check_says(&d, "They lie in different places. Drag them instead.");
  CHECK(ses_undo_label(d.ses) == NULL);

  desk_select(&d, "Ground");
  desk_do(&d, LOOK_DO_UP);
  CHECK_STR(d.look->notice.text, "It is the first one.");
  desk_do(&d, LOOK_DO_INTO);
  CHECK_STR(d.look->notice.text, "Nothing stands above it to put it into.");
  desk_select(&d, "Fox");
  desk_do(&d, LOOK_DO_OUT);
  CHECK_STR(d.look->notice.text, "It lies in nothing.");
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_close(&d);
}

TEST(a_pasted_thing_lands_where_the_menu_was_opened) {
  desk d;
  if (!desk_open(&d, "pasted", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_select(&d, "Path coin");
  double was = desk_number(&d, "transform.position");
  desk_do(&d, LOOK_DO_COPY);
  desk_do(&d, LOOK_DO_PASTE); // Beside the original, so that one sees there are two.
  CHECK(fabs(desk_number(&d, "transform.position") - was) > 0.01);
  spfx_vec2 at = desk_place(&d, 1, 5); // The sky is behind it, which lights nothing up.
  desk_right_click(&d, at.x, at.y);
  CHECK(desk_press(&d, "Menu/Paste"));
  desk_frames(&d, 4);
  ses_outline_shape shape = {0};
  CHECK(ses_view_shapes(d.ses, &shape, 1) > 0 && shape.selected);
  float k = spfx_get_window(d.app).scale;
  CHECK_NEAR((shape.bounds.x + shape.bounds.w / 2) / k, at.x, 2);
  CHECK_NEAR((shape.bounds.y + shape.bounds.h / 2) / k, at.y, 2);
  desk_close(&d);
}

// ---- Off ----

TEST(a_thing_is_switched_off_and_on_again) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "off", (look_way)way, LOOK_DARK, 1)) return;
    open_list(&d);
    desk_select(&d, "Coins");
    CHECK(!desk_has(&d, "off"));
    desk_do(&d, LOOK_DO_SWITCH);
    CHECK_STR(ses_undo_label(d.ses), "Switch off Coins");
    if (way == LOOK_PAGES) { // The sentence under the name says it, and takes it back.
      CHECK(desk_shows(&d, "A group. It is off, so the game doesn't have it. Switch it on."));
      CHECK(desk_press(&d, "top/what/switch"));
      desk_frames(&d, 4);
      CHECK(!desk_row(&d, "Coins").off);
      desk_do(&d, LOOK_DO_SWITCH);
    } else {
      CHECK(desk_has(&d, "off")); // At its name,
    }
    CHECK(desk_has(&d, "eye")); // and in the list.

    desk_select(&d, "Path coin"); // Off as well, but not itself.
    CHECK(!desk_row(&d, "Path coin").off && !desk_row(&d, "Path coin").active);
    if (way == LOOK_PAGES)
      CHECK(desk_shows(&d,
                       "A sprite with the script Coin. It is off because Coins is off, so the game doesn't "
                       "have it. Switch Coins on."));
    else
      CHECK(desk_shows(&d, "Off"));
    desk_do(&d, LOOK_DO_SWITCH);
    CHECK(desk_row(&d, "Path coin").off);
    desk_do(&d, LOOK_DO_SWITCH);
    CHECK(!desk_row(&d, "Path coin").off);
    desk_check_says(&d, "Path coin is on, but Coins, which it lies in, is still off.");
    if (way == LOOK_PAGES) { // The way out of it is the pointer's too.
      CHECK(desk_press(&d, "top/what/switch"));
      desk_frames(&d, 4);
      CHECK(!desk_row(&d, "Coins").off);
      CHECK_STR(desk_chosen(&d), "Path coin");
      desk_do(&d, LOOK_DO_UNDO);
      desk_frames(&d, 4);
      CHECK(desk_row(&d, "Coins").off);
    }

    CHECK(desk_press(&d, "eye")); // The crossed eye switches that thing on, and nothing else is chosen.
    desk_frames(&d, 4);
    CHECK(!desk_row(&d, "Coins").off);
    CHECK_STR(desk_chosen(&d), "Path coin");
    CHECK(!desk_has(&d, "eye"));
    CHECK(!desk_has(&d, "off"));

    choose_two(&d, "Fox", "Well"); // One on and one off: both go off.
    ses_item fox = desk_item(&d, "Fox");
    ses_set_active(d.ses, &fox, 1, false);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, 4);
    desk_do(&d, LOOK_DO_SWITCH);
    CHECK(desk_row(&d, "Fox").off && desk_row(&d, "Well").off);
    CHECK(desk_press(&d, "off")); // The word at the name switches them on again.
    desk_frames(&d, 4);
    CHECK(!desk_row(&d, "Fox").off && !desk_row(&d, "Well").off);
    desk_close(&d);
  }
}

// It isn't drawn, but its mark is where it would be, and a click on that chooses it.
TEST(what_is_off_can_still_be_found_in_the_scene) {
  desk d;
  if (!desk_open(&d, "mark", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_select(&d, "Signpost");
  desk_do(&d, LOOK_DO_SWITCH);
  desk_select(&d, "Fox");
  ses_marker marks[64];
  size_t count = ses_view_markers(d.ses, marks, LOOK_COUNT(marks));
  float k = spfx_get_window(d.app).scale;
  bool found = false;
  for (size_t i = 0; i < count && i < LOOK_COUNT(marks); i++) {
    if (!marks[i].off) continue;
    found = true;
    desk_click(&d, marks[i].pixel.x / k, marks[i].pixel.y / k);
  }
  CHECK(found);
  CHECK_STR(desk_chosen(&d), "Signpost");
  desk_close(&d);
}
