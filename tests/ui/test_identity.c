// A box is the same box from build to build: state, scrolling and focus follow it and nothing else.
#include "ui_fixture.h"

typedef struct rows {
  uint64_t keys[8];
  int count;
  int marks[8]; // What each row's state said, by place.
  spfx_ui_id ids[8];
} rows;

static void build_rows(spfx_ui *ui, void *user) {
  rows *r = user;
  for (int i = 0; i < r->count; i++) {
    spfx_ui_leaf(ui, UI_BOX(.key = r->keys[i], .height = SPFX_UI_PT(10)));
    r->ids[i] = spfx_ui_last_id(ui);
    int *mark = spfx_ui_state(ui, r->ids[i], sizeof(int));
    r->marks[i] = *mark;
    if (!*mark) *mark = (int)r->keys[i] * 10;
  }
}

TEST(state_follows_a_key_through_reordering_and_filtering) {
  ui_fixture f;
  rows r = {.keys = {1, 2, 3}, .count = 3};
  ui_fixture_open(&f, 100, 100, build_rows, &r);
  ui_step(&f);
  CHECK_INT(r.marks[0], 0);
  spfx_ui_id second = r.ids[1];
  r = (rows){.keys = {3, 2, 1}, .count = 3};
  ui_step(&f);
  CHECK_INT(r.marks[0], 30);
  CHECK_INT(r.marks[1], 20);
  CHECK_INT(r.marks[2], 10);
  CHECK(r.ids[1].id == second.id);
  r = (rows){.keys = {3, 1}, .count = 2}; // Row 2 is filtered out, which ends its state.
  ui_step(&f);
  CHECK_INT(r.marks[1], 10);
  CHECK(spfx_ui_state(f.ui, second, sizeof(int)) == NULL);
  r = (rows){.keys = {2, 3, 1}, .count = 3};
  ui_step(&f);
  CHECK_INT(r.marks[0], 0);
  CHECK_INT(r.marks[1], 30);
  ui_fixture_close(&f);
}

TEST(equal_names_are_told_apart_by_their_order) {
  ui_fixture f;
  rows r = {.keys = {7, 7, 8, 7}, .count = 4};
  ui_fixture_open(&f, 100, 100, build_rows, &r);
  ui_step(&f);
  spfx_ui_id ids[4];
  memcpy(ids, r.ids, sizeof(ids));
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < i; j++) CHECK(ids[i].id != ids[j].id);
  ui_step(&f);
  CHECK(memcmp(ids, r.ids, sizeof(ids)) == 0);
  CHECK_INT(r.marks[3], 70);
  CHECK_INT(f.reports, 0);
  ui_fixture_close(&f);
}

typedef struct two_places {
  bool swap;
  spfx_ui_id a, b;
} two_places;

static void build_places(spfx_ui *ui, void *user) {
  two_places *p = user;
  for (int i = 0; i < 2; i++) {
    bool first = (i == 0) != p->swap;
    spfx_ui_begin(ui, UI_BOX(.id = first ? "a" : "b"));
    spfx_ui_leaf(ui, UI_BOX(.id = "same"));
    *(first ? &p->a : &p->b) = spfx_ui_last_id(ui);
    spfx_ui_end(ui);
  }
}

TEST(a_name_belongs_to_its_parent) {
  ui_fixture f;
  two_places p = {0};
  ui_fixture_open(&f, 100, 100, build_places, &p);
  ui_step(&f);
  two_places before = p;
  CHECK(p.a.id != p.b.id);
  p.swap = true;
  ui_step(&f);
  CHECK(p.a.id == before.a.id && p.b.id == before.b.id);
  ui_fixture_close(&f);
}

static void build_state_sizes(spfx_ui *ui, void *user) {
  bool *ok = user;
  spfx_ui_leaf(ui, NULL);
  spfx_ui_id id = spfx_ui_last_id(ui);
  char *bytes = spfx_ui_state(ui, id, 5);
  ok[0] = bytes && bytes == spfx_ui_state(ui, id, 5);
  ok[1] = spfx_ui_state(ui, id, 6) == NULL;
  ok[2] = spfx_ui_state(ui, (spfx_ui_id){12345}, 5) == NULL && spfx_ui_state(ui, (spfx_ui_id){0}, 5) == NULL;
}

TEST(state_has_one_size) {
  ui_fixture f;
  bool ok[3] = {0};
  ui_fixture_open(&f, 100, 100, build_state_sizes, ok);
  ui_step(&f);
  CHECK(ok[0] && ok[1] && ok[2]);
  ui_fixture_close(&f);
}

// ---- Healing ----

typedef struct toggle {
  const char *text;
  const char *next; // Shown once `rename` builds have run.
  int rename;
  int pressed, activated;
  bool focused, held;
  uint64_t key;
} toggle;

static void build_toggle(spfx_ui *ui, void *user) {
  toggle *t = user;
  if (t->rename && !--t->rename) t->text = t->next;
  spfx_ui_begin(ui, UI_BOX(.flags = SPFX_UI_FOCUS_SCOPE));
  spfx_ui_leaf(ui, UI_BOX(.text = t->text, .key = t->key, .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE,
                          .width = SPFX_UI_PT(50), .height = SPFX_UI_PT(20)));
  spfx_ui_signal s = spfx_ui_get_signal(ui, spfx_ui_last_id(ui));
  t->pressed += s.pressed;
  t->activated += s.activated;
  t->focused = s.focused;
  t->held = s.held;
  spfx_ui_leaf(ui, UI_BOX(.text = "Other", .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE));
  spfx_ui_end(ui);
}

TEST(focus_and_press_move_to_a_box_that_was_renamed) {
  ui_fixture f;
  toggle t = {.text = "Play"};
  ui_fixture_open(&f, 200, 100, build_toggle, &t);
  ui_step(&f);
  ui_feed_pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, 10, 10);
  ui_step(&f);
  CHECK(t.focused && t.held);
  t.text = "Stop";
  ui_step(&f);
  CHECK(t.focused && t.held);
  ui_feed_pointer(&f, SPFX_UI_EVENT_POINTER_UP, 10, 10);
  ui_step(&f);
  CHECK_INT(t.activated, 1);
  ui_fixture_close(&f);
}

TEST(a_press_is_seen_once_even_if_the_box_is_renamed_in_that_build) {
  ui_fixture f;
  toggle t = {.text = "Fire 3", .next = "Fire 2"};
  ui_fixture_open(&f, 200, 100, build_toggle, &t);
  ui_step(&f);
  t.rename = 1; // The very build that is told of the press.
  ui_feed_pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, 10, 10);
  ui_step(&f);
  CHECK_INT(t.pressed, 1);
  ui_step(&f);
  CHECK_INT(t.pressed, 1);
  ui_fixture_close(&f);
}

TEST(a_press_never_moves_to_another_row_of_data) {
  ui_fixture f;
  toggle t = {.text = "Delete", .key = 1};
  ui_fixture_open(&f, 200, 100, build_toggle, &t);
  ui_step(&f);
  ui_feed_pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, 10, 10);
  ui_step(&f);
  CHECK(t.held);
  t.key = 2;
  ui_step(&f);
  CHECK(!t.held);
  ui_feed_pointer(&f, SPFX_UI_EVENT_POINTER_UP, 10, 10);
  ui_step(&f);
  CHECK_INT(t.activated, 0);
  ui_fixture_close(&f);
}

// ---- Scrolling is remembered ----

static void build_pages(spfx_ui *ui, void *user) {
  int page = *(int *)user;
  if (page < 0) return;
  spfx_ui_begin(ui, UI_BOX(.key = (uint64_t)page + 1, .width = SPFX_UI_PT(100), .height = SPFX_UI_PT(50),
                           .flags = SPFX_UI_SCROLL_Y));
  spfx_ui_leaf(ui, UI_BOX(.id = "tall", .width = SPFX_UI_PT(10), .height = SPFX_UI_PT(500)));
  spfx_ui_end(ui);
}

TEST(a_page_that_comes_back_is_scrolled_as_before) {
  ui_fixture f;
  int page = 0;
  ui_fixture_open(&f, 100, 50, build_pages, &page);
  ui_step(&f);
  spfx_ui_feed(f.ui, f.surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_SCROLL, .x = 5, .y = 5, .dy = 2});
  ui_step(&f);
  float y = ui_rect_at(&f, "tall").y;
  CHECK(y < -50);
  page = 1;
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "tall").y, 0, 0);
  page = -1;
  ui_step(&f);
  page = 0;
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "tall").y, y, 0);
  ui_fixture_close(&f);
}

// ---- Limits ----

static void build_many(spfx_ui *ui, void *user) {
  int *counts = user;
  counts[1] = 0;
  for (int i = 0; i < counts[0]; i++) {
    spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_PT(1), .height = SPFX_UI_PT(1)));
    counts[1] += spfx_ui_last_id(ui).id != 0;
    spfx_ui_end(ui);
  }
}

TEST(boxes_beyond_the_limit_are_left_out_and_said_once) {
  ui_fixture f;
  int counts[2] = {70000, 0};
  ui_fixture_open(&f, 100, 100, build_many, counts);
  ui_step(&f);
  ui_step(&f);
  CHECK_INT(counts[1], 65536);
  CHECK_INT(f.reports, 1);
  CHECK_STR(f.code, "ui.too-many-boxes");
  counts[0] = 3;
  ui_step(&f);
  CHECK_INT(ui_inner(&f)->order.count, 4);
  ui_fixture_close(&f);
}

static void build_deep(spfx_ui *ui, void *user) {
  int depth = *(int *)user;
  for (int i = 0; i < depth; i++) spfx_ui_begin(ui, UI_BOX(.id = "d"));
  ui_node *n = ui_open(ui, NULL, UI_W_BOX, "innermost");
  n->decl.value = "a widget may write to any node it gets";
  ui_close(ui);
  for (int i = 0; i < depth; i++) spfx_ui_end(ui);
  spfx_ui_leaf(ui, UI_BOX(.id = "after"));
}

TEST(nesting_too_deep_leaves_out_only_the_innermost) {
  ui_fixture f;
  int depth = 63;
  ui_fixture_open(&f, 100, 100, build_deep, &depth);
  ui_step(&f);
  CHECK_INT(f.reports, 0);
  CHECK_INT(ui_inner(&f)->order.count, 66); // The root, 63, the innermost and the one after.
  depth = 200;
  ui_step(&f);
  CHECK_INT(f.reports, 1);
  CHECK_STR(f.code, "ui.too-deep");
  CHECK_INT(ui_inner(&f)->order.count, 66);
  ui_id_at(&f, "after");
  ui_dump_of(&f);
  ui_fixture_close(&f);
}
