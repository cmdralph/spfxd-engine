// Menus: data in, the chosen command out, for context menus and the menu bar, and how a shortcut is written.
// An open submenu is built inside the item that opens it, so the chain of popups follows the data.
#include "ui/widgets.h"

#include <stdio.h>

#define MENU_DEPTH UI_MAX_POPUPS // Submenus deeper than this could never be open.

// ---- How a shortcut is written ----

typedef struct key_name {
  uint32_t key;
  const char *word, *symbol; // No symbol: the word on every system.
} key_name;

static const key_name key_names[] = {
    {' ', "Space", NULL},
    {SPFX_UI_KEY_LEFT, "Left", "\xE2\x86\x90"},
    {SPFX_UI_KEY_RIGHT, "Right", "\xE2\x86\x92"},
    {SPFX_UI_KEY_UP, "Up", "\xE2\x86\x91"},
    {SPFX_UI_KEY_DOWN, "Down", "\xE2\x86\x93"},
    {SPFX_UI_KEY_HOME, "Home", NULL},
    {SPFX_UI_KEY_END, "End", NULL},
    {SPFX_UI_KEY_PAGE_UP, "Page Up", NULL},
    {SPFX_UI_KEY_PAGE_DOWN, "Page Down", NULL},
    {SPFX_UI_KEY_BACKSPACE, "Backspace", "\xE2\x8C\xAB"},
    {SPFX_UI_KEY_DELETE, "Delete", "\xE2\x8C\xA6"},
    {SPFX_UI_KEY_ENTER, "Enter", "\xE2\x86\xA9"},
    {SPFX_UI_KEY_ESCAPE, "Esc", "\xE2\x8E\x8B"},
    {SPFX_UI_KEY_TAB, "Tab", "\xE2\x87\xA5"},
    {SPFX_UI_KEY_MENU, "Menu", NULL},
};

// The key's own name, written into `scratch` when it is not one of the table.
static const char *name_of_key(uint32_t key, bool symbols, char scratch[8]) {
  for (int i = 0; i < BAS_COUNT(key_names); i++)
    if (key_names[i].key == key)
      return symbols && key_names[i].symbol ? key_names[i].symbol : key_names[i].word;
  memset(scratch, 0, 8);
  if (key >= SPFX_UI_KEY_F1 && key <= SPFX_UI_KEY_F12) {
    snprintf(scratch, 8, "F%d", (int)(key - SPFX_UI_KEY_F1) + 1);
  } else if (key >= 'a' && key <= 'z') {
    scratch[0] = (char)(key - 'a' + 'A');
  } else if (key > ' ' && key < 0x7F) {
    scratch[0] = (char)key;
  } else if (key >= 0x80 && key < 0x800) {
    scratch[0] = (char)(0xC0 | (key >> 6));
    scratch[1] = (char)(0x80 | (key & 0x3F));
  } else if (key >= 0x800 && key < 0x10000 && (key < 0xD800 || key > 0xDFFF)) {
    scratch[0] = (char)(0xE0 | (key >> 12));
    scratch[1] = (char)(0x80 | ((key >> 6) & 0x3F));
    scratch[2] = (char)(0x80 | (key & 0x3F));
  } else if (key >= 0x10000 && key < 0x110000) {
    scratch[0] = (char)(0xF0 | (key >> 18));
    scratch[1] = (char)(0x80 | ((key >> 12) & 0x3F));
    scratch[2] = (char)(0x80 | ((key >> 6) & 0x3F));
    scratch[3] = (char)(0x80 | (key & 0x3F));
  }
  return scratch;
}

size_t spfx_ui_chord_text(const spfx_ui *ui, uint8_t mods, uint32_t key, char *out, size_t size) {
#ifdef __APPLE__
  // The symbols need the system's fonts. PRIMARY is the Command key.
  bool symbols = ui->system_fonts;
  const struct {
    uint8_t mods;
    const char *word, *symbol;
  } holds[] = {{SPFX_UI_MOD_SUPER | SPFX_UI_MOD_PRIMARY, "Cmd+", "\xE2\x8C\x98"},
               {SPFX_UI_MOD_CTRL, "Ctrl+", "\xE2\x8C\x83"},
               {SPFX_UI_MOD_ALT, "Option+", "\xE2\x8C\xA5"},
               {SPFX_UI_MOD_SHIFT, "Shift+", "\xE2\x87\xA7"}};
  // Written with symbols they stand in the system's order: Control, Option, Shift, Command.
  static const uint8_t order[2][4] = {{0, 1, 2, 3}, {1, 2, 3, 0}};
#else
  (void)ui;
  bool symbols = false;
  const struct {
    uint8_t mods;
    const char *word, *symbol;
  } holds[] = {{SPFX_UI_MOD_CTRL | SPFX_UI_MOD_PRIMARY, "Ctrl+", NULL},
               {SPFX_UI_MOD_ALT, "Alt+", NULL},
               {SPFX_UI_MOD_SHIFT, "Shift+", NULL},
               {SPFX_UI_MOD_SUPER, "Super+", NULL}};
  static const uint8_t order[2][4] = {{0, 1, 2, 3}, {0, 1, 2, 3}};
#endif
  char text[64], scratch[8];
  size_t at = 0;
  text[0] = 0;
  for (int i = 0; i < 4; i++) {
    int h = order[symbols][i];
    if (!(mods & holds[h].mods)) continue;
    at += (size_t)snprintf(text + at, sizeof(text) - at, "%s", symbols ? holds[h].symbol : holds[h].word);
  }
  snprintf(text + at, sizeof(text) - at, "%s", name_of_key(key, symbols, scratch));
  int length = snprintf(out, size, "%s", text);
  return length < 0 ? 0 : (size_t)length;
}

// ---- One menu ----

typedef struct ui_menu {
  uint64_t hovered; // The item the pointer chose, and since when.
  uint64_t hovered_ns;
  uint32_t takeovers; // The surface's count when that was.
} ui_menu;

// One chain of menus during one build.
typedef struct menu_call {
  spfx_ui *ui;
  int base; // Where the first menu of the chain is on the popup stack.
  int step; // -1 or +1: a menu bar is asked for the neighbouring menu.
} menu_call;

static void menu_drop(spfx_ui *ui, void *state) {
  BAS_DELETE(ui->allocator, (ui_menu *)state);
}

static bool has_items(const spfx_ui_menu_item *item) {
  return item->items && item->count > 0;
}

// The next item after `from` whose label starts with the first letter typed, or -1.
static int find_item(const spfx_ui_menu_item *items, int count, int from, const char *typed) {
  size_t first = 0;
  bas_utf8_next(bas_str(typed), &first);
  for (int k = 1; k <= count; k++) {
    int i = (from + k) % count;
    if (items[i].label && !items[i].disabled && ui_starts_with(items[i].label, (spfx_str){typed, first}))
      return i;
  }
  return -1;
}

// Gives the focus to the item of `menu` with this key, or to its first one for key 0.
static void focus_item(ui_surface *s, const ui_node *menu, uint64_t key) {
  uint64_t unchoosable = 0; // Taken only if nothing can be chosen.
  for (uint32_t i = menu ? menu->first_child : 0; i; i = ui_at(s, i)->next) {
    const ui_node *n = ui_at(s, i);
    if (n->decl.widget != UI_W_MENU_ITEM || (key && n->decl.box.key != key)) continue;
    if (!(n->decl.box.flags & SPFX_UI_DISABLED)) {
      ui_focus_set(s, n->id);
      return;
    }
    if (n->decl.reachable && !unchoosable) unchoosable = n->id;
  }
  if (unchoosable) ui_focus_set(s, unchoosable);
}

// A disabled item that says why is still walked to, to read it.
static bool says_why(const spfx_ui_menu_item *item) {
  return item->disabled && item->tip && item->tip[0];
}

static void separator_paint(spfx_ui_draw *draw, const ui_node *n) {
  float inset = spfx_ui_points(draw->ui, UI_S), line = spfx_ui_points(draw->ui, SPFX_UI_N_BORDER_W);
  spfx_color color = ui_color(draw->ui, SPFX_UI_C_BORDER);
  spfx_rect r = n->rect;
  spfx_ui_draw_rect(draw, (spfx_rect){r.x + inset, r.y + (r.h - line) / 2, r.w - 2 * inset, line}, color, 0,
                    0, color);
}

static void separator(spfx_ui *ui) {
  float high = 2 * spfx_ui_points(ui, UI_XS) + spfx_ui_points(ui, SPFX_UI_N_BORDER_W);
  spfx_ui_box box = {.height = SPFX_UI_PT(high), .flags = SPFX_UI_PASSTHROUGH};
  ui_node *n = ui_open(ui, &box, UI_W_SEPARATOR, NULL);
  if (n->id) n->decl.paint = separator_paint;
  ui_close(ui);
}

static uint32_t menu(menu_call *c, const char *name, const char *title, const spfx_ui_menu_item *items,
                     int count);

// The pointer resting on an item opens its submenu, or closes the one a neighbour had opened. Only a pointer
// that moved since the last key does: one that merely lies there is no choice.
static void item_hover(menu_call *c, ui_menu *state, const ui_node *n, uint64_t below, bool sub, int level) {
  spfx_ui *ui = c->ui;
  ui_surface *s = ui->building;
  if (state->hovered != n->id) {
    state->hovered = n->id;
    state->hovered_ns = ui->now_ns;
    ui_focus_set(s, n->id);
  }
  bool wanted = sub ? ui_popup_index(s, below) < 0 : s->popup_count > level + 1;
  if (!wanted) return;
  uint64_t due = state->hovered_ns + UI_SUBMENU_NS;
  if (ui->now_ns < due) {
    ui_wake_at(ui, due);
    return;
  }
  ui_popup_pop_to(s, level + 1);
  ui_focus_set(s, n->id);
  if (sub) ui_popup_show(ui, below, UI_PLACE_BESIDE, n->id, n->rect);
}

// What the item holds: the column for check marks, the label, and the shortcut or the chevron at the end.
static void item_parts(spfx_ui *ui, ui_node *n, const spfx_ui_menu_item *item, bool checks) {
  if (checks)
    ui_part(ui, (spfx_ui_box){.width = SPFX_UI_TOKEN(MARK),
                              .icon = item->checked ? SPFX_UI_ICON_CHECK : SPFX_UI_ICON_NONE});
  ui_part_text(ui, n, (spfx_ui_box){.text = item->label});
  char chord[64];
  size_t length = item->key ? spfx_ui_chord_text(ui, item->mods, item->key, chord, sizeof(chord)) : 0;
  if (length || has_items(item))
    ui_part(ui, (spfx_ui_box){.width = {.kind = SPFX_UI_SIZE_GROW,
                                        .value = 1,
                                        .min = spfx_ui_points(ui, SPFX_UI_N_SPACE_XL)}});
  if (length) {
    n->decl.value = bas_arena_strdup(ui->arena, bas_str(chord));
    ui_part_text(ui, n, (spfx_ui_box){.text = chord, .style = SPFX_UI_STYLE_MUTED});
  }
  if (has_items(item))
    ui_part(ui, (spfx_ui_box){.icon = SPFX_UI_ICON_CHEVRON_RIGHT, .style = SPFX_UI_STYLE_MUTED});
}

// One item of the open menu `level`. `*find` receives the key of the item that typing asks for.
static uint32_t menu_item(menu_call *c, ui_menu *state, const spfx_ui_menu_item *items, int count, int i,
                          int level, bool checks, uint64_t *find) {
  spfx_ui *ui = c->ui;
  ui_surface *s = ui->building;
  const spfx_ui_menu_item *item = &items[i];
  spfx_ui_box box = {
      .key = (uint64_t)i + 1,
      .label = item->label,
      .height = SPFX_UI_TOKEN(ROW_H),
      .layout = SPFX_UI_ROW,
      .align = SPFX_UI_CENTER,
      .gap = UI_TOKEN_SIZE(UI_XS),
      .pad_x = UI_TOKEN_SIZE(UI_S),
      .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE | (item->disabled ? SPFX_UI_DISABLED : 0u),
      .style = SPFX_UI_STYLE_MENU_ITEM,
      .tip = item->tip,
  };
  ui_node *n = ui_open(ui, &box, UI_W_MENU_ITEM, item->label);
  if (!n->id) {
    ui_close(ui);
    return 0;
  }
  bool sub = has_items(item), disabled = ui_declared_disabled(ui);
  n->decl.reachable = says_why(item);
  uint64_t below = ui_popup_id(ui, "sub");
  n->decl.keys = UI_KEYS_ACTIVATE | UI_KEYS_X | UI_KEYS_FIND;
  spfx_ui_signal signal = ui_signal_of(s, n);
  if (signal.hovered && s->pointer_led) item_hover(c, state, n, below, sub, level);

  int move = 0; // +1 goes into the submenu or on, -1 out of this menu.
  const ui_event *ev = disabled && !n->decl.reachable ? NULL : ui_event_of(ui, n);
  if (ev && !ev->action) {
    const spfx_ui_event *e = &ev->e;
    bool key = e->type == SPFX_UI_EVENT_KEY_DOWN, pad = e->type == SPFX_UI_EVENT_NAV;
    if (e->type == SPFX_UI_EVENT_TEXT) {
      int j = find_item(items, count, i, e->text);
      if (j >= 0) *find = (uint64_t)j + 1;
    } else if ((key && e->key == SPFX_UI_KEY_RIGHT) || (pad && e->nav == SPFX_UI_NAV_RIGHT)) {
      move = 1;
    } else if ((key && e->key == SPFX_UI_KEY_LEFT) || (pad && e->nav == SPFX_UI_NAV_LEFT)) {
      move = -1;
    }
  }
  if (move < 0) {
    if (level > c->base)
      ui_popup_pop_to(s, level);
    else
      c->step = -1;
  }
  if (move > 0 && (!sub || disabled)) c->step = 1;

  uint32_t chosen = 0;
  bool activated = signal.activated && !disabled;
  if (sub && !disabled && (move > 0 || activated)) {
    if (ui_popup_index(s, below) < 0) {
      ui_popup_pop_to(s, level + 1);
      ui_focus_set(s, n->id);
      ui_popup_show(ui, below, UI_PLACE_BESIDE, n->id, n->rect); // The focus goes in when it is built.
    } else {
      focus_item(s, ui_node_by_id(s, below), 0);
    }
  } else if (activated) {
    chosen = item->command;
    ui_popup_pop_to(s, c->base);
  }

  bool open = sub && ui_popup_index(s, below) >= 0;
  // The current item is lit for whoever is pointing or using keys, and while its submenu is open.
  bool current = open || (s->focus == n->id && (s->focus_visible || (signal.hovered && s->pointer_led)));
  n->decl.state = (uint8_t)((current ? UI_IS_SELECTED : 0) | (item->checked ? UI_IS_CHECKED : 0) |
                            (sub ? (open ? UI_IS_EXPANDED : UI_IS_COLLAPSED) : 0));
  item_parts(ui, n, item, checks);
  if (open) {
    uint32_t got = menu(c, "sub", item->label, item->items, item->count);
    if (got) chosen = got;
  }
  ui_close(ui);
  return chosen;
}

// Builds the open menu `name` and what hangs from it. Returns the chosen command, or 0.
static uint32_t menu(menu_call *c, const char *name, const char *title, const spfx_ui_menu_item *items,
                     int count) {
  spfx_ui *ui = c->ui;
  ui_surface *s = ui->building;
  int level = ui_popup_index(s, ui_popup_id(ui, name));
  spfx_ui_box box = {
      .label = title,
      .align = SPFX_UI_STRETCH,
      .width = {.kind = SPFX_UI_SIZE_FIT, .min = UI_MENU_MIN_W, .max = UI_MENU_MAX_W},
  };
  if (level < 0 || !ui_popup_box(ui, name, &box, UI_W_MENU)) return 0;
  ui_node *n = ui_at(s, ui->stack[ui->depth]);
  ui_menu *state = ui_widget_state(ui, n, sizeof(*state), menu_drop);
  if (state->takeovers != s->takeovers) { // Keys or the pointer took over: what it chose before is stale.
    state->takeovers = s->takeovers;
    state->hovered = 0;
  }
  bool checks = false;
  for (int i = 0; i < count; i++) checks = checks || items[i].checked;
  uint32_t chosen = 0;
  uint64_t find = 0;
  for (int i = 0; i < count; i++) {
    if (!items[i].label) {
      separator(ui);
      continue;
    }
    uint32_t got = menu_item(c, state, items, count, i, level, checks, &find);
    if (got) chosen = got;
  }
  if (find) focus_item(s, n, find);
  ui_close(ui);
  return chosen;
}

// ---- Context menus ----

uint32_t spfx_ui_context_menu(spfx_ui *ui, spfx_ui_id target, const spfx_ui_menu_item *items, int count) {
  if (!ui->building || ui->ignored || !items || count <= 0) return 0;
  ui_surface *s = ui->building;
  ui_node *n = ui_node_by_id(s, target.id);
  if (!n || n->pass != ui->pass) return 0;
  n->decl.context_menu = true;
  char name[32];
  snprintf(name, sizeof(name), "menu %016llx", (unsigned long long)target.id);
  uint64_t id = ui_popup_id(ui, name);
  bool disabled = n->decl.box.flags & SPFX_UI_DISABLED;
  spfx_ui_signal signal = ui_signal_of(s, n);
  if (!disabled && signal.context) {
    if (signal.at_pointer) {
      ui_popup_show(ui, id, UI_PLACE_POINT, 0, (spfx_rect){s->pointer.x, s->pointer.y, 0, 0});
    } else {
      // The keys and the pad ask about the box they are on, which may lie inside the one with the menu.
      const ui_node *focus = s->context_by_key ? ui_node_by_id(s, s->focus) : NULL;
      const ui_node *from = focus && ui_within(focus, n) ? focus : n;
      ui_popup_show(ui, id, UI_PLACE_APART, from->id, from->rect);
    }
  }
  menu_call c = {.ui = ui, .base = ui_popup_index(s, id)};
  return c.base < 0 ? 0 : menu(&c, name, "Menu", items, count);
}

// ---- The menu bar ----

typedef struct ui_menu_bar {
  uint64_t open; // The popup of the menu that was open last.
  int next;      // Item + 1 to open in the next build.
  int walking;   // Item + 1 of a disabled title that the keys stand on while they go along the menus.
} ui_menu_bar;

static void bar_drop(spfx_ui *ui, void *state) {
  BAS_DELETE(ui->allocator, (ui_menu_bar *)state);
}

static void bar_paint(spfx_ui_draw *draw, const ui_node *n) {
  spfx_color color = ui_color(draw->ui, SPFX_UI_C_PRESSED);
  spfx_ui_draw_rect(draw, n->rect, color, ui_points(draw->ui, ui_style_of(draw->ui, n)->radius), 0, color);
}

// Asks for every shortcut in the menus, so they work while the menus are closed.
static uint32_t shortcuts(spfx_ui *ui, const spfx_ui_menu_item *items, int count, int depth) {
  uint32_t chosen = 0;
  for (int i = 0; i < count; i++) {
    const spfx_ui_menu_item *item = &items[i];
    if (item->disabled) continue;
    if (item->key && item->command && spfx_ui_shortcut(ui, item->mods, item->key)) chosen = item->command;
    if (has_items(item) && depth < MENU_DEPTH) {
      uint32_t got = shortcuts(ui, item->items, item->count, depth + 1);
      if (got) chosen = got;
    }
  }
  return chosen;
}

// The menu beside `from` in the direction `step`, going around at the ends.
static int neighbour(const spfx_ui_menu_item *menus, int count, int from, int step) {
  for (int k = 1; k <= count; k++) {
    int i = ((from + step * k) % count + count) % count;
    if (menus[i].label && (!menus[i].disabled || says_why(&menus[i])) && has_items(&menus[i])) return i;
  }
  return from;
}

// Keys that went along the menus to a title that can't be opened stand on it, and go on from there as they
// would from its menu.
static void walk_on(spfx_ui *ui, ui_menu_bar *state, const spfx_ui_menu_item *menus, int count, int i,
                    ui_node *n, int next) {
  ui_surface *s = ui->building;
  if (next == i + 1) {
    int other = ui_popup_index(s, state->open);
    if (other >= 0) ui_popup_pop_to(s, other);
    ui_focus_set(s, n->id);
    s->focus_visible = true; // Nothing but the focus shows where the keys are now.
    state->walking = i + 1;
  }
  if (state->walking != i + 1) return;
  if (s->focus != n->id) {
    state->walking = 0;
    return;
  }
  n->decl.keys |= UI_KEYS_X;
  const ui_event *ev = ui_event_of(ui, n);
  if (!ev || ev->action) return;
  bool key = ev->e.type == SPFX_UI_EVENT_KEY_DOWN, pad = ev->e.type == SPFX_UI_EVENT_NAV;
  int step = (key && ev->e.key == SPFX_UI_KEY_RIGHT) || (pad && ev->e.nav == SPFX_UI_NAV_RIGHT) ? 1
             : (key && ev->e.key == SPFX_UI_KEY_LEFT) || (pad && ev->e.nav == SPFX_UI_NAV_LEFT) ? -1
                                                                                                : 0;
  if (!step) return;
  state->next = neighbour(menus, count, i, step) + 1;
  state->walking = 0;
  s->dirty = true;
}

// One title of the bar, with its menu when that is open. `any` says that some menu of the bar was.
static uint32_t bar_item(spfx_ui *ui, ui_menu_bar *state, const spfx_ui_menu_item *menus, int count, int i,
                         bool any, int next) {
  ui_surface *s = ui->building;
  const spfx_ui_menu_item *item = &menus[i];
  spfx_ui_box box = {
      .key = (uint64_t)i + 1,
      .text = item->label,
      .height = SPFX_UI_GROW,
      .pad_x = UI_TOKEN_SIZE(UI_S),
      .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE | (item->disabled ? SPFX_UI_DISABLED : 0u),
      .style = SPFX_UI_STYLE_MENU_ITEM,
      .text_align = SPFX_UI_CENTER,
      .tip = item->tip,
  };
  ui_node *n = ui_open(ui, &box, UI_W_MENU_ITEM, item->label);
  if (!n->id) {
    ui_close(ui);
    return 0;
  }
  bool disabled = ui_declared_disabled(ui);
  uint64_t popup = ui_popup_id(ui, "menu");
  n->decl.keys = UI_KEYS_ACTIVATE | UI_KEYS_Y;
  n->decl.reachable = says_why(item);
  if (n->decl.reachable) walk_on(ui, state, menus, count, i, n, next);
  spfx_ui_signal signal = ui_signal_of(s, n);
  const ui_event *ev = disabled ? NULL : ui_event_of(ui, n);
  uint32_t chosen = 0;
  if (!has_items(item)) { // A command that stands in the bar.
    if (signal.activated && !disabled) chosen = item->command;
    ui_close(ui);
    return chosen;
  }

  bool down = ev && ((ev->e.type == SPFX_UI_EVENT_KEY_DOWN && ev->e.key == SPFX_UI_KEY_DOWN) ||
                     (ev->e.type == SPFX_UI_EVENT_NAV && ev->e.nav == SPFX_UI_NAV_DOWN));
  bool wanted = signal.pressed || (signal.activated && s->released != n->id) ||
                (signal.hovered && s->pointer_led && any) || down || next == i + 1;
  bool open = ui_popup_index(s, popup) >= 0;
  if (wanted && !open && !disabled) {
    int other = ui_popup_index(s, state->open);
    if (other >= 0) ui_popup_pop_to(s, other);
    if (next == i + 1) ui_focus_set(s, n->id); // Keys went along the bar, so the focus does too.
    ui_popup_show(ui, popup, UI_PLACE_BELOW, n->id, n->rect);
    open = true;
  }
  if (open) {
    state->open = popup;
    menu_call c = {.ui = ui, .base = ui_popup_index(s, popup)};
    chosen = menu(&c, "menu", item->label, item->items, item->count);
    if (c.step) {
      state->next = neighbour(menus, count, i, c.step) + 1;
      ui_popup_pop_to(s, c.base);
      s->dirty = true;
    }
    n->decl.paint = bar_paint;
  }
  n->decl.state = open ? UI_IS_EXPANDED : UI_IS_COLLAPSED;
  ui_close(ui);
  return chosen;
}

uint32_t spfx_ui_menu_bar(spfx_ui *ui, const spfx_ui_menu_item *menus, int count) {
  if (!ui->building || ui->ignored) return 0;
  spfx_ui_box box = {
      .label = "Menu bar",
      .layout = SPFX_UI_ROW,
      .width = SPFX_UI_GROW,
      .height = SPFX_UI_TOKEN(CONTROL_H),
  };
  ui_node *n = ui_open(ui, &box, UI_W_MENU_BAR, "menu-bar");
  if (!n->id || !menus) {
    ui_close(ui);
    return 0;
  }
  ui_surface *s = ui->building;
  ui_menu_bar *state = ui_widget_state(ui, n, sizeof(*state), bar_drop);
  uint32_t chosen = 0;
  if (!ui_declared_disabled(ui)) {
    int depth = ui->depth;
    ui->depth = 0; // A shortcut asked for at the root works wherever the focus is.
    chosen = shortcuts(ui, menus, count, 0);
    ui->depth = depth;
  }
  bool any = ui_popup_index(s, state->open) >= 0;
  int next = state->next;
  state->next = 0;
  for (int i = 0; i < count; i++) {
    if (!menus[i].label) continue;
    uint32_t got = bar_item(ui, state, menus, count, i, any, next);
    if (got) chosen = got;
  }
  ui_close(ui);
  return chosen;
}
