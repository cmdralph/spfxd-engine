// Changing a name where it stands: at the head of the card, the table or the page, and in the list.
#include "editor/support.h"

static const char *const heads[LOOK_WAYS] = {"card/head", "right/head", "page/title"};

static const char *at_head(look_way way, const char *what) {
  static char path[96];
  snprintf(path, sizeof(path), "%s/%s", heads[way], what);
  return path;
}

static bool open(desk *d, const char *name, look_way way) {
  if (!desk_open(d, name, way, LOOK_DARK, 1)) return false;
  desk_select(d, "Hills");
  return true;
}

TEST(a_name_is_changed_at_the_head_everywhere) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!open(&d, "head", (look_way)way)) return;
    CHECK(desk_press(&d, at_head((look_way)way, "name"))); // A click on it.
    desk_frames(&d, 4);
    CHECK(desk_has(&d, at_head((look_way)way, "rename")));
    desk_type(&d, "Mountains"); // Everything in it was selected.
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    CHECK_STR(desk_chosen(&d), "Mountains");
    CHECK_STR(ses_undo_label(d.ses), "Rename Hills");
    CHECK(!desk_has(&d, at_head((look_way)way, "rename")));

    desk_do(&d, LOOK_DO_RENAME); // By key, and back again.
    desk_type(&d, "Nothing");
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    CHECK_STR(desk_chosen(&d), "Mountains");
    CHECK(!desk_has(&d, at_head((look_way)way, "rename")));
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1); // Escape went one step back and no further.

    desk_do(&d, LOOK_DO_RENAME); // Enter without a change is no step.
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    CHECK(!desk_has(&d, at_head((look_way)way, "rename")));
    CHECK_STR(ses_undo_label(d.ses), "Rename Hills");

    desk_do(&d, LOOK_DO_RENAME); // Escape without one, too.
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    CHECK(!desk_has(&d, at_head((look_way)way, "rename")));
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1);

    desk_do(&d, LOOK_DO_RENAME); // A click elsewhere takes it.
    desk_type(&d, "Peaks");
    spfx_vec2 fox = desk_place(&d, -6, 0.8f);
    desk_click(&d, fox.x, fox.y);
    desk_frames(&d, 4);
    CHECK_STR(desk_chosen(&d), "Fox");
    CHECK_STR(desk_row(&d, "Peaks").name, "Peaks");
    desk_close(&d);
  }
}

TEST(a_name_that_cannot_be_is_refused) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!open(&d, "refused", (look_way)way)) return;
    size_t problems = d.look->problem_count;
    desk_do(&d, LOOK_DO_RENAME);
    desk_type(&d, "Hills/Far");
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    CHECK_STR(desk_chosen(&d), "Hills");
    desk_check_says(&d, "A name can't have a slash in it, so it is still Hills.");
    CHECK_INT(d.look->problem_count, problems);

    desk_do(&d, LOOK_DO_RENAME); // Nothing at all is not a name. It keeps the one it has, and that is seen.
    desk_key(&d, 0, SPFX_UI_KEY_BACKSPACE);
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    CHECK_STR(desk_chosen(&d), "Hills");
    CHECK(ses_undo_label(d.ses) == NULL);
    desk_close(&d);
  }
}

TEST(a_name_is_changed_in_its_row_of_the_list) {
  static const char *const rows[] = {"outline/Outline/Hills", "Outline/Hills", "index/Hills"};
  static const char *const lists[] = {"outline/Outline", "Outline", "index"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "row", (look_way)way, LOOK_DARK, 1)) return;
    if (way == LOOK_CANVAS) desk_do(&d, LOOK_DO_LIST);
    CHECK(desk_press(&d, rows[way]));
    desk_frames(&d, 4);
    CHECK_STR(desk_chosen(&d), "Hills");
    char field[64];
    snprintf(field, sizeof(field), "%s/rename", lists[way]);
    CHECK(!desk_has(&d, field)); // A click in a list only chooses.
    desk_do(&d, LOOK_DO_RENAME);
    CHECK(desk_has(&d, field));
    CHECK(!desk_has(&d, at_head((look_way)way, "rename")));
    desk_type(&d, "Dunes");
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    CHECK_STR(desk_chosen(&d), "Dunes");
    CHECK(!desk_has(&d, field));
    CHECK(d.look->listed); // The keyboard is where it was.
    if (way != LOOK_PAGES) {
      desk_key(&d, 0, SPFX_UI_KEY_DOWN);
      desk_frames(&d, 3);
      CHECK_STR(desk_chosen(&d), "Night");
    }
    desk_do(&d, LOOK_DO_RENAME);
    desk_type(&d, "x");
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    CHECK(!desk_has(&d, field));
    CHECK(d.look->listed);
    CHECK_STR(ses_undo_label(d.ses), "Rename Hills");
    desk_close(&d);
  }
}

// Playing, or another arrangement, ends it without a trace of the field.
TEST(renaming_ends_with_what_it_was_about) {
  desk d;
  if (!open(&d, "ends", LOOK_BENCH)) return;
  desk_do(&d, LOOK_DO_RENAME);
  CHECK(d.look->renaming.node != 0);
  desk_do(&d, LOOK_DO_PLAY);
  desk_until(&d, SES_PLAYING);
  CHECK(d.look->renaming.node == 0);
  desk_stop(&d);
  desk_do(&d, LOOK_DO_RENAME);
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 4);
  CHECK(!desk_has(&d, "rename"));
  desk_do(&d, LOOK_DO_RENAME);
  desk_type(&d, "Gone");
  ses_delete_selection(d.ses);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 4);
  CHECK(!desk_has(&d, "rename"));
  CHECK(d.look->renaming.node == 0);
  desk_close(&d);
}

// The name stands where the card is taken by the hand, too.
TEST(the_card_is_moved_by_its_name) {
  desk d;
  if (!open(&d, "carried", LOOK_CANVAS)) return;
  spfx_rect name, before, after;
  if (!desk_find(&d, "card/head/name", &name) || !desk_find(&d, "card", &before)) return;
  float x = name.x + name.w / 2, y = name.y + name.h / 2;
  desk_drag(&d, x, y, x - 60, y + 40);
  desk_frames(&d, 4);
  CHECK(desk_find(&d, "card", &after));
  CHECK(fabsf(after.x - before.x) + fabsf(after.y - before.y) > 30);
  CHECK(!desk_has(&d, "card/head/rename"));
  desk_close(&d);
}

// The place a person gave it is kept, and in a smaller window it is shown as far in as it has to be.
TEST(a_card_comes_back_inside_a_smaller_window) {
  desk d;
  if (!open(&d, "smaller", LOOK_CANVAS)) return;
  spfx_rect name, chosen, small, again;
  if (!desk_find(&d, "card/head/name", &name) || !desk_find(&d, "card", &chosen)) return;
  float x = name.x + 40, y = name.y + name.h / 2;
  desk_drag(&d, x, y, x + 3000, y + 3000); // As far as it goes, which isn't out of the window.
  desk_frames(&d, 5);
  if (!desk_find(&d, "card", &chosen)) return;
  CHECK_NEAR(chosen.x + chosen.w, 1440, 1);
  CHECK_NEAR(chosen.y + chosen.h, 900, 1);
  d.width = 900;
  d.height = 700;
  if (!desk_open_again(&d)) return;
  desk_select(&d, "Hills");
  desk_frames(&d, 5);
  if (!desk_find(&d, "card", &small)) return;
  CHECK_NEAR(small.x + small.w, 900, 1);
  CHECK_NEAR(small.y + small.h, 700, 1);
  d.width = 1440;
  d.height = 900;
  if (!desk_open_again(&d)) return;
  desk_select(&d, "Hills");
  desk_frames(&d, 5);
  if (!desk_find(&d, "card", &again)) return;
  CHECK_NEAR(again.x, chosen.x, 1);
  CHECK_NEAR(again.y, chosen.y, 1);
  desk_close(&d);
}

#define LONG "The very old and rather crooked signpost at the end of the long path to the well"

TEST(long_names_push_nothing_out) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!open(&d, "long", (look_way)way)) return;
    CHECK_INT(strlen(LONG), 80);
    desk_do(&d, LOOK_DO_RENAME);
    desk_type(&d, LONG);
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    CHECK_STR(desk_chosen(&d), LONG);
    desk_do(&d, LOOK_DO_SWITCH); // So that everything that can stand behind it does.
    spfx_rect head, more, off;
    // Pages says it in the sentence under the name, with the way out as a link.
    const char *says_off = way == LOOK_PAGES ? "top/what/switch" : at_head((look_way)way, "off");
    if (desk_find(&d, heads[way], &head) && desk_find(&d, says_off, &off) &&
        desk_find(&d, at_head((look_way)way, "more"), &more)) {
      CHECK(more.x + more.w <= head.x + head.w + 0.5f && more.w >= 20);
      if (way == LOOK_PAGES)
        CHECK(off.x >= head.x - 0.5f && off.x + off.w <= head.x + head.w + 0.5f);
      else
        CHECK(off.x + off.w <= more.x + 0.5f && off.w > 30);
    }
    desk_picture(&d, way == 0 ? "long-canvas" : way == 1 ? "long-bench" : "long-pages");
    desk_close(&d);
  }
}

// A page has the room to type a long name in the size in which it is read, in a narrow window too.
TEST(a_name_is_typed_over_the_whole_line_of_a_page) {
  static const int widths[] = {900, 1440};
  for (size_t i = 0; i < LOOK_COUNT(widths); i++) {
    desk d;
    if (!desk_open_sized(&d, "page-name", LOOK_PAGES, widths[i], 700)) return;
    desk_select(&d, "Well");
    spfx_rect name, below, field, more, after;
    CHECK(desk_find(&d, "page/title/name", &name) && desk_find(&d, "page/top/what", &below));
    desk_do(&d, LOOK_DO_RENAME);
    desk_frames(&d, 10);
    if (desk_find(&d, "page/title/rename", &field) && desk_find(&d, "page/title/more", &more)) {
      CHECK_NEAR(field.x, name.x, 0.5);
      CHECK_NEAR(field.w, name.w, 0.5);
      CHECK(field.x + field.w <= more.x);
      CHECK_NEAR(field.h, name.h, 4);
    }
    if (desk_find(&d, "page/top/what", &after)) CHECK_NEAR(after.y, below.y, 0.5); // Nothing moves.
    desk_picture(&d, widths[i] == 900 ? "page-name-900" : "page-name-1440");
    desk_close(&d);
  }
}
