// Rows that hold several things side by side: each thing is known by its own key, in whatever row it stands.
#include "helpers.h"

typedef struct grid {
  int first;  // Cells before this one have gone, and the others moved up.
  int across; // Cells in a row.
  bool keyed_cells;
  spfx_ui_id one; // The cell called "cell 7", as built last.
} grid;

#define CELLS 12

static void grid_build(spfx_ui *ui, void *user) {
  grid *g = user;
  int count = CELLS - g->first;
  spfx_ui_list_begin(
      ui, "Items",
      &(spfx_ui_list_desc){.count = (count + g->across - 1) / g->across, .keyed_cells = g->keyed_cells});
  int64_t row;
  while (spfx_ui_list_next(ui, &row)) {
    spfx_ui_begin(ui, UI_BOX(.id = "row", .layout = SPFX_UI_ROW, .width = SPFX_UI_GROW));
    for (int c = 0; c < g->across && row * g->across + c < count; c++) {
      int cell = g->first + (int)row * g->across + c;
      char text[32];
      snprintf(text, sizeof(text), "cell %d", cell);
      spfx_ui_leaf(ui, UI_BOX(.id = "cell",
                              .key = (uint64_t)cell + 1, // The same numbers as the rows have of their own.
                              .text = text, .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE,
                              .width = SPFX_UI_PT(60)));
      if (cell == 7) g->one = spfx_ui_last_id(ui);
    }
    spfx_ui_end(ui);
  }
  spfx_ui_list_end(ui);
}

static void open_grid(ui_fixture *f, grid *g) {
  ui_fixture_open(f, 300, 340, grid_build, g);
  settle(f);
}

static void press_on_seven(ui_fixture *f, grid *g) {
  spfx_rect r = spfx_ui_rect_of(f->ui, g->one);
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, r.x + r.w / 2, r.y + r.h / 2);
  pointer(f, SPFX_UI_EVENT_POINTER_DOWN, r.x + r.w / 2, r.y + r.h / 2);
}

static void move_up(ui_fixture *f, grid *g) {
  g->first = 4; // "cell 7" comes up a row and lands in the other column.
  spfx_ui_invalidate(f->ui, f->surface);
  settle(f);
}

TEST(a_cell_keeps_the_keyboard_and_a_press_in_another_row) {
  grid g = {.across = 2, .keyed_cells = true};
  ui_fixture f;
  open_grid(&f, &g);
  spfx_ui_id before = g.one;
  press_on_seven(&f, &g);
  spfx_ui_focus(f.ui, g.one);
  settle(&f);
  CHECK(spfx_ui_get_signal(f.ui, g.one).held);
  move_up(&f, &g);
  CHECK(g.one.id == before.id);
  CHECK(spfx_ui_get_signal(f.ui, g.one).focused);
  CHECK(spfx_ui_get_signal(f.ui, g.one).held);
  ui_fixture_close(&f);
}

// Without being asked, a box is known by where it stands, as everywhere.
TEST(a_cell_without_that_is_another_box_in_another_row) {
  grid g = {.across = 2};
  ui_fixture f;
  open_grid(&f, &g);
  spfx_ui_id before = g.one;
  press_on_seven(&f, &g);
  move_up(&f, &g);
  CHECK(g.one.id != before.id);
  CHECK(!spfx_ui_get_signal(f.ui, g.one).held);
  ui_fixture_close(&f);
}

// ---- What a cell holds ----

typedef struct nest {
  int first;
  spfx_ui_id cell[4], part[4]; // Each cell, and what the first row of the list in it holds.
} nest;

static void nest_build(spfx_ui *ui, void *user) {
  static const spfx_ui_menu_item items[] = {{.command = 1, .label = "One"},
                                            {.command = 2, .label = "Two"},
                                            {.command = 3, .label = "Three"},
                                            {.command = 4, .label = "Four"}};
  nest *g = user;
  spfx_ui_list_begin(ui, "Items", &(spfx_ui_list_desc){.count = 4 - g->first, .keyed_cells = true});
  int64_t row, part;
  while (spfx_ui_list_next(ui, &row)) {
    int cell = g->first + (int)row;
    spfx_ui_begin(ui, UI_BOX(.id = "cell", .key = (uint64_t)cell + 1, .height = SPFX_UI_PT(50),
                             .width = SPFX_UI_PT(200), .flags = SPFX_UI_CLICKABLE));
    g->cell[cell] = spfx_ui_last_id(ui);
    spfx_ui_list_begin(
        ui, "Parts",
        &(spfx_ui_list_desc){.box = {.height = SPFX_UI_PT(50), .width = SPFX_UI_PT(80)}, .count = 2});
    while (spfx_ui_list_next(ui, &part)) {
      spfx_ui_label(ui, "part", NULL);
      if (!part) g->part[cell] = spfx_ui_last_id(ui);
    }
    spfx_ui_list_end(ui);
    spfx_ui_context_menu(ui, g->cell[cell], items, 4);
    spfx_ui_end(ui);
  }
  spfx_ui_list_end(ui);
}

TEST(what_a_list_or_a_menu_in_a_cell_holds_is_no_cell) {
  nest g = {0};
  ui_fixture f;
  ui_fixture_open(&f, 300, 340, nest_build, &g);
  settle(&f);
  nest before = g;
  CHECK(g.part[2].id != 0 && g.part[2].id != g.part[1].id && g.part[2].id != g.cell[0].id);
  CHECK(spfx_ui_perform(f.ui, f.surface, g.cell[0], SPFX_UI_ACT_MENU, NULL));
  settle(&f);
  SEES(&f, "menuitem \"Four\"");
  for (int i = 0; i < 4; i++) CHECK(g.cell[i].id == before.cell[i].id);
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  g.first = 1; // The rows of the lists within go up with their cells.
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  for (int i = 1; i < 4; i++) {
    CHECK(g.cell[i].id == before.cell[i].id);
    CHECK(g.part[i].id == before.part[i].id);
  }
  ui_fixture_close(&f);
}

// ---- A tooltip that only says the words again ----

typedef struct words {
  float width, height;
} words;

static void words_build(spfx_ui *ui, void *user) {
  words *w = user;
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .gap = SPFX_UI_PT(20)));
  spfx_ui_label(ui, "Massive iron door",
                UI_BOX(.id = "name", .tip = "Massive iron door", .width = SPFX_UI_PT(w->width)));
  spfx_ui_label(ui, "F2", UI_BOX(.id = "key", .tip = "Rename", .width = SPFX_UI_PT(40)));
  spfx_ui_size high = w->height > 0 ? SPFX_UI_PT(w->height) : (spfx_ui_size){0};
  spfx_ui_label(ui, "A door of iron that nobody has opened for years",
                UI_BOX(.id = "story", .tip = "A door of iron that nobody has opened for years",
                       .width = SPFX_UI_PT(120), .height = high, .flags = SPFX_UI_WRAP));
  spfx_ui_end(ui);
}

static void rest_on(ui_fixture *f, const char *path) {
  spfx_vec2 p = middle_of(f, path);
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  wait_ms(f, 1500);
}

TEST(a_tip_that_repeats_the_words_shows_only_while_they_are_cut) {
  words w = {.width = 200};
  ui_fixture f;
  ui_fixture_open(&f, 300, 200, words_build, &w);
  settle(&f);
  rest_on(&f, "name");
  LACKS(&f, "tooltip");
  rest_on(&f, "key"); // One that says something else shows however much room there is.
  SEES(&f, "tooltip \"Rename\"");
  w.width = 50;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  rest_on(&f, "name");
  SEES(&f, "tooltip \"Massive iron door\"");
  w.width = 200; // Room again, and it goes.
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  rest_on(&f, "name");
  LACKS(&f, "tooltip");
  rest_on(&f, "story"); // On several lines, and all of them show.
  LACKS(&f, "tooltip");
  w.height = 20; // Room for the first of them.
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  rest_on(&f, "story");
  SEES(&f, "tooltip \"A door of iron");
  ui_fixture_close(&f);
}
