// Wheel, keys, scrollbars, fingers, and lists too long for a float.
#include "ui_fixture.h"

#include <float.h>

typedef struct screen {
  ui_fixture f;
  float inner_tall; // Of the content of the inner box.
  bool row_drags;
  spfx_ui_id focus, reveal; // Asked for in the next build.
  int activated;
} screen;

#define SIZE(w, h) .width = SPFX_UI_PT(w), .height = SPFX_UI_PT(h)

// A box of 100 by 100 that scrolls 420 points of content, with another scrolling box on top of it.
static void build_nested(spfx_ui *ui, void *user) {
  screen *s = user;
  spfx_ui_begin(ui, UI_BOX(.id = "outer", SIZE(100, 100), .style = SPFX_UI_STYLE_PANEL,
                           .flags = SPFX_UI_SCROLL_Y | SPFX_UI_FOCUS_SCOPE));
  spfx_ui_begin(ui, UI_BOX(.id = "inner", SIZE(80, 60), .flags = SPFX_UI_SCROLL_Y | SPFX_UI_SCROLL_X));
  spfx_ui_leaf(ui, UI_BOX(.id = "wide", SIZE(200, s->inner_tall)));
  spfx_ui_end(ui);
  ui_node *n =
      ui_open(ui, UI_BOX(.id = "first", SIZE(80, 30), .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE),
              UI_W_BOX, NULL);
  n->decl.drags = s->row_drags;
  s->activated += ui_signal_of(ui->building, n).activated;
  ui_close(ui);
  spfx_ui_leaf(ui, UI_BOX(.id = "space", SIZE(80, 300)));
  spfx_ui_leaf(ui, UI_BOX(.id = "last", SIZE(80, 30), .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE));
  spfx_ui_end(ui);
  spfx_ui_leaf(ui, UI_BOX(.id = "beside", SIZE(100, 20)));
  if (s->focus.id) spfx_ui_focus(ui, s->focus);
  if (s->reveal.id) spfx_ui_reveal(ui, s->reveal);
  s->focus = s->reveal = (spfx_ui_id){0};
}

static void open_nested(screen *s) {
  *s = (screen){.inner_tall = 100};
  ui_fixture_open_with(&s->f, &(spfx_ui_desc){0},
                       &(spfx_ui_surface_desc){
                           .width = 200, .height = 200, .on_demand = true, .build = build_nested, .user = s});
  ui_step(&s->f);
}

static ui_node *node_at(screen *s, const char *path) {
  return ui_node_by_id(ui_inner(&s->f), ui_id_at(&s->f, path).id);
}
static double scrolled(screen *s, const char *path) {
  return node_at(s, path)->scroll[UI_Y];
}
static bool wheel(screen *s, float x, float y, float dx, float dy) {
  return spfx_ui_feed(s->f.ui, s->f.surface,
                      &(spfx_ui_event){.type = SPFX_UI_EVENT_SCROLL, .x = x, .y = y, .dx = dx, .dy = dy});
}

TEST(the_wheel_moves_the_innermost_box_that_can) {
  screen s;
  open_nested(&s);
  CHECK(wheel(&s, 10, 10, 0, 0.5f));
  CHECK(wheel(&s, 10, 10, 0, 0.25f)); // One update joins them. A notch is 48 points.
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "inner"), 36, 0.001);
  CHECK_NEAR(ui_rect_at(&s.f, "wide").y, -36, 0.01);
  wheel(&s, 10, 10, 0, 1);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "inner"), 40, 0.001); // Its end.
  CHECK_NEAR(scrolled(&s, "outer"), 0, 0.001);
  wheel(&s, 10, 10, 0, 1);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 48, 0.001);
  wheel(&s, 10, 5, 0.5f, 0); // The outer box has moved, so only its last 12 points are left there.
  ui_step(&s.f);
  CHECK_NEAR(node_at(&s, "inner")->scroll[UI_X], 24, 0.001);
  spfx_ui_feed(
      s.f.ui, s.f.surface,
      &(spfx_ui_event){.type = SPFX_UI_EVENT_SCROLL, .x = 10, .y = 5, .dy = 1, .mods = SPFX_UI_MOD_SHIFT});
  ui_step(&s.f);
  CHECK_NEAR(node_at(&s, "inner")->scroll[UI_X], 72, 0.001);
  CHECK(!wheel(&s, 150, 150, 0, 1)); // The game's.
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 48, 0.001);
  ui_fixture_close(&s.f);
}

TEST(shorter_content_scrolls_back_to_its_end) {
  screen s;
  open_nested(&s);
  wheel(&s, 10, 10, 0, 5);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "inner"), 40, 0.001);
  s.inner_tall = 75;
  spfx_ui_invalidate(s.f.ui, s.f.surface);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "inner"), 15, 0.001);
  CHECK_NEAR(ui_rect_at(&s.f, "wide").y, -15, 0.01);
  ui_fixture_close(&s.f);
}

TEST(focus_and_reveal_bring_a_box_into_view) {
  screen s;
  open_nested(&s);
  s.focus = ui_id_at(&s.f, "last");
  spfx_ui_invalidate(s.f.ui, s.f.surface);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 320, 0.001);
  CHECK_RECT(ui_rect_at(&s.f, "last"), 0, 70, 80, 30);
  s.reveal = ui_id_at(&s.f, "first");
  spfx_ui_invalidate(s.f.ui, s.f.surface);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 60, 0.001);
  s.reveal = ui_id_at(&s.f, "first"); // It shows already.
  spfx_ui_invalidate(s.f.ui, s.f.surface);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 60, 0.001);
  ui_fixture_close(&s.f);
}

TEST(page_keys_scroll_around_the_focus) {
  screen s;
  open_nested(&s);
  CHECK(!ui_feed_key(&s.f, SPFX_UI_KEY_PAGE_DOWN, 0)); // Nothing has the focus.
  s.focus = ui_id_at(&s.f, "first");
  spfx_ui_invalidate(s.f.ui, s.f.surface);
  ui_step(&s.f);
  CHECK(ui_feed_key(&s.f, SPFX_UI_KEY_PAGE_DOWN, 0));
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 90, 0.001); // A line or so of the last page stays.
  ui_feed_key(&s.f, SPFX_UI_KEY_END, 0);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 320, 0.001);
  ui_feed_key(&s.f, SPFX_UI_KEY_PAGE_UP, 0);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 230, 0.001);
  ui_feed_key(&s.f, SPFX_UI_KEY_HOME, 0);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 0, 0.001);
  ui_fixture_close(&s.f);
}

TEST(a_scrollbar_can_be_dragged_and_pressed) {
  screen s;
  open_nested(&s);
  // The track is the 10 points at the right edge. The thumb is 100 * 100 / 420, about 23.8 of its 100.
  CHECK(ui_feed_pointer(&s.f, SPFX_UI_EVENT_POINTER_DOWN, 95, 5));
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 0, 0.001); // Taking hold of it moves nothing.
  ui_feed_pointer(&s.f, SPFX_UI_EVENT_POINTER_MOVE, 95, 43.1f);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 160, 0.2);                 // Half of the 76.2 it can move.
  ui_feed_pointer(&s.f, SPFX_UI_EVENT_POINTER_MOVE, 190, 500); // Held, though the pointer is elsewhere.
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 320, 0.001);
  ui_feed_pointer(&s.f, SPFX_UI_EVENT_POINTER_UP, 190, 500);
  ui_feed_pointer(&s.f, SPFX_UI_EVENT_POINTER_MOVE, 95, 5);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 320, 0.001);
  ui_click(&s.f, 95, 50); // Beside the thumb, whose middle jumps there.
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 160, 0.2);
  CHECK_INT(s.activated, 0);
  ui_fixture_close(&s.f);
}

TEST(scrollbars_fade_in_while_they_are_of_use) {
  screen s;
  open_nested(&s);
  for (int i = 0; i < 10; i++) ui_step(&s.f);
  CHECK_NEAR(node_at(&s, "outer")->bar_t, 0, 0);
  ui_feed_pointer(&s.f, SPFX_UI_EVENT_POINTER_MOVE, 95, 80);
  for (int i = 0; i < 12; i++) ui_step(&s.f);
  CHECK_NEAR(node_at(&s, "outer")->bar_t, 1, 0);
  CHECK_NEAR(node_at(&s, "outer")->bar_hot_t[UI_Y], 1, 0);
  CHECK_NEAR(node_at(&s, "inner")->bar_t, 0, 0);
  ui_feed_pointer(&s.f, SPFX_UI_EVENT_POINTER_MOVE, 150, 150);
  for (int i = 0; i < 12; i++) ui_step(&s.f);
  CHECK_NEAR(node_at(&s, "outer")->bar_t, 0, 0);
  // Scrolled by a key, they show for a second and then go, though nothing else asks for a build.
  s.reveal = ui_id_at(&s.f, "last");
  spfx_ui_invalidate(s.f.ui, s.f.surface);
  spfx_ui_update_result r = ui_step(&s.f);
  uint64_t scrolled_at = s.f.now;
  int updates = 0;
  while (r.wake_after_ns != SPFX_UI_SLEEP && ++updates < 100) {
    if (r.wake_after_ns > 16000000) {
      CHECK_NEAR(node_at(&s, "outer")->bar_t, 1, 0);
      s.f.now += r.wake_after_ns - 16000000; // ui_step adds the rest.
      CHECK(s.f.now + 16000000 == scrolled_at + 1000000000);
    }
    r = ui_step(&s.f);
  }
  CHECK(updates < 100 && s.f.now > scrolled_at + 1000000000);
  CHECK_NEAR(node_at(&s, "outer")->bar_t, 0, 0);
  ui_fixture_close(&s.f);
}

static void finger(screen *s, spfx_ui_event_type type, float x, float y) {
  spfx_ui_feed(s->f.ui, s->f.surface, &(spfx_ui_event){.type = (uint8_t)type, .x = x, .y = y, .touch = true});
}

TEST(a_finger_scrolls_and_lets_go_with_its_speed) {
  screen s;
  open_nested(&s);
  finger(&s, SPFX_UI_EVENT_POINTER_DOWN, 10, 80); // On "first".
  ui_step(&s.f);
  finger(&s, SPFX_UI_EVENT_POINTER_MOVE, 10, 74);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 0, 0.001); // Within what a tap may move.
  for (int i = 1; i <= 5; i++) {
    finger(&s, SPFX_UI_EVENT_POINTER_MOVE, 10, 74 - 10 * (float)i);
    ui_step(&s.f);
  }
  CHECK_NEAR(scrolled(&s, "outer"), 56, 0.001); // As far as the finger went, slop included.
  finger(&s, SPFX_UI_EVENT_POINTER_UP, 10, 24);
  ui_step(&s.f);
  double before = scrolled(&s, "outer");
  ui_step(&s.f);
  CHECK(scrolled(&s, "outer") > before + 2);
  finger(&s, SPFX_UI_EVENT_POINTER_DOWN, 10, 50); // Stops it.
  ui_step(&s.f);
  before = scrolled(&s, "outer");
  finger(&s, SPFX_UI_EVENT_POINTER_UP, 10, 50);
  for (int i = 0; i < 10; i++) ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), before, 0.001);
  CHECK_INT(s.activated, 0);
  ui_fixture_close(&s.f);
}

TEST(a_glide_ends_by_itself) {
  screen s;
  open_nested(&s);
  finger(&s, SPFX_UI_EVENT_POINTER_DOWN, 10, 80);
  for (int i = 1; i <= 4; i++) {
    finger(&s, SPFX_UI_EVENT_POINTER_MOVE, 10, 80 - 9 * (float)i);
    ui_step(&s.f);
  }
  finger(&s, SPFX_UI_EVENT_POINTER_UP, 10, 44);
  spfx_ui_update_result r = ui_step(&s.f);
  int updates = 0;
  while (r.wake_after_ns != SPFX_UI_SLEEP && ++updates < 1000) {
    s.f.now += BAS_MAX(r.wake_after_ns, 16000000) - 16000000;
    r = ui_step(&s.f);
  }
  CHECK(updates > 5 && updates < 1000);
  double at = scrolled(&s, "outer");
  CHECK(at > 40 && at <= 320);
  ui_fixture_close(&s.f);
}

TEST(a_finger_beside_a_list_that_glided_leaves_it_alone) {
  screen s;
  open_nested(&s);
  finger(&s, SPFX_UI_EVENT_POINTER_DOWN, 10, 80);
  for (int i = 1; i <= 4; i++) {
    finger(&s, SPFX_UI_EVENT_POINTER_MOVE, 10, 80 - 9 * (float)i);
    ui_step(&s.f);
  }
  finger(&s, SPFX_UI_EVENT_POINTER_UP, 10, 44);
  for (int i = 0; i < 300; i++) ui_step(&s.f);
  double before = scrolled(&s, "outer");
  CHECK(before > 40);
  // Nothing of the interface is there: it is the game's.
  CHECK(
      !spfx_ui_feed(s.f.ui, s.f.surface,
                    &(spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_DOWN, .x = 110, .y = 130, .touch = true}));
  ui_step(&s.f);
  for (int i = 1; i <= 6; i++) {
    finger(&s, SPFX_UI_EVENT_POINTER_MOVE, 110, 130 + 10 * (float)i);
    ui_step(&s.f);
  }
  CHECK_NEAR(scrolled(&s, "outer"), before, 0.001);
  finger(&s, SPFX_UI_EVENT_POINTER_UP, 110, 190);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), before, 0.001);
  ui_fixture_close(&s.f);
}

TEST(a_finger_on_a_slider_moves_the_slider) {
  screen s;
  open_nested(&s);
  s.row_drags = true;
  spfx_ui_invalidate(s.f.ui, s.f.surface);
  ui_step(&s.f);
  finger(&s, SPFX_UI_EVENT_POINTER_DOWN, 10, 80);
  finger(&s, SPFX_UI_EVENT_POINTER_MOVE, 10, 30);
  ui_step(&s.f);
  CHECK_NEAR(scrolled(&s, "outer"), 0, 0.001);
  CHECK(ui_inner(&s.f)->active == ui_id_at(&s.f, "first").id);
  ui_fixture_close(&s.f);
}

// ---- Ten million rows ----

#define ROWS 10000000

typedef struct long_list {
  double row;
  double from, to; // Rows built last.
  int builds;
} long_list;

static void build_rows(spfx_ui *ui, void *user) {
  long_list *l = user;
  l->builds++;
  l->row = ui_row_height(ui, ui->building, SPFX_UI_PT(20));
  ui_node *n = ui_open(
      ui, UI_BOX(.id = "list", .width = SPFX_UI_GROW, .height = SPFX_UI_PT(100), .flags = SPFX_UI_SCROLL_Y),
      UI_W_BOX, NULL);
  l->from = floor(n->scroll[UI_Y] / l->row);
  l->to = BAS_MIN(ceil((n->scroll[UI_Y] + 100) / l->row) + 1, ROWS);
  n->decl.extent = l->row * ROWS;
  n->decl.covered_from = l->from * l->row;
  n->decl.covered_to = l->to * l->row;
  for (double i = l->from; i < l->to; i++) {
    ui_node *row = ui_open(
        ui, UI_BOX(.key = (uint64_t)i + 1, .width = SPFX_UI_GROW, .height = SPFX_UI_PT((float)l->row)),
        UI_W_BOX, NULL);
    row->decl.placed_at = true;
    row->decl.at = i * l->row;
    ui_close(ui);
  }
  ui_close(ui);
}

// The rows that were built cover the list, each begins on the pixel where the one before ends, and all are
// equally tall.
static void check_rows(ui_fixture *f, const long_list *l) {
  const ui_surface *s = ui_inner(f);
  const ui_node *list = ui_at(s, ui_at(s, s->root)->first_child);
  double scale = (double)s->scale, bottom = 0;
  int count = 0;
  for (uint32_t i = list->first_child; i; i = ui_at(s, i)->next) {
    spfx_rect r = ui_at(s, i)->rect;
    double top = (double)r.y * scale;
    CHECK_NEAR(top, round(top), 0.01);
    if (count++)
      CHECK_NEAR(top, bottom, 0.01);
    else
      CHECK(r.y <= 0);
    bottom = (double)(r.y + r.h) * scale;
    CHECK_NEAR((double)r.h, l->row, 0.001);
  }
  CHECK(count >= 5 && count <= 8);
  CHECK(bottom >= 100 * scale - 0.01);
}

static void scroll_to(ui_fixture *f, double y) {
  ui_surface *s = ui_inner(f);
  ui_at(s, ui_at(s, s->root)->first_child)->scroll[UI_Y] = y;
  spfx_ui_invalidate(f->ui, f->surface);
  ui_step(f);
}

TEST(ten_million_rows_scroll_by_single_pixels) {
  const float scales[] = {1, 1.25f, 1.5f};
  for (int k = 0; k < 3; k++) {
    ui_fixture f;
    long_list l = {0};
    ui_fixture_open_with(&f, &(spfx_ui_desc){0},
                         &(spfx_ui_surface_desc){.width = 200 * scales[k],
                                                 .height = 100 * scales[k],
                                                 .scale = scales[k],
                                                 .on_demand = true,
                                                 .build = build_rows,
                                                 .user = &l});
    ui_step(&f);
    check_rows(&f, &l);
    double most = l.row * ROWS - 100, pixel = 1 / (double)scales[k];
    const ui_surface *s = ui_inner(&f);
    const ui_node *list = ui_at(s, ui_at(s, s->root)->first_child);
    for (int step = 0; step < 30; step++) {
      double at = most / 2 + step * pixel;
      scroll_to(&f, at);
      check_rows(&f, &l);
      CHECK_NEAR(list->scroll[UI_Y], at, 1e-6);
      CHECK_NEAR(l.from, floor(at / l.row), 1);
    }
    scroll_to(&f, (double)FLT_MAX); // To the end, wherever that is.
    check_rows(&f, &l);
    CHECK_NEAR(list->scroll[UI_Y], most, 1e-6);
    CHECK_NEAR(l.to, ROWS, 0);
    ui_fixture_close(&f);
  }
}
