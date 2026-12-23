// What is chosen by its name comes into view, in every arrangement, and what is in view already stays there.
#include "editor/support.h"

#include <math.h>
#include <stdio.h>

static bool chosen_at(desk *d, spfx_rect *out) {
  if (look_chosen_rect(d->look, out)) return true;
  test_fail(__FILE__, __LINE__, "%s can't be seen", desk_chosen(d));
  return false;
}

// With the pointer, in the list that this arrangement has.
static void choose_in_list(desk *d, look_way way, const char *name) {
  static const char *const lists[LOOK_WAYS] = {"outline/Outline", "Outline", "index"};
  char path[96];
  snprintf(path, sizeof(path), "%s/%s", lists[way], name);
  CHECK(desk_press(d, path));
  desk_frames(d, 40);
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
  for (int way = 0; way < LOOK_WAYS; way++)
    for (size_t s = 0; s < LOOK_COUNT(sizes); s++) {
      desk d;
      if (!desk_open_sized(&d, "by-name", (look_way)way, sizes[s][0], sizes[s][1])) return;
      if (way == LOOK_CANVAS) desk_do(&d, LOOK_DO_LIST);
      desk_frames(&d, 30);
      float zoom = ses_view_zoom(d.ses);
      choose_in_list(&d, (look_way)way, "Well"); // It is where the outline opens.
      check_in_free_part(&d, (look_way)way, sizes[s][0]);
      choose_in_list(&d, (look_way)way, "Bent tree"); // Far to the right.
      check_in_free_part(&d, (look_way)way, sizes[s][0]);
      CHECK_NEAR(ses_view_zoom(d.ses), zoom, 1e-6);
      desk_close(&d);
    }
}

// A sky never fits. Whoever chooses it, or something that is there to be seen, loses nothing out of sight.
TEST(what_can_be_seen_already_moves_nothing) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "seen", (look_way)way, LOOK_DARK, 1)) return;
    if (way == LOOK_CANVAS) desk_do(&d, LOOK_DO_LIST);
    desk_frames(&d, 30);
    spfx_vec2 before = desk_place(&d, 0, 0);
    static const char *const names[] = {"Sky", "Hills", "Low ledge", "Ground", "Ledge coin"};
    for (size_t i = 0; i < LOOK_COUNT(names); i++) {
      if (!strcmp(names[i], "Ground") && way == LOOK_PAGES) continue; // One row with all of its parts.
      choose_in_list(&d, (look_way)way, names[i]);
      spfx_vec2 now = desk_place(&d, 0, 0);
      if (fabsf(now.x - before.x) > 0.5f || fabsf(now.y - before.y) > 0.5f)
        test_fail(__FILE__, __LINE__, "%s: choosing %s moved the view by %.0f, %.0f", desk_way_names[way],
                  names[i], (double)(now.x - before.x), (double)(now.y - before.y));
    }
    desk_close(&d);
  }
}

// Several things chosen with the command key are being gathered, which is not somewhere to go.
TEST(adding_to_what_is_chosen_moves_nothing) {
  desk d;
  if (!desk_open(&d, "more", LOOK_BENCH, LOOK_DARK, 1)) return;
  choose_in_list(&d, LOOK_BENCH, "Signpost");
  spfx_vec2 before = desk_place(&d, 0, 0);
  spfx_rect row;
#ifdef __APPLE__
  d.mods = SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_SUPER;
#else
  d.mods = SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_CTRL;
#endif
  if (desk_find(&d, "Outline/East edge", &row)) desk_click(&d, row.x + row.w / 2, row.y + row.h / 2);
  d.mods = 0;
  desk_frames(&d, 40);
  CHECK_INT(ses_selection(d.ses, NULL, 0), 2);
  CHECK_NEAR(desk_place(&d, 0, 0).x, before.x, 0.5);
  desk_close(&d);
}
