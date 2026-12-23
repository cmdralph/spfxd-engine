// The lists of things: what is chosen in them, and that it stays in view.
#include "editor/support.h"

#include "session/internal.h"

// Several things show what they share, and one step changes all of them. Also with high contrast, as a person
// can choose it in their system while the editor runs.
TEST(several_things_are_changed_together) {
  desk d;
  if (!desk_open(&d, "several", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  static const char *const path[] = {"coin-canvas", "coin-bench", "coin-pages"};
  static const char *const coins[] = {"Ledge coin", "High coin", "Path coin"};
  for (int contrast = 0; contrast < 2; contrast++) {
    app_prefs_take(d.app, &(app_prefs){.high_contrast = contrast});
    for (int way = 0; way < LOOK_WAYS; way++) {
      look_set_way(d.look, (look_way)way);
      desk_select(&d, coins[0]);
      for (int i = 1; i < 3; i++) ses_select_item(d.ses, desk_item(&d, coins[i]), SES_SELECT_ADD);
      spfx_ui_invalidate(d.look->ui, d.look->screen);
      desk_settle(&d);
      CHECK(desk_shows(&d, "3 things"));
      CHECK(d.look->prefs.high_contrast == contrast);
      char name[40];
      snprintf(name, sizeof(name), "%s%s", path[way], contrast ? "-contrast" : "");
      desk_picture(&d, name);

      const spfx_vec3 large = {2, 2, 1};
      for (size_t i = 0; i < d.look->prop_count; i++)
        if (!strcmp(d.look->props[i].p.key, "transform.scale")) {
          CHECK(ses_property_set(d.ses, &d.look->props[i].p, &large, SES_EDIT_DONE));
          break;
        }
      spfx_vec3 scale[3] = {0};
      for (int i = 0; i < 3; i++) {
        desk_select(&d, coins[i]);
        for (size_t p = 0; p < d.look->prop_count; p++)
          if (!strcmp(d.look->props[p].p.key, "transform.scale"))
            memcpy(&scale[i], d.look->props[p].value, sizeof(scale[i]));
        CHECK_NEAR(scale[i].x, 2, 1e-6);
      }
      desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
      CHECK(!ses_unsaved(d.ses)); // It was one step.
    }
  }
  desk_close(&d);
}

// What is chosen in the scene is in view in the list of things, wherever its row was before.
TEST(the_chosen_row_is_in_view) {
  desk d;
  if (!desk_open(&d, "in-view", LOOK_BENCH, LOOK_DARK, 1)) return;
  static const char *const names[] = {"Fox", "Camera", "Far coin", "Sky"};
  for (int way = LOOK_BENCH; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    for (size_t i = 0; i < LOOK_COUNT(names); i++) {
      desk_select(&d, names[i]);
      char path[80];
      snprintf(path, sizeof(path), way == LOOK_BENCH ? "Outline/%s" : "index/%s", names[i]);
      spfx_rect row, list;
      bool there = desk_find(&d, path, &row) && desk_find(&d, way == LOOK_BENCH ? "Outline" : "index", &list);
      if (!there) test_fail(__FILE__, __LINE__, "%s has no row in view", names[i]);
      if (!there) continue;
      if (row.y < list.y - 1 || row.y + row.h > list.y + list.h + 1)
        test_fail(__FILE__, __LINE__, "%s is out of view: %.0f to %.0f", names[i], (double)row.y,
                  (double)(row.y + row.h));
    }
  }
  desk_picture(&d, "index-reveals");
  desk_close(&d);
}

// Whether the row is wholly in the list of Pages and clear of the fade at its end.
static void check_row_shown(desk *d, const char *name, const char *when) {
  char path[160];
  snprintf(path, sizeof(path), "index/%s", name);
  spfx_rect row = {0}, list = {0};
  bool there = desk_find(d, path, &row) && desk_find(d, "index", &list);
  float end = list.y + list.h - (desk_has(d, "index/goes on") ? 46 : 8);
  if (!there || row.y < list.y - 1 || row.y + row.h > end + 1)
    test_fail(__FILE__, __LINE__, "%s %s: %s at %.0f to %.0f in a list from %.0f to %.0f", name, when,
              there ? "stands" : "has no row,", (double)row.y, (double)(row.y + row.h), (double)list.y,
              (double)end);
}

// A coin that is picked up makes the list of Pages shorter, and Stop makes it longer again. Both move the
// rest to other rows.
TEST(the_chosen_row_stays_in_view_when_others_come_and_go) {
  desk d;
  if (!desk_open(&d, "in-view", LOOK_PAGES, LOOK_DARK, 1)) return;
  desk_choose_fox(&d);
  check_row_shown(&d, "Fox", "at first");
  desk_play(&d);
  desk_type_number(&d, desk_jump(LOOK_PAGES), "3.4");
  spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
  size_t before = d.look->node_count;
  desk_run_and_jump(&d);
  CHECK(d.look->node_count < before);
  check_row_shown(&d, "Fox", "with a coin less");
  desk_stop(&d);
  desk_frames(&d, 12);
  check_row_shown(&d, "Fox", "after Stop");

  // Who looks at something else meanwhile keeps that in view. The ledge is far down with a coin less, too.
  desk_select(&d, "High ledge");
  check_row_shown(&d, "High ledge", "when chosen");
  spfx_rect list;
  CHECK(desk_find(&d, "index", &list));
  desk_play(&d);
  spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
  desk_move(&d, list.x + 40, list.y + 40);
  desk_wheel(&d, 0, 20);
  desk_frames(&d, 12);
  check_row_shown(&d, "Camera", "after scrolling there");
  before = d.look->node_count;
  desk_run_and_jump(&d);
  CHECK(d.look->node_count < before);
  check_row_shown(&d, "Camera", "with a coin less");
  desk_close(&d);
}

// In Pages the list fades out at its lower edge. A chosen row there would look switched off.
TEST(the_chosen_row_is_clear_of_the_fade) {
  static const int sizes[][2] = {{1440, 900}, {900, 700}};
  for (size_t s = 0; s < LOOK_COUNT(sizes); s++) {
    desk d;
    if (!desk_open_sized(&d, "fade", LOOK_PAGES, sizes[s][0], sizes[s][1])) return;
    for (size_t i = 1; i < d.look->node_count; i++) {
      ses_item item = d.look->nodes[i].row.item;
      if (!strncmp(d.look->nodes[i].row.name, "Grass", 5)) continue; // On the page of the ground.
      ses_select_item(d.ses, item, SES_SELECT_ONLY);
      spfx_ui_invalidate(d.look->ui, d.look->screen);
      desk_frames(&d, 6);
      check_row_shown(&d, d.look->nodes[i].row.name, "when chosen");
    }
    desk_close(&d);
  }
}

// A sentence says where a thing stands as a person would, and depth only where there is any.
TEST(a_sentence_leaves_out_what_a_flat_view_has_not) {
  desk d;
  if (!desk_open(&d, "said", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  static const char x[] = "transform.position/Position X", y[] = "transform.position/Position Y",
                    z[] = "transform.position/Position Z";
  desk_select(&d, "Fox");
  spfx_rect a, b, comma;
  CHECK(desk_find(&d, x, &a) && desk_find(&d, y, &b) && desk_find(&d, "transform.position/comma", &comma));
  CHECK(comma.x >= a.x + a.w - 0.5f && b.x >= comma.x + comma.w);
  CHECK(!desk_has(&d, z));
  desk_check_picture(&d, "said");

  ses_select_item(d.ses, desk_item(&d, "Signpost"), SES_SELECT_ADD); // It isn't said of two things either.
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 10);
  CHECK(desk_has(&d, y) && !desk_has(&d, z));
  desk_select(&d, "Hills"); // They stand far behind.
  CHECK(desk_has(&d, z));
  desk_select(&d, "Fox");
  ses_view_set_mode(d.ses, SES_VIEW_3D);
  spfx_ui_invalidate(d.look->ui, d.look->screen); // As the key or the button for it would.
  desk_frames(&d, 10);
  CHECK(desk_has(&d, z));
  ses_view_set_mode(d.ses, SES_VIEW_2D);

  // What was typed there reaches the scene as before.
  desk_frames(&d, 10);
  desk_type_number(&d, x, "2");
  CHECK_NEAR(desk_number(&d, "transform.position"), 2, 1e-6);
  desk_close(&d);
}

// The page explains a game in sentences, so every value of the sample's scripts and sheets has one. What a
// sheet only remembers for itself is nobody's to change.
TEST(every_script_value_of_the_sample_is_a_sentence) {
  desk d;
  if (!desk_open(&d, "sentences", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  static const char *const things[] = {"Camera", "Hills", "Ground", "Gate", "Fox", "Lantern", "Path coin"};
  for (size_t i = 0; i < LOOK_COUNT(things); i++) {
    desk_select(&d, things[i]);
    size_t said = 0;
    for (size_t p = 0; p < d.look->prop_count; p++) {
      const spfx_property *value = &d.look->props[p].p;
      if (strncmp(value->key, "script.", 7) != 0) continue;
      if (!value->says) test_fail(__FILE__, __LINE__, "%s: \"%s\" has no sentence", things[i], value->label);
      said++;
    }
    CHECK(said > 0);
  }
  desk_select(&d, "Gate");
  CHECK(desk_has(&d, "script.gate.coins_needed"));
  for (size_t p = 0; p < d.look->prop_count; p++) {
    const char *key = d.look->props[p].p.key;
    if (!strcmp(key, "script.gate.open") || !strcmp(key, "script.gate.closed_y"))
      test_fail(__FILE__, __LINE__, "%s is offered", key);
  }
  desk_close(&d);
}

// The unit stands beside its number, however wide the table is, and still when a longer number is typed.
TEST(a_unit_stays_beside_its_number) {
  desk d;
  if (!desk_open(&d, "units", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  spfx_rect before, after, row;
  const char *path = desk_jump(LOOK_BENCH);
  CHECK(desk_find(&d, path, &before) && desk_find(&d, JUMP, &row));
  CHECK(before.w >= 40 && before.w < 60);
  desk_type_number(&d, path, "3.125");
  CHECK_NEAR(desk_number(&d, JUMP), 3.125, 1e-6);
  CHECK(desk_find(&d, path, &after));
  CHECK_NEAR(after.x, before.x, 0.01f);
  CHECK(after.w > before.w && after.w < 90 && after.x + after.w < row.x + row.w);
  desk_close(&d);
}

static void forget_it(desk *d) {
  ses_tune_discard(d->ses, SPFX_TUNED_ALL);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_settle(d);
}

// With high contrast a wash is hardly there, so a line around the row says that it was changed.
TEST(a_tried_row_has_a_line_with_high_contrast) {
  desk d;
  if (!desk_open(&d, "line", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  app_prefs_take(d.app, &(app_prefs){.high_contrast = true});
  desk_choose_fox(&d);
  desk_play(&d);
  desk_type_number(&d, desk_jump(LOOK_BENCH), "3.4");
  desk_stop(&d);
  desk_settle(&d);
  desk_picture(&d, "bench-tried-contrast");
  spfx_rect row;
  CHECK(d.look->tried_count == 1 && desk_find(&d, JUMP, &row));
  CHECK(desk_changed_by(&d, (spfx_rect){row.x, row.y + 2, 1, row.h - 4}, forget_it) > 0.9f);
  CHECK(!d.look->tried_count);
  desk_close(&d);
}

// The way to begin ends at the edge of its panel, whatever the thing is called.
TEST(a_long_name_ends_with_its_panel) {
  desk d;
  if (!desk_open(&d, "long", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  CHECK(ses_rename(d.ses, desk_item(&d, "Fox"), "A very long name for a fox that carries a lantern through"));
  ses_select_item(d.ses, (ses_item){0}, SES_SELECT_ONLY);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_settle(&d);
  spfx_rect link;
  CHECK(!d.look->chosen_count && desk_find(&d, "start", &link));
  CHECK(link.x + link.w <= 1440 - 8);
  desk_picture(&d, "bench-long-name");
  CHECK(desk_press(&d, "start"));
  CHECK_STR(desk_chosen(&d), "A very long name for a fox that carries a lantern through");
  desk_close(&d);
}

// What was tried is said in full, also three long numbers. The two ways out begin where the values do, and
// give way only to words that need the room.
TEST(what_was_tried_is_said_in_full) {
  desk d;
  if (!desk_open(&d, "tried_long", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  desk_choose_fox(&d);
  desk_play(&d);
  desk_type_number(&d, desk_jump(LOOK_CANVAS), "3.4");
  const spfx_vec3 far_away = {-112.25f, 1.75f, -3.5f};
  for (size_t i = 0; i < d.look->prop_count; i++)
    if (!strcmp(d.look->props[i].p.key, "transform.position"))
      CHECK(ses_property_set(d.ses, &d.look->props[i].p, &far_away, SES_EDIT_DONE));
  desk_stop(&d);
  desk_settle(&d);
  spfx_rect value, words, keep, discard, card;
  CHECK(desk_shows(&d, "Tried -112.25, 1.75, -3.5 m"));
  CHECK(desk_find(&d, JUMP "/value", &value) && desk_find(&d, JUMP "/was/Keep", &keep));
  CHECK_NEAR(keep.x, value.x, 1);
  CHECK(desk_find(&d, "transform.position/was/before", &words));
  CHECK(desk_find(&d, "transform.position/was/Keep", &keep));
  CHECK(desk_find(&d, "transform.position/was/Discard", &discard) && desk_find(&d, "card", &card));
  CHECK(words.w > 112 + 20);
  CHECK(keep.x >= words.x + words.w);
  CHECK(discard.x + discard.w <= card.x + card.w - 8);
  ses_tune_discard(d.ses, SPFX_TUNED_ALL);
  desk_close(&d);
}

static const look_prop *prop_of(desk *d, const char *key) {
  for (size_t i = 0; i < d->look->prop_count; i++)
    if (!strcmp(d->look->props[i].p.key, key)) return &d->look->props[i];
  test_fail(__FILE__, __LINE__, "nothing chosen has %s", key);
  return NULL;
}

// A sentence in a flat view doesn't say how deep a thing stands, so the value beside it doesn't, either.
TEST(another_value_is_said_as_the_sentence_says_it) {
  desk d;
  if (!desk_open(&d, "as_said", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_choose_fox(&d);
  const look_prop *place = prop_of(&d, "transform.position"), *turn = prop_of(&d, "transform.rotation");
  const look_prop *speed = prop_of(&d, "script.fox.speed");
  if (!place || !turn || !speed) return;
  CHECK_STR(look_as_said(d.look, place, "-12.25, 1.75, 0 m"), "-12.25, 1.75 m");
  CHECK_STR(look_as_said(d.look, place, "1, 2, 3 m"), "1, 2, 3 m"); // It was moved in depth: that is said.
  CHECK_STR(look_as_said(d.look, turn, "0, 0, 12.5 deg"), "12.5 deg");
  CHECK_STR(look_as_said(d.look, turn, "5, 0, 12.5 deg"), "5, 0, 12.5 deg");
  CHECK_STR(look_as_said(d.look, place, "—"), "—"); // Several that differ.
  CHECK_STR(look_as_said(d.look, speed, "6 m/s"), "6 m/s");
  ses_view_set_mode(d.ses, SES_VIEW_3D);
  CHECK_STR(look_as_said(d.look, place, "-12.25, 1.75, 0 m"), "-12.25, 1.75, 0 m");
  desk_close(&d);
}

TEST(a_value_on_a_page_is_no_wider_than_it_needs) {
  desk d;
  if (!desk_open_sized(&d, "widths", LOOK_PAGES, 1440, 1700)) return; // So that all of it is in view.
  desk_choose_fox(&d);
  CHECK(desk_press(&d, "all"));
  desk_settle(&d);
  spfx_rect value, label;
  CHECK(desk_find(&d, "sprite.frame/value", &value) && desk_find(&d, "sprite.frame/label", &label));
  CHECK_NEAR(value.w, 280, 0.5);
  CHECK(value.x >= label.x + label.w);
  desk_picture(&d, "pages-else");
  desk_close(&d);
}
