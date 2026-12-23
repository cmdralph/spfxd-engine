// The screen in windows of other sizes: what gives way, and that nothing is lost or pushed outside.
#include "pages.h"

#include <math.h>
#include <stdio.h>

static float page_from(desk *d) {
  spfx_rect line = {0};
  desk_find(d, "Width of the page", &line);
  return line.x + line.w;
}

TEST(the_page_takes_its_share_and_stops_growing) {
  static const struct {
    int width, height;
    float page, list; // The list is half a row, whole rows and half a row.
  } sizes[] = {{1280, 720, 563, 210}, {1440, 900, 633, 240}, {2560, 1440, 700, 240}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, "wide", LOOK_PAGES, sizes[i].width, sizes[i].height)) return;
    CHECK_NEAR((float)sizes[i].width - page_from(&d), sizes[i].page, 1);
    spfx_rect list, bar;
    if (desk_find(&d, "Everything in the scene", &list)) CHECK_NEAR(list.h, sizes[i].list, 0.5);
    if (desk_find(&d, "controls", &bar)) CHECK(bar.x + bar.w <= (float)sizes[i].width - sizes[i].page);
    desk_close(&d);
  }
}

// Takes a line between two parts of the screen and lets go of it at (x, y). NAN: that one stays where it is.
static void drag_line(desk *d, const char *name, float x, float y) {
  spfx_rect line;
  if (!desk_find(d, name, &line)) return;
  float from_x = line.x + line.w / 2, from_y = line.y + line.h / 2;
  desk_drag(d, from_x, from_y, isnan(x) ? from_x : x, isnan(y) ? from_y : y);
  desk_frames(d, 4);
}

static void double_click_line(desk *d, const char *name) {
  spfx_rect line;
  if (desk_find(d, name, &line)) desk_double_click(d, line.x + line.w / 2, line.y + line.h / 2);
  desk_frames(d, 4);
}

static float list_height(desk *d) {
  spfx_rect list = {0};
  desk_find(d, "Everything in the scene", &list);
  return list.h;
}

TEST(the_lines_between_drag_and_stop_where_they_should) {
  desk d;
  if (!desk_open(&d, "lines", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  drag_line(&d, "Width of the page", 10, NAN); // No wider than its text and the two edges.
  CHECK_NEAR(1440 - page_from(&d), 700, 1);
  drag_line(&d, "Width of the page", 1430, NAN);
  CHECK_NEAR(1440 - page_from(&d), 380, 1);
  double_click_line(&d, "Width of the page");
  CHECK_NEAR(1440 - page_from(&d), 633, 1);

  spfx_rect line;
  if (desk_find(&d, "Height of the index", &line))
    drag_line(&d, "Height of the index", NAN, line.y - 44); // In whole rows, and the scene gives them.
  CHECK_NEAR(list_height(&d), 270, 0.5);
  drag_line(&d, "Height of the index", NAN, 10);
  CHECK_NEAR(list_height(&d), 420, 0.5);
  drag_line(&d, "Height of the index", NAN, 896);
  CHECK_NEAR(list_height(&d), 90, 0.5);
  double_click_line(&d, "Height of the index");
  CHECK_NEAR(list_height(&d), 240, 0.5);
  desk_close(&d);
}

// Whether this many entries further down the list another column begins: at the same height, to the right.
static void column_begins(desk *d, const char *first, const char *after) {
  spfx_rect a, b;
  if (!desk_find(d, first, &a) || !desk_find(d, after, &b)) {
    test_fail(__FILE__, __LINE__, "no \"%s\" or no \"%s\"", first, after);
    return;
  }
  CHECK_NEAR(b.y, a.y, 0.5);
  CHECK(b.x > a.x + a.w);
}

TEST(the_index_fills_a_column_before_the_next_begins) {
  desk d;
  if (!desk_open_sized(&d, "columns", LOOK_PAGES, 2560, 1440)) return;
  // There is room for all of them, so the columns are seven rows long and not as short as they could be.
  column_begins(&d, "index/Camera", "index/High ledge");
  desk_close(&d);
}

// Where the first row of the list would be if it began here: rows are cut in their middle at both ends, so
// whole rows begin 15 below the upper edge.
static void check_rests(desk *d, const char *when) {
  spfx_rect list;
  if (!desk_find(d, "Everything in the scene", &list)) return;
  float origin = d->look->index_at.origin.y, row = 30;
  float over = fmodf(list.y + row / 2 - origin, row);
  if (over > 0.5f && over < row - 0.5f)
    test_fail(__FILE__, __LINE__, "%s: the list rests %.1f into a row", when, (double)over);
}

TEST(the_index_rests_with_rows_cut_in_their_middle) {
  desk d;
  if (!desk_open_sized(&d, "rests", LOOK_PAGES, 900, 700)) return;
  spfx_rect list, one;
  if (desk_find(&d, "Everything in the scene", &list) && desk_find(&d, "index/Camera", &one))
    CHECK_NEAR(one.y - list.y, 15, 0.5); // Three whole rows and half of the next.
  desk_select(&d, "Lantern");
  desk_frames(&d, 30);
  if (desk_find(&d, "Everything in the scene", &list) && desk_find(&d, "index/Lantern", &one)) {
    CHECK(one.y >= list.y + 14.5f && one.y + one.h <= list.y + list.h - 14.5f);
    check_rests(&d, "after showing what was chosen");
    // A wheel moves by less or more than a row; it settles on one.
    static const float notches[] = {-1, -0.2f, 0.4f, 1};
    for (size_t i = 0; i < LOOK_COUNT(notches); i++) {
      desk_move(&d, list.x + list.w / 2, list.y + list.h / 2);
      desk_wheel(&d, 0, notches[i]);
      desk_frames(&d, 40);
      check_rests(&d, "after the wheel");
    }
  }
  desk_close(&d);
}

// How far the list is scrolled while finding, where it has no room above its first row.
static float found_scroll(desk *d, spfx_rect list) {
  return list.y - d->look->index_at.origin.y;
}

TEST(finding_takes_its_field_from_the_list_and_rests_on_whole_rows) {
  desk d;
  if (!desk_open(&d, "find-rows", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  spfx_rect scene, after, field, list, one;
  CHECK(desk_find(&d, "scene", &scene));
  desk_select(&d, "Far coin"); // At the end of the list, which is scrolled there.
  desk_frames(&d, 30);
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "a"); // More than fit.
  desk_frames(&d, 20);
  if (desk_find(&d, "scene", &after)) CHECK_NEAR(after.h, scene.h, 0.5);
  if (desk_find(&d, "find/Filter", &field) && desk_find(&d, "Everything in the scene", &list)) {
    CHECK_NEAR(field.h, 28, 0.5);
    CHECK_NEAR(list.y - field.y - field.h, 8, 0.5);
    CHECK_NEAR(list.h, 196, 0.5); // Six rows and a half of the 240.
    if (desk_find(&d, "index/Camera", &one)) CHECK_NEAR(one.y, list.y, 0.5);
    desk_move(&d, list.x + list.w / 2, list.y + list.h / 2);
    desk_wheel(&d, 0, -0.5f); // Most of a row: back to its top, never a part of one.
    desk_frames(&d, 40);
    CHECK_NEAR(found_scroll(&d, list), 0, 0.5);
    desk_wheel(&d, 0, -0.9f); // A row and a little.
    desk_frames(&d, 40);
    CHECK_NEAR(found_scroll(&d, list), 30, 0.5);
    for (int i = 0; i < 20; i++) desk_wheel(&d, 0, -1);
    desk_frames(&d, 40);
    // At the end it stays, with the last row whole.
    float end = (float)d.look->index_at.rows * 30 - list.h;
    CHECK_NEAR(found_scroll(&d, list), end, 0.5);
    if (desk_find(&d, "index/Far coin", &one)) CHECK(one.y + one.h <= list.y + list.h + 0.5f);
  }
  desk_close(&d);
}

// The words of an empty list are others while something is looked for.
static void look_for_nothing(desk *d) {
  snprintf(d->look->filter, sizeof(d->look->filter), "zz");
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 4);
}

TEST(a_scene_with_little_in_it_has_a_low_index_and_more_scene) {
  desk d;
  if (!desk_open(&d, "low-index", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  spfx_rect full, low;
  CHECK(desk_find(&d, "scene", &full));
  desk_do(&d, LOOK_DO_ALL);
  desk_do(&d, LOOK_DO_DELETE);
  desk_frames(&d, 15);
  CHECK_NEAR(list_height(&d), 90, 0.5); // Room for "Nothing here yet.", and for finding.
  if (desk_find(&d, "scene", &low)) CHECK_NEAR(low.h - full.h, 150, 0.5);
  spfx_rect words; // They are seen, and not only there: other words look different in the same place.
  if (desk_find(&d, "index/empty/words", &words)) CHECK(desk_changed_by(&d, words, look_for_nothing) > 0.05f);
  d.look->filter[0] = 0;
  desk_do(&d, LOOK_DO_UNDO);
  desk_frames(&d, 15);
  CHECK_NEAR(list_height(&d), 240, 0.5);
  desk_close(&d);
}

TEST(under_1000_the_page_goes_under_the_scene) {
  desk d;
  if (!desk_open_sized(&d, "under", LOOK_PAGES, 900, 700)) return;
  CHECK(!desk_has(&d, "Width of the page"));
  spfx_rect list, bar, text;
  if (desk_find(&d, "Everything in the scene", &list) && desk_find(&d, "controls", &bar) &&
      desk_find(&d, "text", &text)) {
    CHECK(d.look->scene.y + d.look->scene.h <= bar.y + 1);
    CHECK_NEAR(list.h, 4 * 30, 0.5); // Three rows and two halves.
    CHECK(list.y >= bar.y + bar.h - 1);
    CHECK(text.y >= list.y + list.h);
    CHECK(text.x + text.w <= 900);
  }
  desk_close(&d);
}

// What the line under the scene still has.
typedef struct tools {
  bool zoom, history, snap, word;
} tools;

static tools line_at(int width) {
  tools t = {0};
  desk d;
  if (!desk_open_sized(&d, "line", LOOK_PAGES, width, 600)) return t;
  desk_frames(&d, 12);
  t.zoom = desk_has(&d, "controls/zoom");
  t.history = desk_has(&d, "controls/undo");
  t.snap = desk_has(&d, "controls/snap");
  spfx_rect problems, more;
  if (desk_find(&d, "controls/problems", &problems)) t.word = problems.w > 60;
  CHECK(desk_has(&d, "controls/add"));
  if (desk_find(&d, "controls/Everything you can do", &more)) CHECK(more.x + more.w <= (float)width);
  desk_close(&d);
  return t;
}

TEST(a_narrow_line_lets_go_in_order) {
  tools wide = line_at(700);
  CHECK(wide.zoom && wide.history && wide.snap && wide.word);
  tools before = wide;
  for (int width = 500; width >= 320; width -= 30) {
    tools now = line_at(width);
    CHECK(!now.zoom || before.zoom); // Nothing comes back as the window gets narrower,
    CHECK(!now.history || before.history);
    CHECK(!now.snap || before.snap);
    CHECK(!now.word || before.word);
    CHECK(now.history || !now.zoom); // and the step and the zoom go first,
    CHECK(now.snap || !now.history); // then undo and redo, then the magnet,
    CHECK(now.word || !now.snap);    // and last the word behind the number.
    before = now;
  }
  CHECK(!before.zoom && !before.history);
}

TEST(a_long_name_stays_on_the_page) {
  desk d;
  if (!desk_open(&d, "long", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  const char *name = "The fox that carries the lantern over the hills and far away at dusk and dawn!!";
  CHECK(ses_rename(d.ses, desk_item(&d, "Fox"), name));
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 20);
  spfx_rect text, link;
  CHECK(desk_find(&d, "text", &text));
  if (desk_find(&d, "lively/The fox that carries th…", &link)) CHECK(link.x + link.w <= text.x + text.w);
  desk_select(&d, name);
  spfx_rect title, more;
  if (desk_find(&d, "title", &title) && desk_find(&d, "title/more", &more)) {
    CHECK(title.x + title.w <= text.x + text.w + 0.5f);
    CHECK(title.h > 70);              // It takes lines of its own,
    CHECK_NEAR(more.y, title.y, 0.5); // and "..." stays beside the first of them.
  }
  desk_select(&d, "Lantern"); // It lies in the fox.
  spfx_rect where;
  if (desk_find(&d, "where", &where)) CHECK(desk_has(&d, "where/The fox that carries th…"));
  desk_close(&d);
}
