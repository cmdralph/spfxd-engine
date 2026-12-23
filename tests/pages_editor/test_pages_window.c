// The screen in windows of other sizes: what gives way, and that nothing is lost or pushed outside.
#include "pages.h"

static float page_from(desk *d) {
  spfx_rect line = {0};
  desk_find(d, "Width of the page", &line);
  return line.x + line.w;
}

TEST(the_page_takes_its_share_and_stops_growing) {
  static const struct {
    int width, height;
    float page;
  } sizes[] = {{1280, 720, 563}, {1440, 900, 633}, {2560, 1440, 700}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, "wide", LOOK_PAGES, sizes[i].width, sizes[i].height)) return;
    CHECK_NEAR((float)sizes[i].width - page_from(&d), sizes[i].page, 1);
    spfx_rect list, bar;
    if (desk_find(&d, "Everything in the scene", &list)) CHECK_NEAR(list.h, 7 * 30, 1);
    if (desk_find(&d, "controls", &bar)) CHECK(bar.x + bar.w <= (float)sizes[i].width - sizes[i].page);
    desk_close(&d);
  }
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
  CHECK(!desk_has(&d, "index/goes on"));
  CHECK(!desk_has(&d, "index/goes back"));
  desk_close(&d);
}

TEST(a_scrolled_index_fades_where_it_goes_on_and_where_it_was) {
  desk d;
  if (!desk_open_sized(&d, "fades", LOOK_PAGES, 900, 700)) return;
  CHECK(desk_has(&d, "index/goes on"));
  CHECK(!desk_has(&d, "index/goes back")); // It begins here.
  desk_select(&d, "Lantern");
  desk_frames(&d, 10);
  CHECK(desk_has(&d, "index/goes back"));
  CHECK(desk_has(&d, "index/goes on"));
  spfx_rect list, chosen;
  if (desk_find(&d, "Everything in the scene", &list) && desk_find(&d, "index/Lantern", &chosen))
    CHECK_NEAR(chosen.y + chosen.h / 2, list.y + list.h / 2, 2); // Between the two fades.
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
    CHECK_NEAR(list.h, 3 * 30, 1);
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
  spfx_rect title;
  if (desk_find(&d, "title", &title)) CHECK(title.x + title.w <= text.x + text.w + 0.5f);
  desk_select(&d, "Lantern"); // It lies in the fox.
  spfx_rect where;
  if (desk_find(&d, "where", &where)) CHECK(desk_has(&d, "where/The fox that carries th…"));
  desk_close(&d);
}
