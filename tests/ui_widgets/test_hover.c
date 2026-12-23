// What a resting pointer paints. While keys or a pad lead, nothing looks hovered, or two rows would look
// chosen at once.
#include "helpers.h"

typedef enum kind { LIST, TREE, COMBO, MENU, BUTTONS, KIND_COUNT } kind;

typedef struct app {
  kind kind;
  spfx_ui_tree *tree;
  int index;
} app;

static const char *const names[] = {"One", "Two", "Three", "Four"};

static int64_t child_count(void *user, uint64_t node) {
  (void)user;
  return node ? 0 : 4;
}
static uint64_t child(void *user, uint64_t node, int64_t index) {
  (void)user;
  return node ? 0 : (uint64_t)index + 1;
}
static uint64_t parent_of(void *user, uint64_t node) {
  (void)user;
  (void)node;
  return 0;
}
static const char *name_of(void *user, uint64_t node) {
  (void)user;
  return node >= 1 && node <= 4 ? names[node - 1] : "";
}
static bool is_selected(void *user, uint64_t node) {
  (void)user;
  (void)node;
  return false;
}
static void select_nodes(void *user, const uint64_t *nodes, int64_t count, spfx_ui_select_mode mode) {
  (void)user;
  (void)nodes;
  (void)count;
  (void)mode;
}

static void build(spfx_ui *ui, void *user) {
  app *a = user;
  static const spfx_ui_menu_item items[] = {{.command = 1, .label = "One"},
                                            {.command = 2, .label = "Two"},
                                            {.command = 3, .label = "Three"},
                                            {.command = 4, .label = "Four"}};
  static const spfx_ui_menu_item bar[] = {{.label = "File", .items = items, .count = 4}};
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  if (a->kind == LIST) {
    spfx_ui_list_begin(ui, "Items", &(spfx_ui_list_desc){.box = {.height = SPFX_UI_PT(200)}, .count = 4});
    int64_t row;
    while (spfx_ui_list_next(ui, &row)) spfx_ui_label(ui, names[row], NULL);
    spfx_ui_list_end(ui);
  } else if (a->kind == TREE) {
    spfx_ui_tree_model model = {.child_count = child_count,
                                .child = child,
                                .parent = parent_of,
                                .name = name_of,
                                .selected = is_selected,
                                .select = select_nodes};
    spfx_ui_tree_begin(ui, "Scene", a->tree, &model, NULL);
    spfx_ui_tree_row row;
    while (spfx_ui_tree_next(ui, &row)) spfx_ui_label(ui, name_of(NULL, row.node), NULL);
    spfx_ui_tree_end(ui);
  } else if (a->kind == COMBO) {
    spfx_ui_combo(ui, "Choice", &a->index, names, 4, NULL);
  } else if (a->kind == MENU) {
    spfx_ui_menu_bar(ui, bar, 1);
  } else {
    for (int i = 0; i < 4; i++) spfx_ui_button(ui, names[i], UI_BOX(.style = SPFX_UI_STYLE_QUIET));
  }
  spfx_ui_end(ui);
}

// The row of this number, counted among the boxes that can be chosen in the list, tree, combo or menu.
static const ui_node *row_of(ui_fixture *f, kind k, int index) {
  static const uint8_t widgets[] = {UI_W_ROW, UI_W_TREE_ROW, UI_W_ROW, UI_W_MENU_ITEM, UI_W_BUTTON};
  const ui_surface *s = ui_inner(f);
  for (int i = 0; i < s->order.count; i++) {
    const ui_node *n = ui_at(s, s->order.items[i]);
    // The title in the menu bar is an item too, but not one of the menu's.
    bool title = k == MENU && ui_at(s, n->parent)->decl.widget == UI_W_MENU_BAR;
    if (n->decl.widget == widgets[k] && !title && !index--) return n;
  }
  test_fail(__FILE__, __LINE__, "There is no row %d of kind %d in\n%s", index, k, ui_dump_of(f));
  return ui_at(s, s->root);
}

// Of the fill that covers all of the row, all its parts added up. 0: there is none.
static float lightness(ui_fixture *f, const ui_node *row) {
  const ui_draw_list *list = ui_surface_list(f->ui, f->surface);
  spfx_rect r = row->rect;
  for (uint32_t i = 0; i < list->quad_count; i++) {
    const ui_quad *q = &list->quads[i];
    if (q->kind == UI_QUAD_BOX && q->color[3] > 0 && q->rect[0] == r.x && q->rect[1] == r.y &&
        q->rect[2] == r.x + r.w && q->rect[3] == r.y + r.h)
      return (float)q->color[0] + (float)q->color[1] + (float)q->color[2] + (float)q->color[3];
  }
  return 0;
}

static bool filled(ui_fixture *f, const ui_node *row) {
  return lightness(f, row) > 0;
}

static void faded(ui_fixture *f) {
  for (int i = 0; i < 12; i++) ui_step(f);
}

TEST(a_resting_pointer_paints_nothing_while_keys_or_a_pad_lead) {
  for (kind k = 0; k < KIND_COUNT; k++) {
    for (int pad = 0; pad < 2; pad++) {
      app a = {.kind = k, .tree = spfx_ui_tree_create((spfx_allocator){0})};
      ui_fixture f;
      ui_fixture_open(&f, 300, 300, build, &a);
      settle(&f);
      if (k == COMBO) click(&f, "Choice");
      if (k == MENU) click(&f, "Menu bar/File");
      // An open menu or combo box has the keys already; elsewhere they would go to the game.
      if (k != COMBO && k != MENU) spfx_ui_focus(f.ui, (spfx_ui_id){row_of(&f, k, 1)->id});
      settle(&f);
      const spfx_rect at = row_of(&f, k, 2)->rect;
      float x = at.x + at.w / 2, y = at.y + at.h / 2;
      pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, x, y);
      faded(&f);
      CHECK(filled(&f, row_of(&f, k, 2)));

      if (pad)
        nav(&f, SPFX_UI_NAV_UP);
      else
        press(&f, SPFX_UI_KEY_UP, 0);
      faded(&f);
      CHECK(!filled(&f, row_of(&f, k, 2)));
      pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, x, y); // The system repeats positions; nothing moved.
      faded(&f);
      CHECK(!filled(&f, row_of(&f, k, 2)));

      pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, x + 1, y);
      faded(&f);
      CHECK(filled(&f, row_of(&f, k, 2)));
      ui_fixture_close(&f);
      spfx_ui_tree_destroy(a.tree);
    }
  }
}

// Two things side by side in each row of a list.
static void build_pairs(spfx_ui *ui, void *user) {
  spfx_ui_look still = {.fill = {.token = SPFX_UI_C_SURFACE_1}};
  spfx_ui_style pairs = {.normal = still, .hover = still, .pressed = still};
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  spfx_ui_list_begin(
      ui, "Pairs",
      &(spfx_ui_list_desc){.box = {.height = SPFX_UI_PT(200)},
                           .count = 2,
                           .row_style = *(bool *)user ? spfx_ui_style_set(ui, "pairs", &pairs) : 0});
  int64_t row;
  while (spfx_ui_list_next(ui, &row))
    for (int i = 0; i < 2; i++)
      spfx_ui_button(ui, names[row * 2 + i], UI_BOX(.style = SPFX_UI_STYLE_QUIET, .width = SPFX_UI_GROW));
  spfx_ui_list_end(ui);
  spfx_ui_end(ui);
}

TEST(a_row_with_a_style_of_its_own_lights_up_only_where_the_pointer_is) {
  for (int round = 0; round < 2; round++) {
    bool own = round;
    ui_fixture f;
    ui_fixture_open(&f, 300, 300, build_pairs, &own);
    settle(&f);
    float before = lightness(&f, row_of(&f, LIST, 0));
    const spfx_rect at = row_of(&f, BUTTONS, 1)->rect;
    pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, at.x + at.w / 2, at.y + at.h / 2);
    faded(&f);
    CHECK(filled(&f, row_of(&f, BUTTONS, 1)));
    CHECK(!filled(&f, row_of(&f, BUTTONS, 0)));
    CHECK_INT(lightness(&f, row_of(&f, LIST, 0)) != before, !own);
    ui_fixture_close(&f);
  }
}
