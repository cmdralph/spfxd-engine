// An open menu has the keyboard: what a program does with plain keys elsewhere waits until it is closed.
#include "helpers.h"

static const spfx_ui_menu_item items[] = {
    {.command = 1, .label = "New"}, {.command = 2, .label = "Open"}, {.command = 3, .label = "Save"}};
static const uint32_t plain[] = {SPFX_UI_KEY_UP,
                                 SPFX_UI_KEY_DOWN,
                                 SPFX_UI_KEY_LEFT,
                                 SPFX_UI_KEY_RIGHT,
                                 SPFX_UI_KEY_HOME,
                                 SPFX_UI_KEY_END,
                                 SPFX_UI_KEY_PAGE_DOWN,
                                 SPFX_UI_KEY_TAB,
                                 SPFX_UI_KEY_DELETE,
                                 SPFX_UI_KEY_BACKSPACE,
                                 's'};
#define PLAIN (int)(sizeof(plain) / sizeof(plain[0]))

typedef struct app {
  int fired, shifted, command, function, own; // Shortcuts of the program, and of a popup itself.
  uint32_t chosen;
} app;

static void build(spfx_ui *ui, void *user) {
  app *a = user;
  for (int i = 0; i < PLAIN; i++) a->fired += spfx_ui_shortcut(ui, 0, plain[i]);
  a->shifted += spfx_ui_shortcut(ui, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_DOWN);
  a->command += spfx_ui_shortcut(ui, SPFX_UI_MOD_PRIMARY, 'd');
  a->function += spfx_ui_shortcut(ui, 0, SPFX_UI_KEY_F5);
  spfx_ui_begin(ui, UI_BOX(.pad_x = SPFX_UI_PT(40), .pad_y = SPFX_UI_PT(30), .gap = SPFX_UI_PT(10)));
  spfx_ui_button(ui, "Thing", UI_BOX(.width = SPFX_UI_PT(120)));
  uint32_t got = spfx_ui_context_menu(ui, spfx_ui_last_id(ui), items, 3);
  if (got) a->chosen = got;
  if (spfx_ui_button(ui, "Tools", NULL)) spfx_ui_popup_open(ui, "tools");
  if (spfx_ui_popup_begin(ui, "tools", NULL)) {
    a->own += spfx_ui_shortcut(ui, 0, SPFX_UI_KEY_DOWN);
    spfx_ui_button(ui, "Brush", NULL);
    spfx_ui_button(ui, "Eraser", NULL);
    spfx_ui_popup_end(ui);
  }
  spfx_ui_end(ui);
}

static void key(ui_fixture *f, uint32_t k, uint8_t mods) {
  press(f, k, mods);
  settle(f);
}

// The focus is left on the first item.
static void check_menu_has_keys(ui_fixture *f, const app *a) {
  for (int i = 0; i < PLAIN; i++) {
    if (plain[i] == SPFX_UI_KEY_LEFT || plain[i] == SPFX_UI_KEY_RIGHT) continue; // These may leave a menu.
    key(f, plain[i], 0);
    SEES(f, "menuitem \"Open\"");
  }
  key(f, SPFX_UI_KEY_DOWN, SPFX_UI_MOD_SHIFT);
  CHECK_INT(a->fired, 0);
  CHECK_INT(a->shifted, 0);
  key(f, 'd', SPFX_UI_MOD_PRIMARY);
  key(f, SPFX_UI_KEY_F5, 0);
  CHECK_INT(a->command, 1);
  CHECK_INT(a->function, 1);
}

static void check_down_reaches_open(ui_fixture *f, app *a) {
  key(f, SPFX_UI_KEY_DOWN, 0);
  key(f, SPFX_UI_KEY_DOWN, 0);
  key(f, SPFX_UI_KEY_ENTER, 0);
  CHECK_INT(a->chosen, 2);
  CHECK_INT(a->fired, 0);
  LACKS(f, "menuitem \"Open\"");
}

TEST(a_menu_opened_by_key_keeps_the_arrows_from_the_program) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 300, build, &a);
  settle(&f);
  CHECK(act(&f, "Thing", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_DOWN, 0);
  CHECK_INT(a.fired, 1); // Nothing is open, so it is the program's.
  a.fired = 0;
  key(&f, SPFX_UI_KEY_MENU, 0);
  check_menu_has_keys(&f, &a);
  key(&f, SPFX_UI_KEY_ESCAPE, 0);
  LACKS(&f, "menuitem \"Open\"");
  key(&f, SPFX_UI_KEY_DELETE, 0);
  CHECK_INT(a.fired, 1); // Closed, so it is the program's again.
  ui_fixture_close(&f);
}

TEST(a_menu_opened_by_a_click_keeps_the_arrows_from_the_program) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 300, build, &a);
  settle(&f);
  spfx_vec2 p = middle_of(&f, "Thing");
  secondary_click(&f, p.x, p.y);
  settle(&f);
  check_down_reaches_open(&f, &a);
  secondary_click(&f, p.x, p.y);
  settle(&f);
  check_menu_has_keys(&f, &a);
  ui_fixture_close(&f);
}

TEST(a_letter_in_an_open_menu_looks_for_an_item) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 300, build, &a);
  settle(&f);
  spfx_vec2 p = middle_of(&f, "Thing");
  secondary_click(&f, p.x, p.y);
  settle(&f);
  key(&f, 's', 0);
  write_text(&f, "s"); // What a real keyboard sends after the key.
  settle(&f);
  CHECK_INT(a.fired, 0);
  key(&f, SPFX_UI_KEY_ENTER, 0);
  CHECK_INT(a.chosen, 3);
  ui_fixture_close(&f);
}

TEST(a_popup_uses_an_arrow_for_itself_before_moving_in_it) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 300, build, &a);
  settle(&f);
  CHECK(act(&f, "Tools", SPFX_UI_ACT_FOCUS, NULL));
  key(&f, SPFX_UI_KEY_ENTER, 0);
  SEES(&f, "button \"Brush\"");
  key(&f, SPFX_UI_KEY_DOWN, 0);
  CHECK_INT(a.own, 1);
  CHECK_INT(a.fired, 0);
  key(&f, SPFX_UI_KEY_UP, 0);
  key(&f, SPFX_UI_KEY_PAGE_DOWN, 0);
  key(&f, SPFX_UI_KEY_DELETE, 0);
  CHECK_INT(a.fired, 0);
  SEES(&f, "button \"Brush\"");
  ui_fixture_close(&f);
}
