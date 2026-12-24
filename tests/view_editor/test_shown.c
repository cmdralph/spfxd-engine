// What is chosen by its name comes into view, in every arrangement, and what is in view already stays there.
#include "editor/support.h"

#include <math.h>
#include <stdio.h>

static bool chosen_at(desk *d, spfx_rect *out) {
  if (look_chosen_rect(d->look, out)) return true;
  test_fail(__FILE__, __LINE__, "%s can't be seen", desk_chosen(d));
  return false;
}

// The view takes a fifth of a second to get somewhere.
static void arrive(desk *d) {
  desk_frames(d, 16);
}

// Into an arrangement, with its list in view and the scene where it was when it was opened.
static void go_to(desk *d, look_way way) {
  look_set_way(d->look, way);
  desk_frames(d, 4);
  ses_select_none(d->ses);
  if (way == LOOK_CANVAS && !d->look->outline_open) desk_do(d, LOOK_DO_LIST);
  arrive(d);
  desk_do(d, LOOK_DO_HOME);
  arrive(d);
}

static void in_list(look_way way, const char *name, char out[96]) {
  static const char *const lists[LOOK_WAYS] = {"outline/Outline", "Outline", "index"};
  snprintf(out, 96, "%s/%s", lists[way], name);
}

// With the pointer, in the list that this arrangement has.
static void choose_in_list(desk *d, look_way way, const char *name) {
  char path[96];
  in_list(way, name, path);
  CHECK(desk_press(d, path));
  arrive(d);
  CHECK_STR(desk_chosen(d), name);
}

// What the scene has besides the open outline, in points.
static spfx_rect free_part(desk *d) {
  spfx_rect r = look_free_pixels(d->look);
  float k = look_pixels_per_point(d->look);
  return (spfx_rect){r.x / k, r.y / k, r.w / k, r.h / k};
}

static void check_in_free_part(desk *d, look_way way, int width) {
  spfx_rect r, free = free_part(d);
  if (!chosen_at(d, &r)) return;
  if (r.x < free.x || r.y < free.y || r.x + r.w > free.x + free.w || r.y + r.h > free.y + free.h)
    test_fail(__FILE__, __LINE__, "%s, %d wide: %s is at %.0f to %.0f, the free part from %.0f to %.0f",
              desk_way_names[way], width, desk_chosen(d), (double)r.x, (double)(r.x + r.w), (double)free.x,
              (double)(free.x + free.w));
  spfx_rect card;
  if (way != LOOK_CANVAS || !desk_find(d, "card", &card)) return;
  CHECK(card.w > 0);
  if (card.x < r.x + r.w && r.x < card.x + card.w && card.y < r.y + r.h && r.y < card.y + card.h)
    test_fail(__FILE__, __LINE__, "%d wide: the card lies over %s", width, desk_chosen(d));
}

TEST(what_is_chosen_in_the_list_comes_into_view) {
  static const int sizes[][2] = {{900, 700}, {1440, 900}};
  // Where the outline opens, and far to the right. The card would lie over the others if it didn't wait until
  // the view has arrived.
  static const char *const names[][3] = {{"Well", "Bent tree", "Gate"}, {"Arch", "Far coin"}};
  for (size_t s = 0; s < LOOK_COUNT(sizes); s++) {
    desk d;
    if (!desk_open_sized(&d, "by-name", LOOK_CANVAS, sizes[s][0], sizes[s][1])) return;
    for (int way = 0; way < (s ? LOOK_CANVAS + 1 : LOOK_WAYS); way++) // The narrow window shows it for all.
      for (size_t i = 0; i < LOOK_COUNT(names[s]) && names[s][i]; i++) {
        go_to(&d, (look_way)way);
        if (way == LOOK_PAGES) { // Its list is low, and scrolls to what is chosen.
          desk_select(&d, names[s][i]);
          go_to(&d, LOOK_PAGES);
        }
        float zoom = ses_view_zoom(d.ses);
        choose_in_list(&d, (look_way)way, names[s][i]);
        check_in_free_part(&d, (look_way)way, sizes[s][0]);
        CHECK_NEAR(ses_view_zoom(d.ses), zoom, 1e-6);
      }
    desk_close(&d);
  }
}

static void check_stays(desk *d, look_way way, const char *name) {
  spfx_vec2 before = desk_place(d, 0, 0);
  choose_in_list(d, way, name);
  spfx_vec2 now = desk_place(d, 0, 0);
  if (fabsf(now.x - before.x) > 0.5f || fabsf(now.y - before.y) > 0.5f)
    test_fail(__FILE__, __LINE__, "%s: choosing %s moved the view by %.0f, %.0f", desk_way_names[way], name,
              (double)(now.x - before.x), (double)(now.y - before.y));
}

// A sky never fits, and the light of the evening is everywhere. Whoever chooses them, or something that is
// there to be seen, loses nothing out of sight.
TEST(what_can_be_seen_already_moves_nothing) {
  desk d;
  if (!desk_open(&d, "seen", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    go_to(&d, (look_way)way);
    static const char *const names[] = {"Sky", "Hills", "Low ledge", "Ground", "Ledge coin"};
    for (size_t i = 0; i < LOOK_COUNT(names); i++)
      if (strcmp(names[i], "Ground") != 0 || way != LOOK_PAGES) // There it is one row with all of its parts.
        check_stays(&d, (look_way)way, names[i]);
    choose_in_list(&d, (look_way)way, "Bent tree"); // Far from where the light has its place.
    check_stays(&d, (look_way)way, "Night");
    float zoom = ses_view_zoom(d.ses);
    spfx_vec2 before = desk_place(&d, 0, 0);
    desk_do(&d, LOOK_DO_FRAME); // Nor is there anything to bring close, by F or by a double click.
    arrive(&d);
    CHECK_NEAR(ses_view_zoom(d.ses), zoom, 1e-6);
    CHECK_NEAR(desk_place(&d, 0, 0).x, before.x, 0.5);
    desk_check_says(&d, "The surroundings are everywhere.");
  }
  desk_close(&d);
}

// As F does, also when the same press has just chosen the thing.
TEST(a_double_click_or_enter_in_the_list_brings_it_close) {
  desk d;
  if (!desk_open(&d, "close", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    go_to(&d, (look_way)way);
    float before = ses_view_zoom(d.ses);
    choose_in_list(&d, (look_way)way, "Well");
    desk_do(&d, LOOK_DO_FRAME);
    arrive(&d);
    float close = ses_view_zoom(d.ses);
    CHECK(close > before * 2);
    char path[96];
    spfx_rect row;
    in_list((look_way)way, "Well", path);
    go_to(&d, (look_way)way);
    CHECK_NEAR(ses_view_zoom(d.ses), before, 1e-3);
    if (desk_find(&d, path, &row)) desk_double_click(&d, row.x + row.w / 2, row.y + row.h / 2);
    arrive(&d);
    CHECK_STR(desk_chosen(&d), "Well");
    if (fabsf(ses_view_zoom(d.ses) - close) > 1e-3f)
      test_fail(__FILE__, __LINE__, "%s: a double click zooms to %g, F to %g", desk_way_names[way],
                (double)ses_view_zoom(d.ses), (double)close);
    check_in_free_part(&d, (look_way)way, d.width);
    if (way == LOOK_CANVAS) { // The card stands above it, and makes way once it has come close.
      go_to(&d, LOOK_CANVAS);
      choose_in_list(&d, LOOK_CANVAS, "Signpost");
      desk_do(&d, LOOK_DO_FRAME);
      arrive(&d);
      desk_frames(&d, 20);
      check_in_free_part(&d, LOOK_CANVAS, d.width);
    }
    if (way != LOOK_BENCH) continue; // The tree is the same in Canvas, and in Pages Enter opens the page.
    go_to(&d, LOOK_BENCH);
    choose_in_list(&d, LOOK_BENCH, "Well");
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    desk_frames(&d, 3);
    CHECK_STR(desk_chosen(&d), "");
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    arrive(&d);
    CHECK_STR(desk_chosen(&d), "Well");
    CHECK_NEAR(ses_view_zoom(d.ses), close, 1e-3);
  }
  desk_close(&d);
  // Between the outline and the card there is only a narrow strip left.
  if (!desk_open_sized(&d, "close", LOOK_CANVAS, 900, 700)) return;
  go_to(&d, LOOK_CANVAS);
  choose_in_list(&d, LOOK_CANVAS, "Well");
  desk_do(&d, LOOK_DO_FRAME);
  arrive(&d);
  check_in_free_part(&d, LOOK_CANVAS, 900);
  desk_close(&d);
}

// Wherever a hand has put it: it stays there, so what comes close goes to the larger side of it.
TEST(what_is_brought_close_stays_clear_of_a_card_that_was_dragged) {
  static const float places[] = {24, 60, 96, 700, 900};
  desk d;
  if (!desk_open_sized(&d, "dragged", LOOK_CANVAS, 1280, 800)) return;
  for (size_t i = 0; i < LOOK_COUNT(places); i++) {
    desk_do(&d, LOOK_DO_HOME);
    arrive(&d);
    desk_select(&d, "Fox");
    spfx_rect card = {0}, now = {0}, fox;
    if (!desk_find(&d, "card", &card)) break;
    float x = card.x + 150, y = card.y + 20;
    desk_drag(&d, x, y, x + places[i] - card.x, y + 100 - card.y);
    desk_do(&d, LOOK_DO_FRAME);
    arrive(&d);
    desk_frames(&d, 20);
    if (!desk_find(&d, "card", &now) || !chosen_at(&d, &fox)) break;
    CHECK_NEAR(now.x, places[i], 1);
    if (fox.x < now.x + now.w && now.x < fox.x + fox.w)
      test_fail(__FILE__, __LINE__, "the card at %.0f to %.0f, the fox at %.0f to %.0f", (double)now.x,
                (double)(now.x + now.w), (double)fox.x, (double)(fox.x + fox.w));
  }
  desk_close(&d);
}

// Beside the card there is no room for the ground, however small it gets. Then it has the card's side too.
TEST(what_is_too_wide_for_the_rest_gets_the_side_of_the_card) {
  desk d;
  if (!desk_open_sized(&d, "wide", LOOK_CANVAS, 900, 700)) return;
  go_to(&d, LOOK_CANVAS);
  desk_select(&d, "Ground");
  desk_do(&d, LOOK_DO_FRAME);
  arrive(&d);
  spfx_rect ground, free = free_part(&d);
  if (chosen_at(&d, &ground) && (ground.x < free.x || ground.x + ground.w > free.x + free.w))
    test_fail(__FILE__, __LINE__, "the ground is at %.0f to %.0f, the free part from %.0f to %.0f",
              (double)ground.x, (double)(ground.x + ground.w), (double)free.x, (double)(free.x + free.w));
  desk_close(&d);
}

// The first click leaves a cut row where it is, or the second one would land on the row below it.
TEST(a_double_click_on_a_cut_row_means_that_row) {
  desk d;
  if (!desk_open_sized(&d, "cut", LOOK_BENCH, 1000, 458)) return;
  spfx_rect row = {0}, tree = spfx_ui_rect_of(d.look->ui, d.look->outline);
  CHECK(desk_find(&d, "Outline/Fox", &row));
  float seen = tree.y + tree.h - row.y;
  CHECK(seen > 2 && seen < row.h / 3);
  float zoom = ses_view_zoom(d.ses);
  desk_double_click_slowly(&d, row.x + row.w / 2, row.y + seen / 2, 10, 5);
  arrive(&d);
  CHECK_STR(desk_chosen(&d), "Fox");
  CHECK(ses_view_zoom(d.ses) > zoom * 2);
  desk_close(&d);
}

static spfx_vec2 row_of(desk *d, look_way way, const char *name) {
  char path[96];
  in_list(way, name, path);
  spfx_rect r = {0};
  desk_find(d, path, &r);
  return (spfx_vec2){r.x + fminf(r.w / 2, 60), r.y + r.h / 2};
}

static void check_chosen_only(desk *d, look_way way, const char *name, float zoom) {
  arrive(d);
  CHECK_STR(desk_chosen(d), name);
  if (fabsf(ses_view_zoom(d->ses) - zoom) > 1e-4f)
    test_fail(__FILE__, __LINE__, "%s, %s: the zoom went from %g to %g", desk_way_names[way], name,
              (double)zoom, (double)ses_view_zoom(d->ses));
}

// Whoever slipped by one row clicks the right one at once, and the platform says that it was a second click.
TEST(a_quick_click_on_the_next_row_only_chooses_it) {
  desk d;
  if (!desk_open(&d, "slip", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    go_to(&d, (look_way)way);
    float zoom = ses_view_zoom(d.ses);
    spfx_vec2 p = row_of(&d, (look_way)way, "Sky");
    desk_click(&d, p.x, p.y);
    p = row_of(&d, (look_way)way, "Camera");
    desk_click_again(&d, p.x, p.y, 2);
    check_chosen_only(&d, (look_way)way, "Camera", zoom);
    desk_click_again(&d, p.x, p.y, 3); // The second one there.
    arrive(&d);
    CHECK(fabsf(ses_view_zoom(d.ses) - zoom) > 0.1f);
  }
  desk_close(&d);
}

// The first press only closes the menu of what was clicked long ago.
TEST(a_double_click_beside_a_menu_is_about_what_lies_there) {
  desk d;
  if (!desk_open(&d, "beside", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    go_to(&d, (look_way)way);
    float zoom = ses_view_zoom(d.ses);
    spfx_vec2 p = row_of(&d, (look_way)way, "Sky");
    desk_click(&d, p.x, p.y);
    desk_right_click_here(&d);
    CHECK(desk_has(&d, "Menu"));
    p = row_of(&d, (look_way)way, "Lantern");
    desk_double_click(&d, p.x, p.y);
    CHECK(!desk_has(&d, "Menu"));
    check_chosen_only(&d, (look_way)way, "Lantern", zoom);
    // Nor does it count for the row that was clicked before the menu.
    desk_click(&d, p.x, p.y);
    desk_right_click_here(&d);
    CHECK(desk_has(&d, "Menu"));
    desk_double_click(&d, p.x - 20, p.y);
    CHECK(!desk_has(&d, "Menu"));
    check_chosen_only(&d, (look_way)way, "Lantern", zoom);
  }
  desk_close(&d);
}

// The first click switches the thing on, and its eye is gone from under the pointer before the second one.
TEST(two_clicks_on_the_crossed_eye_bring_nothing_close) {
  desk d;
  if (!desk_open(&d, "eye", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    go_to(&d, (look_way)way);
    ses_select_item(d.ses, desk_item(&d, "Hills"), SES_SELECT_ONLY);
    desk_do(&d, LOOK_DO_SWITCH);
    choose_in_list(&d, (look_way)way, "Lantern");
    float zoom = ses_view_zoom(d.ses);
    spfx_rect eye;
    char path[96];
    in_list((look_way)way, "Hills/eye", path);
    if (!desk_find(&d, path, &eye)) continue;
    desk_double_click(&d, eye.x + eye.w / 2, eye.y + eye.h / 2);
    CHECK(!desk_has(&d, path));
    check_chosen_only(&d, (look_way)way, "Hills", zoom);
  }
  desk_close(&d);
}

static uint8_t command(void) {
#ifdef __APPLE__
  return SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_SUPER;
#else
  return SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_CTRL;
#endif
}

// It changes what is chosen, twice, and there is no one thing that it would be about.
TEST(a_double_click_with_a_key_held_only_chooses) {
  static const struct {
    const char *before, *after;
    bool shift;
  } cases[] = {
      {NULL, "", false}, {"Well", "Well", false}, {"Signpost", "Signpost", false}, {"Well", NULL, true}};
  desk d;
  if (!desk_open(&d, "command", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++)
    for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
      go_to(&d, (look_way)way);
      ses_select_none(d.ses);
      desk_frames(&d, 15);
      if (cases[i].before) choose_in_list(&d, (look_way)way, cases[i].before);
      desk_frames(&d, 60); // So that the next click is no second one.
      char path[96];
      in_list((look_way)way, "Signpost", path);
      spfx_rect row;
      if (!desk_find(&d, path, &row)) continue;
      float zoom = ses_view_zoom(d.ses);
      d.mods = cases[i].shift ? SPFX_UI_MOD_SHIFT : command();
      desk_double_click(&d, row.x + row.w / 2, row.y + row.h / 2);
      d.mods = 0;
      arrive(&d);
      if (cases[i].after)
        CHECK_STR(desk_chosen(&d), cases[i].after);
      else
        CHECK(ses_selection(d.ses, NULL, 0) > 1);
      if (fabsf(ses_view_zoom(d.ses) - zoom) > 1e-4f)
        test_fail(__FILE__, __LINE__, "%s, case %d: the zoom went from %g to %g", desk_way_names[way], (int)i,
                  (double)zoom, (double)ses_view_zoom(d.ses));
    }
  desk_close(&d);
}

// The place that the light has in the file would pull the view away from the tree.
TEST(the_surroundings_change_nothing_about_what_is_brought_close_with_them) {
  desk d;
  if (!desk_open(&d, "with-night", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    go_to(&d, (look_way)way);
    desk_select(&d, "Bent tree");
    desk_do(&d, LOOK_DO_FRAME);
    arrive(&d);
    float zoom = ses_view_zoom(d.ses);
    ses_select_item(d.ses, desk_item(&d, "Night"), SES_SELECT_ADD);
    desk_do(&d, LOOK_DO_FRAME);
    arrive(&d);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 2);
    if (fabsf(ses_view_zoom(d.ses) - zoom) > 1e-3f)
      test_fail(__FILE__, __LINE__, "%s: %g with the tree alone, %g with the light", desk_way_names[way],
                (double)zoom, (double)ses_view_zoom(d.ses));
  }
  desk_close(&d);
}

// The press that chooses the surroundings asks for F as well. The answer is about them, not about the fox
// that was chosen until then.
TEST(enter_on_the_surroundings_says_that_they_are_everywhere) {
  desk d;
  if (!desk_open(&d, "enter", LOOK_BENCH, LOOK_DARK, 1)) return;
  choose_in_list(&d, LOOK_BENCH, "Night"); // The keyboard is on its row now, and stays there.
  desk_select(&d, "Fox");
  float zoom = ses_view_zoom(d.ses);
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  arrive(&d);
  CHECK_STR(desk_chosen(&d), "Night");
  CHECK_NEAR(ses_view_zoom(d.ses), zoom, 1e-4);
  desk_check_says(&d, "The surroundings are everywhere.");
  desk_close(&d);
}

// Nobody would see that anything happened, but the scene would be unsaved.
TEST(the_arrow_keys_leave_the_surroundings_alone_and_say_so) {
  desk d;
  if (!desk_open(&d, "still", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    desk_select(&d, "Night"); // Not in the list, whose own the arrow keys are.
    desk_key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_RIGHT);
    desk_frames(&d, 3);
    desk_check_says(&d, "The surroundings are everywhere.");
    CHECK(!ses_unsaved(d.ses));
    CHECK_NEAR(desk_number(&d, "transform.position"), 0, 0);
  }
  desk_close(&d);
}

// Several things chosen with the command key are being gathered, which is not somewhere to go.
TEST(adding_to_what_is_chosen_moves_nothing) {
  desk d;
  if (!desk_open(&d, "more", LOOK_BENCH, LOOK_DARK, 1)) return;
  choose_in_list(&d, LOOK_BENCH, "Signpost");
  spfx_vec2 before = desk_place(&d, 0, 0);
  spfx_rect row;
  d.mods = command();
  if (desk_find(&d, "Outline/East edge", &row)) desk_click(&d, row.x + row.w / 2, row.y + row.h / 2);
  d.mods = 0;
  desk_frames(&d, 40);
  CHECK_INT(ses_selection(d.ses, NULL, 0), 2);
  CHECK_NEAR(desk_place(&d, 0, 0).x, before.x, 0.5);
  desk_close(&d);
}

static bool above(desk *d, const char *a, const char *b) {
  spfx_rect first = {0}, second = {0};
  return desk_find(d, a, &first) && desk_find(d, b, &second) && first.y < second.y;
}

// A light that is everywhere has a position in the file all the same, as everything has. Where all values
// are, it comes last, and nowhere does a person meet it first.
TEST(the_surroundings_do_not_begin_with_a_place) {
  static const char *const about[LOOK_WAYS] = {"card", "table", "page"};
  desk d;
  if (!desk_open(&d, "no-place", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    d.look->all_open = false;
    desk_select(&d, "Night");
    char light[64], place[64];
    snprintf(light, sizeof(light), "%s/environment.ambient", about[way]);
    snprintf(place, sizeof(place), "%s/transform.position", about[way]);
    CHECK(desk_has(&d, light));
    CHECK(desk_has(&d, place) == (way == LOOK_BENCH)); // Its table always has every value.
    d.look->all_open = true;
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, 20);
    if (!above(&d, light, place))
      test_fail(__FILE__, __LINE__, "%s: the place isn't below the light", desk_way_names[way]);
    CHECK(desk_shows(&d, "Transform")); // Below other values it needs its name.
  }
  // What is in them has a place that theirs moves.
  d.look->all_open = false;
  look_set_way(d.look, LOOK_CANVAS);
  CHECK(ses_move_item(d.ses, desk_item(&d, "Signpost"), desk_item(&d, "Night"), (ses_item){0}));
  desk_frames(&d, 4);
  desk_select(&d, "Night");
  CHECK(above(&d, "card/transform.position", "card/environment.ambient"));
  float zoom = ses_view_zoom(d.ses);
  desk_do(&d, LOOK_DO_FRAME);
  arrive(&d);
  CHECK(ses_view_zoom(d.ses) > zoom * 1.5f);
  desk_close(&d);
}

// Also where nobody has changed it: new surroundings have the light that every scene has.
TEST(new_surroundings_show_their_light) {
  desk d;
  if (!desk_open(&d, "new-light", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  CHECK(ses_create(d.ses, "empty", (ses_item){0}, NULL));
  desk_frames(&d, 4);
  CHECK(ses_rename(d.ses, d.look->chosen, "Dawn"));
  CHECK(ses_add_component(d.ses, "environment"));
  CHECK(ses_save(d.ses));
  if (!desk_open_again(&d)) return; // What was opened by adding it is closed again.
  static const char *const about[] = {"card", NULL, "page"};
  for (int way = 0; way < LOOK_WAYS; way += 2) {
    look_set_way(d.look, (look_way)way);
    desk_select(&d, "Dawn");
    char light[64], place[64];
    snprintf(light, sizeof(light), "%s/environment.ambient", about[way]);
    snprintf(place, sizeof(place), "%s/transform.position", about[way]);
    CHECK(desk_has(&d, light));
    CHECK(!desk_has(&d, place));
  }
  desk_close(&d);
}
