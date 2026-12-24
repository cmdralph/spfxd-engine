// Popups, menus and tooltips: where they open, how they close and give the focus back, and what a menu
// returns by pointer, keys and pad.
#include "helpers.h"

#include <stdlib.h>

static const spfx_ui_menu_item more[] = {{.command = 21, .label = "Large"},
                                         {.command = 22, .label = "Small"}};
static const spfx_ui_menu_item file_items[] = {
    {.command = 1, .label = "New", .mods = SPFX_UI_MOD_PRIMARY, .key = 'n'},
    {.command = 2, .label = "Open", .mods = SPFX_UI_MOD_PRIMARY, .key = 'o', .disabled = true},
    {0},
    {.label = "Size", .items = more, .count = 2},
    {.command = 3, .label = "Save", .checked = true}};
static const spfx_ui_menu_item edit_items[] = {{.command = 11, .label = "Undo"}};
static const spfx_ui_menu_item bar[] = {{.label = "File", .items = file_items, .count = 5},
                                        {.label = "Edit", .items = edit_items, .count = 1},
                                        {.command = 30, .label = "Help"}};

typedef struct app {
  uint32_t chosen;
  int choices, inside;
  bool closing, bar;
  spfx_rect button_at; // Where "Open" sits, as padding from the top left.
} app;

static void build(spfx_ui *ui, void *user) {
  app *a = user;
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  if (a->bar) {
    uint32_t got = spfx_ui_menu_bar(ui, bar, 3);
    if (got) a->chosen = got, a->choices++;
  }
  spfx_ui_begin(ui, UI_BOX(.layout = SPFX_UI_ROW, .id = "place", .height = SPFX_UI_PT(a->button_at.y + 30)));
  spfx_ui_leaf(ui, UI_BOX(.width = SPFX_UI_PT(a->button_at.x), .id = "left"));
  spfx_ui_begin(ui, UI_BOX(.id = "holder"));
  spfx_ui_leaf(ui, UI_BOX(.height = SPFX_UI_PT(a->button_at.y), .id = "above"));
  if (spfx_ui_button(ui, "Open", UI_BOX(.tip = "Opens the little window"))) spfx_ui_popup_open(ui, "little");
  if (spfx_ui_popup_begin(ui, "little", NULL)) {
    a->inside += spfx_ui_button(ui, "Inside", NULL);
    if (spfx_ui_button(ui, "Done", NULL)) spfx_ui_popup_close(ui);
    spfx_ui_popup_end(ui);
  }
  spfx_ui_end(ui);
  spfx_ui_end(ui);
  spfx_ui_button(ui, "Thing", NULL);
  uint32_t got = spfx_ui_context_menu(ui, spfx_ui_last_id(ui), file_items, 5);
  if (got) a->chosen = got, a->choices++;
  spfx_ui_end(ui);
}

static void open_app(ui_fixture *f, app *a) {
  ui_fixture_open(f, 400, 340, build, a);
  settle(f);
}

static void escape(ui_fixture *f) {
  press(f, SPFX_UI_KEY_ESCAPE, 0);
  settle(f);
}

static void key(ui_fixture *f, uint32_t k) {
  press(f, k, 0);
  settle(f);
}

// An item's line says `flags` after its name and shortcut, which is written differently on each system.
static bool item_is(ui_fixture *f, const char *name, const char *flags) {
  char start[64], line[256];
  snprintf(start, sizeof(start), "menuitem \"%s\"", name);
  const char *at = strstr(ui_dump_of(f), start);
  if (!at) return false;
  snprintf(line, sizeof(line), "%.*s", (int)strcspn(at, "["), at);
  return strstr(line, flags) != NULL;
}

// ---- Popups ----

TEST(a_popup_opens_at_the_pointer_and_closes_by_escape_and_outside_press) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  spfx_rect b = ui_rect_at(&f, "Open");
  click_at(&f, b.x + 5, b.y + 5);
  SEES(&f, "button \"Inside\"");
  spfx_rect in = ui_rect_at(&f, "Inside");
  CHECK(in.x >= b.x + 5 && in.x < b.x + 25 && in.y >= b.y + 5 && in.y < b.y + 25);
  click(&f, "Inside");
  CHECK_INT(a.inside, 1);
  escape(&f);
  LACKS(&f, "Inside");
  click(&f, "Open");
  SEES(&f, "Inside");
  click_at(&f, 390, 330);
  LACKS(&f, "Inside");
  ui_fixture_close(&f);
}

TEST(a_popup_opened_by_keys_lies_below_and_gives_the_focus_back) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  CHECK(act(&f, "Open", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_ENTER);
  spfx_rect b = ui_rect_at(&f, "Open"), in = ui_rect_at(&f, "Inside");
  CHECK_NEAR(in.x, b.x + 8, 1); // The popup keeps off the edge, and its content off the popup's.
  // Below its box with a space between, and then its content's own margin.
  float space = spfx_ui_points(f.ui, SPFX_UI_N_SPACE_S);
  CHECK_NEAR(in.y, b.y + b.h + space + spfx_ui_points(f.ui, SPFX_UI_N_SPACE_XS), 0.6);
  escape(&f);
  LACKS(&f, "Inside");
  SEES(&f, "button \"Open\" focused");
  key(&f, SPFX_UI_KEY_ENTER);
  CHECK(act(&f, "Done", SPFX_UI_ACT_ACTIVATE, NULL));
  LACKS(&f, "Inside");
  SEES(&f, "button \"Open\" focused");
  ui_fixture_close(&f);
}

TEST(a_popup_stays_on_screen) {
  app a = {.button_at = {.x = 340, .y = 270}};
  ui_fixture f;
  open_app(&f, &a);
  click(&f, "Open");
  spfx_rect in = ui_rect_at(&f, "Inside"), done = ui_rect_at(&f, "Done");
  CHECK(in.x >= 0 && in.x + in.w <= 400 && done.y + done.h <= 340 && in.y >= 0);
  ui_fixture_close(&f);
}

typedef struct escapes {
  int outside, inside; // How often a shortcut for Escape fired there.
  bool inner;          // The popup has one of its own.
} escapes;

static void build_escapes(spfx_ui *ui, void *user) {
  escapes *e = user;
  e->outside += spfx_ui_shortcut(ui, 0, SPFX_UI_KEY_ESCAPE); // Of the whole window.
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  if (spfx_ui_button(ui, "Open", NULL)) spfx_ui_popup_open(ui, "little");
  if (spfx_ui_popup_begin(ui, "little", NULL)) {
    if (e->inner) e->inside += spfx_ui_shortcut(ui, 0, SPFX_UI_KEY_ESCAPE);
    spfx_ui_button(ui, "Inside", NULL);
    spfx_ui_popup_end(ui);
  }
  spfx_ui_end(ui);
}

TEST(escape_closes_a_popup_before_a_shortcut_of_what_lies_behind_it) {
  escapes e = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 340, build_escapes, &e);
  settle(&f);
  escape(&f);
  CHECK_INT(e.outside, 1);
  click(&f, "Open");
  SEES(&f, "Inside");
  escape(&f);
  LACKS(&f, "Inside");
  CHECK_INT(e.outside, 1);
  escape(&f);
  CHECK_INT(e.outside, 2);

  e.inner = true; // What the popup itself does with Escape goes first.
  click(&f, "Open");
  escape(&f);
  SEES(&f, "Inside");
  CHECK_INT(e.inside, 1);
  CHECK_INT(e.outside, 2);
  ui_fixture_close(&f);
}

// ---- Context menus ----

static void open_context(ui_fixture *f) {
  spfx_vec2 p = middle_of(f, "Thing");
  secondary_click(f, p.x, p.y);
}

TEST(a_context_menu_returns_the_chosen_command_once) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  open_context(&f);
  SEES(&f, "menu \"Menu\"");
  SEES(&f, "menuitem \"New\"");
  SEES(&f, "menuitem \"Save\" checked");
  CHECK(item_is(&f, "Open", " disabled"));
  click(&f, "Menu/New");
  CHECK_INT(a.chosen, 1);
  CHECK_INT(a.choices, 1);
  LACKS(&f, "menuitem");
  ui_fixture_close(&f);
}

TEST(a_disabled_item_does_nothing) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  open_context(&f);
  spfx_rect r = ui_rect_at(&f, "Menu/Open");
  click_at(&f, r.x + 4, r.y + 4);
  CHECK_INT(a.choices, 0);
  SEES(&f, "menuitem \"New\"");
  CHECK(!act(&f, "Menu/Open", SPFX_UI_ACT_ACTIVATE, NULL));
  CHECK_INT(a.choices, 0);
  ui_fixture_close(&f);
}

TEST(a_menu_is_walked_by_keys_and_pad) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  CHECK(act(&f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_MENU);
  CHECK(item_is(&f, "New", " focused selected"));
  key(&f, SPFX_UI_KEY_DOWN);
  CHECK(item_is(&f, "Size", " focused")); // Past the disabled one and the line.
  key(&f, SPFX_UI_KEY_RIGHT);
  CHECK(item_is(&f, "Large", " focused"));
  key(&f, SPFX_UI_KEY_LEFT);
  LACKS(&f, "Large");
  CHECK(item_is(&f, "Size", " focused"));
  nav(&f, SPFX_UI_NAV_RIGHT);
  settle(&f);
  nav(&f, SPFX_UI_NAV_DOWN);
  settle(&f);
  nav(&f, SPFX_UI_NAV_ACCEPT);
  settle(&f);
  CHECK_INT(a.chosen, 22);
  CHECK_INT(a.choices, 1);
  LACKS(&f, "menuitem");
  SEES(&f, "button \"Thing\" focused");
  ui_fixture_close(&f);
}

TEST(escape_closes_one_menu_at_a_time_and_typing_finds_an_item) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  CHECK(act(&f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_MENU);
  write_text(&f, "s");
  settle(&f);
  CHECK(item_is(&f, "Size", " focused"));
  write_text(&f, "s");
  settle(&f);
  CHECK(item_is(&f, "Save", " focused"));
  write_text(&f, "q");
  settle(&f);
  CHECK(item_is(&f, "Save", " focused"));
  write_text(&f, "s");
  settle(&f);
  key(&f, SPFX_UI_KEY_RIGHT);
  SEES(&f, "Large");
  escape(&f);
  LACKS(&f, "Large");
  CHECK(item_is(&f, "Size", " focused"));
  escape(&f);
  LACKS(&f, "menuitem");
  SEES(&f, "button \"Thing\" focused");
  CHECK_INT(a.choices, 0);
  ui_fixture_close(&f);
}

TEST(a_submenu_opens_after_the_pointer_rests) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  open_context(&f);
  spfx_vec2 p = middle_of(&f, "Menu/Size");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  LACKS(&f, "Large");
  wait_ms(&f, 300);
  SEES(&f, "menuitem \"Large\"");
  spfx_rect item = ui_rect_at(&f, "Menu/Size"), sub = ui_rect_at(&f, "Large");
  CHECK(sub.x >= item.x + item.w || sub.x + sub.w <= item.x);
  p = middle_of(&f, "Menu/New");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  SEES(&f, "Large");
  wait_ms(&f, 300);
  LACKS(&f, "Large");
  p = middle_of(&f, "Menu/Size");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  wait_ms(&f, 300);
  click(&f, "Small");
  CHECK_INT(a.chosen, 22);
  LACKS(&f, "menuitem");
  ui_fixture_close(&f);
}

// ---- The menu bar ----

TEST(the_bar_opens_by_click_and_switches_under_the_pointer) {
  app a = {.bar = true};
  ui_fixture f;
  open_app(&f, &a);
  SEES(&f, "menuitem \"File\" collapsed");
  click(&f, "Menu bar/File");
  SEES(&f, "menuitem \"File\" expanded");
  SEES(&f, "menuitem \"New\"");
  spfx_vec2 p = middle_of(&f, "Menu bar/Edit");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  settle(&f);
  SEES(&f, "menuitem \"Undo\"");
  LACKS(&f, "menuitem \"New\"");
  click(&f, "Undo");
  CHECK_INT(a.chosen, 11);
  LACKS(&f, "Undo");
  click(&f, "Menu bar/Help");
  CHECK_INT(a.chosen, 30);
  CHECK_INT(a.choices, 2);
  ui_fixture_close(&f);
}

TEST(left_and_right_step_along_the_bar) {
  app a = {.bar = true};
  ui_fixture f;
  open_app(&f, &a);
  CHECK(act(&f, "Menu bar/File", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_DOWN);
  CHECK(item_is(&f, "New", " focused"));
  key(&f, SPFX_UI_KEY_RIGHT);
  CHECK(item_is(&f, "Undo", " focused"));
  key(&f, SPFX_UI_KEY_RIGHT); // Help has no menu, so it goes around.
  CHECK(item_is(&f, "New", " focused"));
  key(&f, SPFX_UI_KEY_LEFT);
  CHECK(item_is(&f, "Undo", " focused"));
  escape(&f);
  LACKS(&f, "Undo");
  CHECK(item_is(&f, "Edit", " focused"));
  ui_fixture_close(&f);
}

TEST(shortcuts_work_while_the_menus_are_closed) {
  app a = {.bar = true};
  ui_fixture f;
  open_app(&f, &a);
  press(&f, 'n', SPFX_UI_MOD_PRIMARY);
  settle(&f);
  CHECK_INT(a.chosen, 1);
  CHECK_INT(a.choices, 1);
  press(&f, 'o', SPFX_UI_MOD_PRIMARY);
  settle(&f);
  CHECK_INT(a.choices, 1);
  ui_fixture_close(&f);
}

TEST(a_shortcut_is_written_as_the_system_does) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  char text[64];
#ifdef __APPLE__
  const char *save = "Cmd+Shift+S"; // Words, since only the system's fonts have the symbols.
#else
  const char *save = "Ctrl+Shift+S";
#endif
  size_t length = spfx_ui_chord_text(f.ui, SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_SHIFT, 's', text, sizeof(text));
  CHECK_STR(text, save);
  CHECK_INT(length, strlen(save));
  spfx_ui_chord_text(f.ui, 0, SPFX_UI_KEY_F1 + 4, text, sizeof(text));
  CHECK_STR(text, "F5");
  spfx_ui_chord_text(f.ui, 0, SPFX_UI_KEY_PAGE_UP, text, sizeof(text));
  CHECK_STR(text, "Page Up");
  spfx_ui_chord_text(f.ui, 0, 0xE9, text, sizeof(text));
  CHECK_STR(text, "\xC3\xA9");
  spfx_ui_chord_text(f.ui, 0, 0xD800, text, sizeof(text)); // Not a character.
  CHECK_STR(text, "");
  CHECK_INT(spfx_ui_chord_text(f.ui, 0, SPFX_UI_KEY_HOME, text, 3), 4);
  CHECK_STR(text, "Ho");
  CHECK_INT(spfx_ui_chord_text(f.ui, 0, SPFX_UI_KEY_HOME, NULL, 0), 4);
  ui_fixture_close(&f);
}

// ---- Tooltips ----

TEST(a_tooltip_shows_after_a_rest_and_goes_on_a_press) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  spfx_vec2 p = middle_of(&f, "Open"), away = {390, 330};
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  LACKS(&f, "tooltip");
  wait_ms(&f, 600);
  SEES(&f, "tooltip \"Opens the little window\"");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, away.x, away.y);
  settle(&f);
  LACKS(&f, "tooltip");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  settle(&f);
  SEES(&f, "tooltip"); // Still warm, so there is no wait.
  click_at(&f, p.x, p.y);
  LACKS(&f, "tooltip");
  wait_ms(&f, 600);
  LACKS(&f, "tooltip");
  ui_fixture_close(&f);
}

TEST(a_tooltip_shows_for_the_keyboard_and_keeps_off_the_edges) {
  app a = {.button_at = {.x = 340, .y = 270}};
  ui_fixture f;
  open_app(&f, &a);
  CHECK(act(&f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_TAB, SPFX_UI_MOD_SHIFT);
  settle(&f);
  SEES(&f, "button \"Open\" focused");
  wait_ms(&f, 600);
  ui_surface *s = ui_inner(&f);
  const ui_node *tip = ui_node_by_id(s, ui_id_at(&f, "Opens the little window").id);
  CHECK(tip != NULL);
  float margin = spfx_ui_points(f.ui, SPFX_UI_N_SPACE_S);
  spfx_rect r = tip->rect, b = ui_rect_at(&f, "Open");
  CHECK(r.x >= margin - 0.5f && r.x + r.w <= 400 - margin + 0.5f);
  CHECK(r.y >= margin - 0.5f && r.y + r.h <= 340 - margin + 0.5f);
  CHECK(r.y + r.h <= b.y || r.y >= b.y + b.h); // Never over its own box.
  ui_fixture_close(&f);
}

// ---- The window's edges ----

static void corner_build(spfx_ui *ui, void *user) {
  app *a = user;
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  if (spfx_ui_button(ui, "Huge", NULL)) spfx_ui_popup_open(ui, "huge");
  if (spfx_ui_popup_begin(ui, "huge", UI_BOX(.width = SPFX_UI_PT(900)))) {
    for (int i = 0; i < 30; i++) {
      char name[32];
      snprintf(name, sizeof(name), "Line %d", i);
      spfx_ui_button(ui, name, NULL);
    }
    spfx_ui_popup_end(ui);
  }
  spfx_ui_spacer(ui);
  spfx_ui_button(ui, "Bottom", UI_BOX(.width = SPFX_UI_GROW));
  uint32_t got = spfx_ui_context_menu(ui, spfx_ui_last_id(ui), file_items, 5);
  if (got) a->chosen = got, a->choices++;
  spfx_ui_end(ui);
}

TEST(menus_and_popups_keep_off_every_edge_of_the_window) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 300, 200, corner_build, &a);
  settle(&f);
  float xs = spfx_ui_points(f.ui, SPFX_UI_N_SPACE_XS);
  secondary_click(&f, 1, 199); // In the bottom left corner.
  spfx_rect menu = ui_rect_at(&f, "Menu");
  CHECK_NEAR(menu.x, xs, 0.01);
  CHECK(menu.y + menu.h <= 200 - xs);
  escape(&f);
  CHECK(act(&f, "Huge", SPFX_UI_ACT_ACTIVATE, NULL));
  ui_surface *s = ui_inner(&f);
  const ui_node *popup = NULL;
  for (int i = 0; i < s->order.count; i++) {
    const ui_node *n = ui_at(s, s->order.items[i]);
    if (n->decl.widget == UI_W_POPUP) popup = n;
  }
  CHECK(popup != NULL);
  CHECK_RECT(popup->rect, xs, xs, 300 - 2 * xs, 200 - 2 * xs);
  CHECK(popup->content[UI_Y] > popup->size[UI_Y]); // It scrolls.
  ui_fixture_close(&f);
}

TEST(a_submenu_at_the_edge_stays_inside_the_margin) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 200, corner_build, &a);
  settle(&f);
  float xs = spfx_ui_points(f.ui, SPFX_UI_N_SPACE_XS);
  secondary_click(&f, 399, 199);
  spfx_rect menu = ui_rect_at(&f, "Menu");
  CHECK(menu.x + menu.w <= 400 - xs && menu.y + menu.h <= 200 - xs);
  click(&f, "Menu/Size");
  spfx_vec2 p = middle_of(&f, "Large");
  ui_surface *s = ui_inner(&f);
  int menus = 0;
  for (int i = 0; i < s->order.count; i++) {
    const ui_node *n = ui_at(s, s->order.items[i]);
    if (n->decl.widget != UI_W_MENU) continue;
    menus++;
    CHECK(n->rect.x >= xs && n->rect.y >= xs);
    CHECK(n->rect.x + n->rect.w <= 400 - xs && n->rect.y + n->rect.h <= 200 - xs);
  }
  CHECK_INT(menus, 2);
  click_at(&f, p.x, p.y);
  CHECK_INT(a.chosen, 21);
  ui_fixture_close(&f);
}

// ---- A resting pointer is no choice ----

static void rest_on(ui_fixture *f, const char *path) {
  spfx_vec2 p = middle_of(f, path);
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  settle(f);
}

static void nudge_pointer(ui_fixture *f, const char *path) {
  spfx_vec2 p = middle_of(f, path);
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, p.x + 2, p.y);
  settle(f);
}

TEST(keys_open_a_submenu_while_the_pointer_rests_on_another_item) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  open_context(&f);
  rest_on(&f, "Menu/Save");
  CHECK(item_is(&f, "Save", " focused"));
  key(&f, SPFX_UI_KEY_UP);
  CHECK(item_is(&f, "Size", " focused"));
  key(&f, SPFX_UI_KEY_RIGHT);
  wait_ms(&f, 600);
  CHECK(item_is(&f, "Large", " focused"));
  key(&f, SPFX_UI_KEY_ENTER);
  CHECK_INT(a.chosen, 21);
  ui_fixture_close(&f);
}

TEST(keys_close_a_submenu_while_the_pointer_rests_on_its_item) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  open_context(&f);
  rest_on(&f, "Menu/Size");
  wait_ms(&f, 600);
  SEES(&f, "menuitem \"Large\"");
  escape(&f);
  wait_ms(&f, 600);
  LACKS(&f, "Large");
  key(&f, SPFX_UI_KEY_RIGHT);
  SEES(&f, "menuitem \"Large\"");
  key(&f, SPFX_UI_KEY_LEFT);
  wait_ms(&f, 600);
  LACKS(&f, "Large");
  nudge_pointer(&f, "Menu/Size"); // A pointer that moves takes over again.
  wait_ms(&f, 600);
  SEES(&f, "menuitem \"Large\"");
  ui_fixture_close(&f);
}

TEST(keys_step_along_the_bar_while_the_pointer_rests_on_a_title) {
  app a = {.bar = true};
  ui_fixture f;
  open_app(&f, &a);
  click(&f, "Menu bar/File");
  key(&f, SPFX_UI_KEY_RIGHT);
  SEES(&f, "menuitem \"Edit\" expanded");
  SEES(&f, "menuitem \"File\" collapsed");
  wait_ms(&f, 600);
  SEES(&f, "menuitem \"Edit\" expanded");
  nudge_pointer(&f, "Menu bar/File");
  SEES(&f, "menuitem \"File\" expanded");
  key(&f, SPFX_UI_KEY_RIGHT);
  key(&f, SPFX_UI_KEY_ENTER);
  CHECK_INT(a.chosen, 11);
  ui_fixture_close(&f);
}

TEST(a_menu_opened_by_key_under_a_resting_pointer_starts_at_the_top) {
  app a = {0};
  ui_fixture f;
  open_app(&f, &a);
  CHECK(act(&f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_MENU);
  spfx_vec2 save = middle_of(&f, "Menu/Save");
  escape(&f);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, save.x, save.y);
  settle(&f);
  key(&f, SPFX_UI_KEY_MENU);
  CHECK(item_is(&f, "New", " focused"));
  key(&f, SPFX_UI_KEY_ENTER);
  CHECK_INT(a.chosen, 1);
  ui_fixture_close(&f);
}

// ---- Typing in other scripts ----

static const spfx_ui_menu_item russian[] = {
    {.command = 1, .label = "\xD0\x92\xD1\x8B\xD1\x80\xD0\xB5\xD0\xB7\xD0\xB0\xD1\x82\xD1\x8C"},
    {.command = 2, .label = "\xD0\x9A\xD0\xBE\xD0\xBF\xD0\xB8\xD1\x8F"},
    {.command = 3, .label = "\xD0\x9C\xD0\xB0\xD1\x81\xD0\xBA\xD0\xB0"}};

static void russian_build(spfx_ui *ui, void *user) {
  app *a = user;
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  spfx_ui_button(ui, "Thing", NULL);
  uint32_t got = spfx_ui_context_menu(ui, spfx_ui_last_id(ui), russian, 3);
  if (got) a->chosen = got, a->choices++;
  spfx_ui_end(ui);
}

TEST(typing_finds_an_item_by_its_whole_first_letter_in_either_case) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 300, 200, russian_build, &a);
  settle(&f);
  CHECK(act(&f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_MENU);
  write_text(&f, "\xD0\xBC"); // The small letter of the third item's first one.
  settle(&f);
  key(&f, SPFX_UI_KEY_ENTER);
  CHECK_INT(a.chosen, 3);
  ui_fixture_close(&f);
}
