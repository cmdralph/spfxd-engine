// Where a context menu opens, by each way there is of asking for one, and the tooltips of menu items: also of
// disabled ones, which say why something can't be done.
#include "helpers.h"

#include <stdlib.h>

static const spfx_ui_menu_item inside[] = {
    {.command = 21, .label = "Plain"},
    {.command = 22, .label = "Locked", .disabled = true, .tip = "Unlock the layer first"}};
static const spfx_ui_menu_item shut[] = {
    {.command = 41, .label = "Cut", .disabled = true, .tip = "Nothing is chosen"},
    {.command = 42, .label = "Copy", .disabled = true, .tip = "Nothing is chosen to copy"}};
static const spfx_ui_menu_item items[] = {
    {.command = 1, .label = "New", .tip = "Makes an empty one"},
    {.command = 2, .label = "Open", .disabled = true, .tip = "There is nothing to open yet"},
    {.command = 3, .label = "Close", .disabled = true},
    {.label = "Size", .items = inside, .count = 2, .disabled = true, .tip = "Choose a thing first"},
    {.label = "More", .items = inside, .count = 2, .tip = "Other commands"},
    {.label = "Edit", .items = shut, .count = 2},
    {.command = 4, .label = "Save"}};
static const spfx_ui_menu_item bar[] = {
    {.label = "File", .items = items, .count = 7, .tip = "What is done with files"},
    {.label = "Scene", .items = inside, .count = 2, .disabled = true, .tip = "Open a project first"},
    {.label = "Help", .items = inside, .count = 1}};

typedef struct app {
  uint32_t chosen;
  bool bar;
  spfx_ui_surface surface;
  int context, at_pointer, thing_context, thing_at_pointer;
} app;

static void build(spfx_ui *ui, void *user) {
  app *a = user;
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  if (a->bar) {
    uint32_t got = spfx_ui_menu_bar(ui, bar, 3);
    if (got) a->chosen = got;
  }
  spfx_ui_begin(ui, UI_BOX(.pad_x = SPFX_UI_PT(40), .pad_y = SPFX_UI_PT(30), .gap = SPFX_UI_PT(10)));
  spfx_ui_button(ui, "Thing", UI_BOX(.width = SPFX_UI_PT(120)));
  spfx_ui_id thing = spfx_ui_last_id(ui);
  spfx_ui_signal of_thing = spfx_ui_get_signal(ui, thing);
  a->thing_context += of_thing.context;
  a->thing_at_pointer += of_thing.at_pointer;
  uint32_t got = spfx_ui_context_menu(ui, thing, items, 7);
  if (got) a->chosen = got;
  // A "..." button that opens the menu of the box above.
  if (spfx_ui_button(ui, "...", NULL)) spfx_ui_perform(ui, a->surface, thing, SPFX_UI_ACT_MENU, NULL);
  spfx_ui_begin(ui, UI_BOX(.id = "group", .label = "Group", .gap = SPFX_UI_PT(4), .width = SPFX_UI_PT(160)));
  spfx_ui_id group = spfx_ui_last_id(ui);
  spfx_ui_button(ui, "First", NULL);
  spfx_ui_button(ui, "Second", NULL);
  spfx_ui_end(ui);
  got = spfx_ui_context_menu(ui, group, inside, 2);
  if (got) a->chosen = got;
  spfx_ui_button(ui, "Own", NULL);
  spfx_ui_signal own = spfx_ui_get_signal(ui, spfx_ui_last_id(ui));
  if (own.context) {
    a->context++;
    a->at_pointer += own.at_pointer;
    spfx_ui_popup_open(ui, "own");
  }
  if (spfx_ui_popup_begin(ui, "own", NULL)) {
    spfx_ui_button(ui, "Mine", NULL);
    spfx_ui_popup_end(ui);
  }
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

static void open_app(ui_fixture *f, app *a) {
  ui_fixture_open(f, 500, 420, build, a);
  a->surface = f->surface;
  settle(f);
}

static void key(ui_fixture *f, uint32_t k) {
  press(f, k, 0);
  settle(f);
}

// An item's line says `flags` after its name.
static bool item_is(ui_fixture *f, const char *name, const char *flags) {
  char start[64], line[256];
  snprintf(start, sizeof(start), "menuitem \"%s\"", name);
  const char *at = strstr(ui_dump_of(f), start);
  if (!at) return false;
  snprintf(line, sizeof(line), "%.*s", (int)strcspn(at, "["), at);
  return strstr(line, flags) != NULL;
}

// ---- Where a context menu opens ----

// A menu that hangs from a box keeps a small space from it; lists and submenus touch theirs.
static float space(const ui_fixture *f) {
  return spfx_ui_points(f->ui, SPFX_UI_N_SPACE_S);
}

static void check_below(ui_fixture *f, const char *box) {
  spfx_rect r = ui_rect_at(f, box), menu = ui_rect_at(f, "Menu");
  CHECK_NEAR(menu.x, r.x, 1);
  CHECK(space(f) > 2);
  CHECK_NEAR(menu.y, r.y + r.h + space(f), 0.6);
}

// The one popup that is open.
static spfx_rect popup_rect(ui_fixture *f) {
  const ui_surface *s = ui_inner(f);
  CHECK_INT(s->popup_count, 1);
  const ui_node *n = s->popup_count ? ui_node_by_id(s, s->popups[0].id) : NULL;
  CHECK(n);
  return n ? n->rect : (spfx_rect){0};
}

static void away(ui_fixture *f) {
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, 400, 380);
}

static void escape(ui_fixture *f) {
  key(f, SPFX_UI_KEY_ESCAPE);
}

TEST(a_context_menu_opens_at_the_pointer_only_for_a_secondary_click) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  spfx_rect t = ui_rect_at(&f, "Thing");
  secondary_click(&f, t.x + 30, t.y + 5);
  spfx_rect menu = ui_rect_at(&f, "Menu");
  CHECK_NEAR(menu.x, t.x + 30, 1);
  CHECK_NEAR(menu.y, t.y + 5, 1);
  escape(&f);

  away(&f); // The pointer lies elsewhere, and was what moved last.
  CHECK(act(&f, "Thing", SPFX_UI_ACT_MENU, NULL));
  check_below(&f, "Thing");
  escape(&f);

  click(&f, "...");
  check_below(&f, "Thing");
  escape(&f);

  CHECK(act(&f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  away(&f);
  key(&f, SPFX_UI_KEY_MENU);
  check_below(&f, "Thing");
  escape(&f);

  away(&f);
  nav(&f, SPFX_UI_NAV_MENU);
  settle(&f);
  check_below(&f, "Thing");
  ui_fixture_close(&f);
}

TEST(a_menu_asked_for_by_key_hangs_below_the_focused_box_inside_its_target) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  CHECK(act(&f, "First", SPFX_UI_ACT_FOCUS, NULL));
  away(&f);
  key(&f, SPFX_UI_KEY_MENU);
  check_below(&f, "First");
  escape(&f);
  nav(&f, SPFX_UI_NAV_MENU);
  settle(&f);
  check_below(&f, "First");
  escape(&f);
  CHECK(act(&f, "Group", SPFX_UI_ACT_MENU, NULL)); // Performed on the group: below the group.
  check_below(&f, "Group");
  ui_fixture_close(&f);
}

typedef struct tall {
  uint32_t chosen;
} tall;

static void build_tall(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(
      ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW, .id = "scroller", .flags = SPFX_UI_SCROLL_Y));
  spfx_ui_leaf(ui, UI_BOX(.id = "big", .label = "Big", .height = SPFX_UI_PT(900), .width = SPFX_UI_PT(200),
                          .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE));
  spfx_ui_context_menu(ui, spfx_ui_last_id(ui), items, 7);
  spfx_ui_end(ui);
}

TEST(a_menu_of_a_box_larger_than_the_view_opens_inside_the_window) {
  tall a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 300, build_tall, &a);
  settle(&f);
  for (int i = 0; i < 2; i++) {
    CHECK(act(&f, "Big", SPFX_UI_ACT_FOCUS, NULL));
    if (i)
      key(&f, SPFX_UI_KEY_MENU);
    else
      CHECK(act(&f, "Big", SPFX_UI_ACT_MENU, NULL));
    spfx_rect menu = ui_rect_at(&f, "Menu");
    CHECK(menu.y >= 0 && menu.y + menu.h <= 300 && menu.h > 100);
    escape(&f);
  }
  ui_fixture_close(&f);
}

static void build_low(spfx_ui *ui, void *user) {
  int *choice = user;
  static const char *const names[] = {"One", "Two"};
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  spfx_ui_combo(ui, "Choice", choice, names, 2, NULL);
  spfx_ui_leaf(ui, UI_BOX(.height = SPFX_UI_GROW, .id = "room"));
  spfx_ui_button(ui, "Low", NULL);
  spfx_ui_context_menu(ui, spfx_ui_last_id(ui), inside, 2);
  spfx_ui_end(ui);
}

TEST(a_menu_hung_above_its_box_keeps_the_same_space_and_a_list_touches_its_box) {
  int choice = 0;
  ui_fixture f;
  ui_fixture_open(&f, 300, 300, build_low, &choice);
  settle(&f);
  CHECK(act(&f, "Low", SPFX_UI_ACT_MENU, NULL));
  spfx_rect low = ui_rect_at(&f, "Low"), menu = ui_rect_at(&f, "Menu");
  CHECK_NEAR(menu.y + menu.h, low.y - space(&f), 0.6);
  escape(&f);
  spfx_rect combo = ui_rect_at(&f, "Choice");
  click(&f, "Choice");
  CHECK_NEAR(popup_rect(&f).y, combo.y + combo.h, 0.6);
  ui_fixture_close(&f);
}

TEST(a_signal_says_whether_a_context_request_was_at_the_pointer) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  spfx_rect own = ui_rect_at(&f, "Own");
  secondary_click(&f, own.x + 9, own.y + 9);
  CHECK_INT(a.context, 1);
  CHECK_INT(a.at_pointer, 1);
  spfx_rect mine = ui_rect_at(&f, "Mine"); // The program's own popup goes by the same.
  CHECK(mine.x >= own.x + 9 && mine.x < own.x + 29 && mine.y >= own.y + 9 && mine.y < own.y + 29);
  escape(&f);

  CHECK(act(&f, "Thing", SPFX_UI_ACT_MENU, NULL));
  CHECK_INT(a.thing_context, 1);
  CHECK_INT(a.thing_at_pointer, 0);
  escape(&f);
  CHECK(act(&f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_MENU);
  CHECK_INT(a.thing_context, 2);
  CHECK_INT(a.thing_at_pointer, 0);
  escape(&f);
  spfx_rect thing = ui_rect_at(&f, "Thing");
  secondary_click(&f, thing.x + 3, thing.y + 3);
  CHECK_INT(a.thing_context, 3);
  CHECK_INT(a.thing_at_pointer, 1);
  ui_fixture_close(&f);
}

// ---- Tooltips of items ----

static void open_menu(ui_fixture *f) {
  CHECK(act(f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  key(f, SPFX_UI_KEY_MENU);
}

// The tooltip stands beside the menu, not over it.
static void check_beside(ui_fixture *f, const char *menu, const char *tip) {
  spfx_rect m = ui_rect_at(f, menu), t = ui_rect_at(f, tip);
  CHECK(t.x >= m.x + m.w || t.x + t.w <= m.x);
}

TEST(a_disabled_item_shows_its_tip_under_the_pointer) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  open_menu(&f);
  spfx_vec2 p = middle_of(&f, "Menu/Open");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  wait_ms(&f, 1000);
  SEES(&f, "tooltip \"There is nothing to open yet\"");
  check_beside(&f, "Menu", "There is nothing to open yet");
  click_at(&f, p.x, p.y);
  CHECK_INT(a.chosen, 0);
  SEES(&f, "menuitem \"Open\"");
  p = middle_of(&f, "Menu/Close");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  wait_ms(&f, 1000);
  LACKS(&f, "tooltip"); // One without a tip says nothing.
  p = middle_of(&f, "Menu/New");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  wait_ms(&f, 1000);
  SEES(&f, "tooltip \"Makes an empty one\"");
  ui_fixture_close(&f);
}

TEST(arrows_reach_a_disabled_item_with_a_tip_and_cannot_choose_it) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  open_menu(&f);
  CHECK(item_is(&f, "New", " focused"));
  key(&f, SPFX_UI_KEY_DOWN);
  CHECK(item_is(&f, "Open", " focused"));
  CHECK(item_is(&f, "Open", " disabled"));
  wait_ms(&f, 1000);
  SEES(&f, "tooltip \"There is nothing to open yet\"");
  key(&f, SPFX_UI_KEY_ENTER);
  key(&f, ' ');
  nav(&f, SPFX_UI_NAV_ACCEPT);
  settle(&f);
  CHECK(!act(&f, "Menu/Open", SPFX_UI_ACT_ACTIVATE, NULL));
  CHECK_INT(a.chosen, 0);
  CHECK(item_is(&f, "Open", " focused"));
  key(&f, SPFX_UI_KEY_DOWN);
  CHECK(item_is(&f, "Size", " focused")); // Past the one without a tip.
  key(&f, SPFX_UI_KEY_RIGHT);
  key(&f, SPFX_UI_KEY_ENTER);
  nav(&f, SPFX_UI_NAV_RIGHT);
  settle(&f);
  LACKS(&f, "menuitem \"Plain\""); // A disabled submenu stays shut.
  CHECK(item_is(&f, "Size", " focused"));
  key(&f, SPFX_UI_KEY_UP);
  CHECK(item_is(&f, "Open", " focused"));
  key(&f, SPFX_UI_KEY_LEFT);
  CHECK(item_is(&f, "Open", " focused"));
  write_text(&f, "o"); // Typing still passes what can't be chosen.
  settle(&f);
  CHECK(item_is(&f, "Open", " focused"));
  write_text(&f, "s");
  settle(&f);
  CHECK(item_is(&f, "Save", " focused"));
  ui_fixture_close(&f);
}

TEST(a_submenu_reaches_its_disabled_items_too) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  open_menu(&f);
  write_text(&f, "m");
  settle(&f);
  wait_ms(&f, 1000);
  SEES(&f, "tooltip \"Other commands\"");
  key(&f, SPFX_UI_KEY_RIGHT);
  wait_ms(&f, 1000);
  LACKS(&f, "Other commands"); // Not over what it opened.
  CHECK(item_is(&f, "Plain", " focused"));
  key(&f, SPFX_UI_KEY_DOWN);
  CHECK(item_is(&f, "Locked", " focused"));
  wait_ms(&f, 1000);
  SEES(&f, "tooltip \"Unlock the layer first\"");
  key(&f, SPFX_UI_KEY_LEFT);
  CHECK(item_is(&f, "More", " focused"));

  write_text(&f, "e");
  settle(&f);
  key(&f, SPFX_UI_KEY_RIGHT); // Nothing in it can be chosen, and the keys still go in.
  CHECK(item_is(&f, "Cut", " focused"));
  wait_ms(&f, 1000);
  SEES(&f, "tooltip \"Nothing is chosen\"");
  key(&f, SPFX_UI_KEY_DOWN);
  CHECK(item_is(&f, "Copy", " focused"));
  key(&f, SPFX_UI_KEY_LEFT);
  CHECK(item_is(&f, "Edit", " focused"));
  CHECK_INT(a.chosen, 0);
  ui_fixture_close(&f);
}

TEST(the_menu_bar_shows_tips_and_walks_past_a_disabled_title_that_has_one) {
  app a = {.bar = true};
  ui_fixture f;
  open_app(&f, &a);
  spfx_vec2 p = middle_of(&f, "Menu bar/Scene");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  wait_ms(&f, 1000);
  SEES(&f, "tooltip \"Open a project first\"");
  click_at(&f, p.x, p.y);
  LACKS(&f, "menuitem \"Plain\"");
  away(&f);

  click(&f, "Menu bar/File");
  spfx_rect title = ui_rect_at(&f, "Menu bar/File");
  // The bar's menus touch it, as lists and submenus do.
  CHECK_NEAR(popup_rect(&f).y, title.y + title.h, 0.6);
  wait_ms(&f, 1000);
  LACKS(&f, "What is done with files"); // Its menu is open below it.
  key(&f, SPFX_UI_KEY_RIGHT);
  CHECK(item_is(&f, "Scene", " focused"));
  LACKS(&f, "menuitem \"Plain\"");
  LACKS(&f, "menuitem \"New\"");
  wait_ms(&f, 1000);
  SEES(&f, "tooltip \"Open a project first\"");
  key(&f, SPFX_UI_KEY_ENTER);
  key(&f, SPFX_UI_KEY_DOWN);
  LACKS(&f, "menuitem \"Plain\"");
  key(&f, SPFX_UI_KEY_RIGHT);
  SEES(&f, "menuitem \"Help\" expanded");
  SEES(&f, "menuitem \"Plain\"");
  key(&f, SPFX_UI_KEY_LEFT);
  CHECK(item_is(&f, "Scene", " focused"));
  key(&f, SPFX_UI_KEY_LEFT);
  SEES(&f, "menuitem \"New\"");
  CHECK_INT(a.chosen, 0);
  ui_fixture_close(&f);
}
