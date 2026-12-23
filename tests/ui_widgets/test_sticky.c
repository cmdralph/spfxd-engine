// Headings that stay at the top of what scrolls: where they are, that they lie over what passes under them,
// and that the focus is never left hidden behind one.
#include "helpers.h"

#define SECTIONS 4
#define ITEMS    10

typedef struct pane {
  int folded[SECTIONS]; // Presses on a heading's button.
  int pressed[SECTIONS][ITEMS];
  bool nested; // The pane scrolls inside another scrolling box.
  bool direct; // The first heading is a child of the scrolling box itself.
  bool orphan; // Nothing scrolls.
  bool tall;   // The second heading is taller than the view.
} pane;

static const int items_of[SECTIONS] = {ITEMS, ITEMS, 0, ITEMS}; // The third has only its heading.

static void red(spfx_ui_draw *draw, spfx_rect r, void *user) {
  (void)user;
  spfx_ui_draw_rect(draw, r, (spfx_color){1, 0, 0, 1}, 0, 0, (spfx_color){0});
}

static void blue(spfx_ui_draw *draw, spfx_rect r, void *user) {
  (void)user;
  spfx_ui_draw_rect(draw, r, (spfx_color){0, 0, 1, 1}, 0, 0, (spfx_color){0});
}

static void heading(spfx_ui *ui, pane *a, int s) {
  static const char *const names[SECTIONS] = {"Head A", "Head B", "Head C", "Head D"};
  static const char *const folds[SECTIONS] = {"Fold A", "Fold B", "Fold C", "Fold D"};
  float high = a->tall && s == 1 ? 400 : 30;
  spfx_ui_begin(ui, UI_BOX(.key = 1000, .label = names[s], .role = SPFX_UI_ROLE_GROUP, .layout = SPFX_UI_ROW,
                           .height = SPFX_UI_PT(high), .width = SPFX_UI_GROW, .flags = SPFX_UI_STICKY,
                           .style = SPFX_UI_STYLE_PANEL, .draw = red));
  a->folded[s] += spfx_ui_button(ui, folds[s], NULL);
  spfx_ui_end(ui);
}

static void sections(spfx_ui *ui, pane *a) {
  spfx_ui_leaf(ui, UI_BOX(.id = "intro", .label = "Intro", .height = SPFX_UI_PT(50)));
  for (int s = 0; s < SECTIONS; s++) {
    if (a->direct && !s) {
      heading(ui, a, s);
      continue;
    }
    static const char *const ids[SECTIONS] = {"A", "B", "C", "D"};
    spfx_ui_begin(ui,
                  UI_BOX(.id = ids[s], .label = ids[s], .role = SPFX_UI_ROLE_GROUP, .width = SPFX_UI_GROW));
    heading(ui, a, s);
    for (int i = 0; i < items_of[s]; i++) {
      char name[8];
      snprintf(name, sizeof(name), "%c%d", 'a' + s, i);
      a->pressed[s][i] +=
          spfx_ui_button(ui, name, UI_BOX(.height = SPFX_UI_PT(24), .width = SPFX_UI_GROW, .draw = blue));
    }
    spfx_ui_end(ui);
  }
}

static void build(spfx_ui *ui, void *user) {
  pane *a = user;
  if (a->nested) // The outer box scrolls too, by a little.
    spfx_ui_begin(ui, UI_BOX(.id = "outer", .label = "Outer", .flags = SPFX_UI_SCROLL_Y,
                             .width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  if (a->nested) spfx_ui_leaf(ui, UI_BOX(.id = "above", .height = SPFX_UI_PT(40)));
  spfx_ui_begin(ui, UI_BOX(.id = "pane", .label = "Pane", .role = SPFX_UI_ROLE_GROUP,
                           .flags = a->orphan ? 0 : SPFX_UI_SCROLL_Y, .width = SPFX_UI_GROW,
                           .height = a->nested ? SPFX_UI_PT(200) : SPFX_UI_GROW));
  sections(ui, a);
  spfx_ui_end(ui);
  if (a->nested) {
    spfx_ui_leaf(ui, UI_BOX(.id = "below", .height = SPFX_UI_PT(100)));
    spfx_ui_end(ui);
  }
}

static void open_pane(ui_fixture *f, pane *a, float scale) {
  ui_fixture_open_with(
      f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){
          .width = 220 * scale, .height = 200 * scale, .scale = scale, .build = build, .user = a});
  settle(f);
}

static ui_node *node_of(ui_fixture *f, const char *path) {
  return ui_node_by_id(ui_inner(f), ui_id_at(f, path).id);
}

// Scrolls the pane to `at` points.
static void scroll_to(ui_fixture *f, double at) {
  node_of(f, "Pane")->scroll[UI_Y] = at;
  spfx_ui_invalidate(f->ui, f->surface);
  settle(f);
}

static double top_of(ui_fixture *f, const char *path) {
  return (double)ui_rect_at(f, path).y;
}

static double end_of(ui_fixture *f, const char *path) {
  spfx_rect r = ui_rect_at(f, path);
  return (double)r.y + (double)r.h;
}

TEST(a_heading_stays_at_the_top_while_its_section_is_in_view) {
  for (int k = 0; k < 2; k++) {
    float scale = k ? 2.0f : 1.0f;
    pane a = {0};
    ui_fixture f;
    open_pane(&f, &a, scale);
    CHECK_NEAR(top_of(&f, "Head A"), 50, 0.6); // Where it stands, until it reaches the top.
    scroll_to(&f, 20);
    CHECK_NEAR(top_of(&f, "Head A"), 30, 0.6);
    scroll_to(&f, 130);
    CHECK_NEAR(top_of(&f, "Head A"), 0, 0.6);
    CHECK_NEAR(top_of(&f, "Fold A"), top_of(&f, "Head A"), 4); // What it holds goes with it.
    double end = end_of(&f, "a9");
    CHECK(end > 30);
    scroll_to(&f, 130 + (end - 12)); // Its section ends 12 points below the top: it is pushed out.
    CHECK_NEAR(end_of(&f, "Head A"), end_of(&f, "a9"), 0.6);
    CHECK(top_of(&f, "Head A") < -10);
    CHECK_NEAR(top_of(&f, "Head B"), end_of(&f, "a9"), 0.6);
    scroll_to(&f, 130 + end + 30);
    CHECK(end_of(&f, "Head A") <= 0);
    CHECK_NEAR(top_of(&f, "Head B"), 0, 0.6);
    CHECK(top_of(&f, "b0") < 30);
    ui_fixture_close(&f);
  }
}

// A section no taller than its heading has nowhere to keep it: it scrolls away with the section.
TEST(a_section_that_is_only_its_heading_scrolls_away_with_it) {
  pane a = {0};
  ui_fixture f;
  open_pane(&f, &a, 1);
  double at = top_of(&f, "Head C"); // Where the third section starts, unscrolled.
  scroll_to(&f, at);
  CHECK_NEAR(top_of(&f, "Head C"), 0, 0.6);
  scroll_to(&f, at + 20);
  CHECK_NEAR(top_of(&f, "Head C"), -20, 0.6);
  CHECK_NEAR(top_of(&f, "Head D"), 10, 0.6);
  scroll_to(&f, at + 60);
  CHECK_NEAR(top_of(&f, "Head D"), 0, 0.6);
  ui_fixture_close(&f);
}

// The colour of the last thing drawn over this point: the heading's red or an item's blue.
static uint32_t drawn_over(ui_fixture *f, float x, float y) {
  const ui_surface *s = ui_inner(f);
  uint32_t found = 0;
  for (int i = 0; i < s->quads.count; i++) {
    const ui_quad *q = &s->quads.items[i];
    bool marker = !q->border && q->color[3] == 255 && !q->color[1] &&
                  ((q->color[0] == 255 && !q->color[2]) || (q->color[2] == 255 && !q->color[0]));
    float px = x * s->scale, py = y * s->scale;
    if (marker && px >= q->rect[0] && px < q->rect[2] && py >= q->rect[1] && py < q->rect[3] &&
        py >= (float)q->clip[1] && py < (float)q->clip[3])
      found = q->color[0] ? 'r' : 'b';
  }
  return found;
}

TEST(a_heading_lies_over_what_scrolls_under_it_and_takes_the_pointer) {
  pane a = {0};
  ui_fixture f;
  open_pane(&f, &a, 1);
  CHECK_INT(drawn_over(&f, 150, 60), 'r');
  scroll_to(&f, 130);
  spfx_rect head = ui_rect_at(&f, "Head A"), under = ui_rect_at(&f, "a2");
  CHECK(under.y < head.y + head.h && under.y + under.h > head.y); // Something is under it.
  CHECK_INT(drawn_over(&f, 150, 15), 'r');
  CHECK_INT(drawn_over(&f, 150, 45), 'b');
  int before = a.pressed[0][1] + a.pressed[0][2] + a.pressed[0][3];
  click_at(&f, 150, 15);
  CHECK_INT(a.pressed[0][1] + a.pressed[0][2] + a.pressed[0][3], before);
  click(&f, "Fold A");
  CHECK_INT(a.folded[0], 1);
  click_at(&f, 150, 45); // Below it the items are what they were.
  int after = 0;
  for (int i = 0; i < ITEMS; i++) after += a.pressed[0][i];
  CHECK_INT(after, 1);
  ui_fixture_close(&f);
}

TEST(the_focus_is_scrolled_clear_of_the_heading_above_it) {
  pane a = {0};
  ui_fixture f;
  open_pane(&f, &a, 1);
  scroll_to(&f, 200);
  CHECK(top_of(&f, "a3") < 30); // Behind the heading or above the view.
  CHECK(act(&f, "a3", SPFX_UI_ACT_FOCUS, NULL));
  CHECK(top_of(&f, "a3") >= end_of(&f, "Head A") - 0.6);
  CHECK_NEAR(top_of(&f, "a3"), 30, 1);
  for (int i = 2; i >= 0; i--) { // Back up the list, one at a time.
    press(&f, SPFX_UI_KEY_TAB, SPFX_UI_MOD_SHIFT);
    settle(&f);
    char name[8];
    snprintf(name, sizeof(name), "a%d", i);
    CHECK_INT(ui_inner(&f)->focus, ui_id_at(&f, name).id);
    CHECK(top_of(&f, name) >= end_of(&f, "Head A") - 0.6);
  }
  // The heading's own button is where it can be seen, so nothing moves for it.
  scroll_to(&f, 150);
  double at = node_of(&f, "Pane")->scroll[UI_Y];
  CHECK(act(&f, "Fold A", SPFX_UI_ACT_FOCUS, NULL));
  CHECK_NEAR(node_of(&f, "Pane")->scroll[UI_Y], at, 0);
  // Going down needs nothing new.
  CHECK(act(&f, "b9", SPFX_UI_ACT_FOCUS, NULL));
  CHECK_NEAR(end_of(&f, "b9"), 200, 1);
  ui_fixture_close(&f);
}

TEST(a_heading_of_the_scrolling_box_itself_stays_for_good) {
  pane a = {.direct = true};
  ui_fixture f;
  open_pane(&f, &a, 1);
  scroll_to(&f, 100000);
  CHECK_NEAR(top_of(&f, "Head A"), 0, 0.6);
  CHECK_INT(drawn_over(&f, 150, 15), 'r');
  ui_fixture_close(&f);
}

TEST(a_heading_keeps_to_the_nearest_scrolling_box) {
  pane a = {.nested = true};
  ui_fixture f;
  open_pane(&f, &a, 1);
  scroll_to(&f, 130);
  CHECK_NEAR(top_of(&f, "Head A"), top_of(&f, "Pane"), 0.6);
  node_of(&f, "Outer")->scroll[UI_Y] = 60; // The pane leaves the outer view, and its heading with it.
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK_NEAR(top_of(&f, "Pane"), -20, 0.6);
  CHECK_NEAR(top_of(&f, "Head A"), -20, 0.6);
  ui_fixture_close(&f);
}

TEST(a_heading_without_a_scrolling_box_or_too_tall_for_it_does_no_harm) {
  pane a = {.orphan = true};
  ui_fixture f;
  open_pane(&f, &a, 1);
  CHECK_NEAR(top_of(&f, "Head A"), 50, 0.6);
  ui_fixture_close(&f);

  pane b = {.tall = true};
  open_pane(&f, &b, 1);
  double at = top_of(&f, "Head B");
  scroll_to(&f, at + 40);
  CHECK(top_of(&f, "Head B") <= 0.6);
  CHECK(act(&f, "b5", SPFX_UI_ACT_FOCUS, NULL)); // Nothing can be clear of it; the view stays in range.
  CHECK(node_of(&f, "Pane")->scroll[UI_Y] >= 0);
  CHECK(act(&f, "d3", SPFX_UI_ACT_FOCUS, NULL));
  CHECK(top_of(&f, "d3") >= end_of(&f, "Head D") - 0.6);
  ui_fixture_close(&f);
}
