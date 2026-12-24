// The index under the scene: it is used like every list of the editor, though it stands in columns.
#include "pages.h"

void pages_choose_two(desk *d, const char *a, const char *b) {
  ses_select_item(d->ses, desk_item(d, a), SES_SELECT_ONLY);
  ses_select_item(d->ses, desk_item(d, b), SES_SELECT_ADD);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 20);
}

void pages_choose_nothing(desk *d) {
  ses_select_none(d->ses);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 20);
}

bool pages_chosen(desk *d, const char *name) {
  return ses_selected(d->ses, desk_item(d, name));
}

bool pages_entry(desk *d, const char *name, spfx_rect *out) {
  char path[96];
  snprintf(path, sizeof(path), "index/%s", name);
  return desk_find(d, path, out);
}

// Lets go at a part of the entry of `to`: 0 is its upper edge and 1 its lower.
static void drop(desk *d, const char *what, const char *to, float part) {
  spfx_rect a, b;
  if (!pages_entry(d, what, &a) || !pages_entry(d, to, &b)) return;
  desk_drag(d, a.x + a.w / 2, a.y + a.h / 2, b.x + b.w / 2, b.y + b.h * part);
  desk_frames(d, 4);
}

void pages_click(desk *d, const char *name, uint8_t mods) {
  spfx_rect r;
  if (!pages_entry(d, name, &r)) return;
#ifdef __APPLE__
  if (mods & SPFX_UI_MOD_PRIMARY) mods |= SPFX_UI_MOD_SUPER;
#else
  if (mods & SPFX_UI_MOD_PRIMARY) mods |= SPFX_UI_MOD_CTRL;
#endif
  d->mods = mods;
  desk_click(d, r.x + r.w / 2, r.y + r.h / 2);
  d->mods = 0;
  desk_frames(d, 4);
}

static void check_brought_close(desk *d, const char *chosen, const char *name, int between, int held) {
  desk_select(d, chosen);
  desk_do(d, LOOK_DO_HOME);
  desk_frames(d, 20);
  spfx_rect r = {0}, list = spfx_ui_rect_of(d->look->ui, d->look->index_at.list);
  if (!pages_entry(d, name, &r)) return;
  float top = fmaxf(r.y, list.y), bottom = fminf(r.y + r.h, list.y + list.h), zoom = ses_view_zoom(d->ses);
  CHECK(bottom - top > 10);
  desk_double_click_slowly(d, r.x + r.w / 2, (top + bottom) / 2, between, held);
  desk_frames(d, 20);
  if (strcmp(desk_chosen(d), name) != 0 || !(ses_view_zoom(d->ses) > zoom * 1.2f))
    test_fail(__FILE__, __LINE__, "%s, after %s: %s is chosen, and the zoom went from %g to %g", name, chosen,
              desk_chosen(d), (double)zoom, (double)ses_view_zoom(d->ses));
  CHECK_INT(d->look->index_cursor, look_node_id(d->look->chosen)); // The keyboard is on it too.
}

// The first click chooses, and the rows move: a cut one comes up, and the pieces of the ground fold. The
// second one means the same thing all the same, on whatever it lands, at any speed of the hand.
TEST(a_double_click_means_what_the_first_click_was_on) {
  static const struct {
    const char *chosen, *name;
  } cases[] = {
      {"Camera", "High ledge"}, {"Grass 3", "Fox"}, {"Grass 3", "Ledge coin"}}; // Ends on an empty cell.
  static const int hands[][2] = {{0, 0}, {5, 10}}; // The slow one holds while the list comes to rest.
  desk d;
  if (!desk_open(&d, "twice", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  for (size_t h = 0; h < LOOK_COUNT(hands); h++)
    for (size_t i = 0; i < LOOK_COUNT(cases); i++)
      check_brought_close(&d, cases[i].chosen, cases[i].name, hands[h][0], hands[h][1]);

  // In a small scene the index would get lower when the ground folds, and be gone from under the pointer.
  static const char *const gone[] = {"Camera",    "Hills",      "Night",     "Fox",       "Coins",
                                     "Low ledge", "High ledge", "West edge", "East edge", "Arch",
                                     "Gate",      "Well",       "Old tree",  "Bent tree"};
  for (size_t i = 0; i < LOOK_COUNT(gone); i++)
    ses_select_item(d.ses, desk_item(&d, gone[i]), i ? SES_SELECT_ADD : SES_SELECT_ONLY);
  desk_do(&d, LOOK_DO_DELETE);
  check_brought_close(&d, "Grass 3", "Signpost", 5, 10);
  desk_do(&d, LOOK_DO_UNDO);

  // Beside the entries there is nothing to bring close, whatever is chosen.
  desk_select(&d, "Fox");
  spfx_rect last, list = spfx_ui_rect_of(d.look->ui, d.look->index_at.list);
  float zoom = ses_view_zoom(d.ses);
  if (pages_entry(&d, "Far coin", &last)) {
    CHECK(last.y + last.h * 1.5f < list.y + list.h);
    desk_double_click(&d, last.x + last.w / 2, last.y + last.h * 1.5f);
  }
  desk_frames(&d, 20);
  CHECK_STR(desk_chosen(&d), "Fox");
  CHECK_NEAR(ses_view_zoom(d.ses), zoom, 1e-4);
  desk_close(&d);
}

TEST(entries_are_dragged_to_another_place) {
  desk d;
  if (!desk_open(&d, "dragged", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  int first = desk_place_in_order(&d, "Low ledge");
  drop(&d, "Well", "Low ledge", 0.02f);
  CHECK_INT(desk_place_in_order(&d, "Well"), first);
  CHECK_STR(desk_parent(&d, "Well"), "Level");
  drop(&d, "Well", "Coins", 0.5f); // Into it, across the columns.
  CHECK_STR(desk_parent(&d, "Well"), "Coins");
  CHECK_STR(desk_chosen(&d), "Well");
  desk_do(&d, LOOK_DO_UNDO);
  desk_do(&d, LOOK_DO_UNDO);
  CHECK(ses_undo_label(d.ses) == NULL);
  CHECK_STR(desk_parent(&d, "Well"), "Level");

  pages_choose_two(&d, "Low ledge", "Well"); // What is chosen goes together, in one step.
  drop(&d, "Well", "Coins", 0.5f);
  CHECK_STR(desk_parent(&d, "Well"), "Coins");
  CHECK_STR(desk_parent(&d, "Low ledge"), "Coins");
  desk_do(&d, LOOK_DO_UNDO);
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_close(&d);
}

TEST(the_index_goes_on_under_what_is_carried_to_its_edge) {
  desk d;
  if (!desk_open(&d, "edge", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  spfx_rect from, list, first;
  if (pages_entry(&d, "Night", &from) && desk_find(&d, "Everything in the scene", &list)) {
    CHECK(desk_find(&d, "index/Camera", &first));
    desk_move(&d, from.x + from.w / 2, from.y + from.h / 2);
    desk_down(&d);
    desk_move(&d, from.x + from.w / 2, list.y + list.h / 2);
    desk_move(&d, from.x + from.w / 2, list.y + list.h - 4);
    desk_frames(&d, 60);
    spfx_rect last;
    if (desk_find(&d, "index/West edge", &last)) CHECK(last.y + last.h <= list.y + list.h + 1);
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    desk_up(&d);
    desk_frames(&d, 4);
    CHECK(ses_undo_label(d.ses) == NULL);
  }
  desk_close(&d);
}

// Nothing can be put into what is scaled to nothing, and that needs words: the line above it is a good place.
static void flatten(desk *d, const char *name) {
  desk_select(d, name);
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  ses_properties(d->ses, all, count);
  const spfx_vec3 flat = {0, 0, 0};
  for (size_t i = 0; i < count; i++)
    if (!strcmp(all[i].key, "transform.scale"))
      CHECK(ses_property_set(d->ses, &all[i], &flat, SES_EDIT_DONE));
  free(all);
  pages_choose_nothing(d);
}

TEST(what_was_said_about_one_place_goes_at_the_next) {
  desk d;
  if (!desk_open(&d, "said", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  flatten(&d, "Low ledge");
  spfx_rect from, ledge;
  if (pages_entry(&d, "Well", &from) && pages_entry(&d, "Low ledge", &ledge)) {
    desk_move(&d, from.x + from.w / 2, from.y + from.h / 2);
    desk_down(&d);
    desk_move(&d, ledge.x + ledge.w / 2, ledge.y + ledge.h / 2);
    desk_frames(&d, 2);
    CHECK(d.look->notice.until > d.look->clock);
    CHECK_STR(d.look->notice.text, "Well can't be put into Low ledge, because that is scaled to nothing.");
    desk_move(&d, ledge.x + ledge.w / 2, ledge.y + 2);
    desk_frames(&d, 2);
    CHECK(d.look->notice.until <= d.look->clock);
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    desk_up(&d);
    desk_frames(&d, 2);
  }
  desk_close(&d);
}

static void point_at_the_first_column(desk *d) {
  spfx_rect r;
  if (pages_entry(d, "Hills", &r)) desk_move(d, r.x + r.w / 2, r.y + r.h / 2);
  desk_frames(d, 20);
}

TEST(only_the_entry_under_the_pointer_lights_up) {
  desk d;
  if (!desk_open(&d, "lights", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_move(&d, 1000, 500);
  desk_frames(&d, 20);
  spfx_rect near, far;
  if (pages_entry(&d, "Hills", &near) && pages_entry(&d, "Coins", &far)) {
    CHECK_NEAR(far.y, near.y, 0.5); // In one row of the list, which must not answer as a whole.
    spfx_rect blank = {far.x + far.w - 60, far.y + 2, 50, far.h - 4};
    CHECK(desk_changed_by(&d, blank, point_at_the_first_column) < 0.02f);
    desk_move(&d, 1000, 500);
    desk_frames(&d, 20);
    spfx_rect beside = {near.x + near.w - 60, near.y + 2, 50, near.h - 4};
    CHECK(desk_changed_by(&d, beside, point_at_the_first_column) > 0.5f);
  }
  desk_close(&d);
}

TEST(finding_shows_only_what_matches_and_enter_goes_to_the_first) {
  desk d;
  if (!desk_open(&d, "found", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  CHECK(!desk_has(&d, "find/Filter")); // At rest there is no field.
  CHECK(desk_press(&d, "find a thing"));
  desk_frames(&d, 10);
  desk_type(&d, "coin"); // The keyboard is in it already.
  desk_frames(&d, 4);
  spfx_rect field, bar;
  if (desk_find(&d, "find/Filter", &field) && desk_find(&d, "controls", &bar)) {
    CHECK_NEAR(field.y - bar.y - bar.h, 9, 1); // Clear of the bar and of the line under it.
    CHECK(field.w <= 320);
  }
  spfx_rect group, one;
  if (pages_entry(&d, "Coins", &group) && pages_entry(&d, "Ledge coin", &one))
    CHECK(desk_has(&d, "index/High coin") && !desk_has(&d, "index/Camera"));
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 10);
  CHECK_STR(desk_chosen(&d), "Coins");
  CHECK(!desk_has(&d, "find/Filter"));
  CHECK(desk_has(&d, "index/Well")); // The whole index again.
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "nobody");
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "Nothing is called that."));
  CHECK(!desk_has(&d, "index/Coins") && !desk_has(&d, "index/Well"));
  desk_key(&d, 0, SPFX_UI_KEY_ENTER); // Goes nowhere.
  desk_frames(&d, 4);
  CHECK_STR(desk_chosen(&d), "Coins");
  CHECK(desk_has(&d, "find/Filter"));
  for (int i = 0; i < 6; i++) desk_key(&d, 0, SPFX_UI_KEY_BACKSPACE);
  desk_frames(&d, 4);
  CHECK(desk_has(&d, "index/Well")); // Emptied, so it is whole.
  desk_close(&d);
}

TEST(a_name_is_changed_in_its_place_in_the_column) {
  desk d;
  if (!desk_open(&d, "renamed", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "well");
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE); // The whole index is back, with the field still there.
  desk_frames(&d, 4);
  CHECK(desk_has(&d, "find/Filter") && desk_has(&d, "index/Camera"));
  pages_click(&d, "Well", 0); // The field goes away only after the click has landed.
  CHECK_STR(desk_chosen(&d), "Well");
  CHECK(!desk_has(&d, "find/Filter"));
  spfx_rect before, field;
  if (pages_entry(&d, "Well", &before)) {
    desk_key(&d, 0, SPFX_UI_KEY_F2);
    desk_frames(&d, 4);
    CHECK(d.look->renaming.node && d.look->renaming.in_list);
    CHECK(desk_find(&d, "index/Well", &field));
    CHECK_NEAR(field.y, before.y, 1);
    desk_type(&d, "Spring");
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 4);
    CHECK_STR(desk_chosen(&d), "Spring");
    CHECK(desk_has(&d, "index/Spring"));
  }
  desk_close(&d);
}

TEST(a_drop_that_cannot_be_says_why_and_changes_nothing) {
  desk d;
  if (!desk_open(&d, "cannot", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  drop(&d, "Level", "Signpost", 0.5f); // Into something that lies in it.
  CHECK(ses_undo_label(d.ses) == NULL);
  CHECK_STR(desk_parent(&d, "Level"), "");

  spfx_rect a, b;
  if (pages_entry(&d, "Well", &a) &&
      pages_entry(&d, "Coins", &b)) { // Escape gives it up, with the button still down.
    desk_move(&d, a.x + a.w / 2, a.y + a.h / 2);
    desk_down(&d);
    desk_move(&d, b.x + b.w / 2, b.y + b.h / 2);
    desk_frames(&d, 2);
    CHECK(desk_has(&d, "carried"));
    desk_picture(&d, "dragging");
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    desk_up(&d);
    desk_frames(&d, 4);
    CHECK(!desk_has(&d, "carried"));
    CHECK_STR(desk_parent(&d, "Well"), "Level");
    CHECK(ses_undo_label(d.ses) == NULL);
  }

  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "ledge");
  desk_frames(&d, 4);
  CHECK(!desk_has(&d, "index/Level")); // Only what matches, without its parents and without indents.
  spfx_rect high, icon;                // In the whole index it is set in by its level as well.
  if (pages_entry(&d, "High ledge", &high) && desk_find(&d, "index/High ledge/kind", &icon))
    CHECK_NEAR(icon.x - high.x, 8, 0.5);
  drop(&d, "High ledge", "Low ledge", 0.02f);
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_check_says(&d, "Clear the filter first, to see where it goes.");
  desk_close(&d);
}

TEST(nothing_is_moved_while_the_game_runs) {
  desk d;
  if (!desk_open(&d, "moved-playing", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_play(&d);
  drop(&d, "Well", "Coins", 0.5f);
  desk_check_says(&d, "Stop the game first.");
  desk_stop(&d);
  CHECK_STR(desk_parent(&d, "Well"), "Level");
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_close(&d);
}

TEST(clicks_with_the_command_key_and_shift_choose_several) {
  desk d;
  if (!desk_open(&d, "clicks", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_click(&d, "Well", 0);
  CHECK_STR(desk_chosen(&d), "Well");
  pages_click(&d, "High coin", SPFX_UI_MOD_PRIMARY);
  CHECK(pages_chosen(&d, "Well") && pages_chosen(&d, "High coin"));
  CHECK_INT(d.look->chosen_count, 2);
  pages_click(&d, "High coin", SPFX_UI_MOD_PRIMARY); // And takes it out again.
  CHECK_STR(desk_chosen(&d), "Well");
  pages_click(&d, "Bent tree", SPFX_UI_MOD_SHIFT); // Everything from the chosen one to it.
  CHECK(pages_chosen(&d, "Well") && pages_chosen(&d, "Old tree") && pages_chosen(&d, "Bent tree"));
  CHECK_INT(d.look->chosen_count, 3);
  pages_click(&d, "Old tree", 0);
  CHECK_STR(desk_chosen(&d), "Old tree");
  desk_close(&d);
}

TEST(the_index_is_one_stop_and_the_arrows_walk_it) {
  desk d;
  if (!desk_open(&d, "keys", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_do(&d, LOOK_DO_LIST); // Into the list, on what is first.
  desk_frames(&d, 4);
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 4);
  CHECK_STR(desk_chosen(&d), "Camera");
  desk_key(&d, 0, SPFX_UI_KEY_DOWN);
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 4);
  CHECK_STR(desk_chosen(&d), "Sky");
  spfx_rect from, to;
  if (pages_entry(&d, "Sky", &from)) {
    desk_key(&d, 0, SPFX_UI_KEY_RIGHT); // The entry beside it, in the next column.
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 4);
    char path[96];
    snprintf(path, sizeof(path), "index/%s", desk_chosen(&d));
    if (desk_find(&d, path, &to)) {
      CHECK(to.x > from.x + from.w - 30); // Further right than the deepest indent goes.
      CHECK_NEAR(to.y, from.y, 1);
    }
    desk_key(&d, 0, SPFX_UI_KEY_LEFT);
    desk_key(&d, 0, SPFX_UI_KEY_UP);
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 4);
    CHECK_STR(desk_chosen(&d), "Camera");
    desk_key(&d, 0, SPFX_UI_KEY_UP); // There is nothing above the first, nor left of it.
    desk_key(&d, 0, SPFX_UI_KEY_LEFT);
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 4);
    CHECK_STR(desk_chosen(&d), "Camera");
  }
  desk_key(&d, 0, SPFX_UI_KEY_TAB);  // One stop: the next Tab leaves the list,
  desk_key(&d, 0, SPFX_UI_KEY_DOWN); // and the arrows are no longer the list's.
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 4);
  CHECK(!pages_chosen(&d, "Sky"));
  desk_close(&d);
}
