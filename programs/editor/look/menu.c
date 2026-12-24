// The menus: of a thing, of a component and of the scene. Each is made of the list of actions, so that a
// word, a key or a reason is written once.
#include "look/parts.h"

#define OPENED 4 // Scripts and sheets that can be opened from a thing's menu.

typedef struct lines {
  look *l;
  spfx_ui_menu_item *item;
  int count;
} lines;

static lines lines_for(look *l, int room) {
  return (lines){.l = l, .item = look_keep(l, (size_t)room * sizeof(spfx_ui_menu_item))};
}

static uint32_t command_of(look_do what, size_t index) {
  return (uint32_t)what | (uint32_t)index << 8;
}

static spfx_ui_menu_item *add(lines *m, look_do what, size_t index, const char *words) {
  const look_key key = look_action_of(what)->keys[0];
  const char *why = NULL;
  bool can = look_can(m->l, what, &why);
  spfx_ui_menu_item *item = &m->item[m->count++];
  *item = (spfx_ui_menu_item){.command = command_of(what, index),
                              .label = words ? words : look_words(m->l, what),
                              .mods = key.mods,
                              .key = key.key,
                              .disabled = !can,
                              .tip = why};
  return item;
}

static void line(lines *m, look_do what) {
  add(m, what, 0, NULL);
}

static void check(lines *m, look_do what, bool on) {
  add(m, what, 0, NULL)->checked = on;
}

static void gap(lines *m) {
  m->count++; // One with nothing in it is a line across.
}

static void below(lines *m, const char *label, const lines *more) {
  m->item[m->count++] = (spfx_ui_menu_item){.label = label, .items = more->item, .count = more->count};
}

static lines thing_lines(look *l) {
  lines m = lines_for(l, 20 + OPENED), order = lines_for(l, 4);
  int files = 0;
  for (size_t i = 0; i < l->section_count && files < OPENED; i++) {
    if (!l->sections[i].script) continue;
    const char *file = look_file_name(l, look_script_file(l, i));
    spfx_ui_menu_item *item =
        add(&m, LOOK_DO_OPEN_FILE, i, look_text(l, "Open %s", file[0] ? look_short(l, file) : "its script"));
    if (files++) item->key = 0; // The key opens the first one.
  }
  line(&m, LOOK_DO_ADD_PART);
  line(&m, LOOK_DO_ADD_INSIDE);
  gap(&m);
  line(&m, LOOK_DO_CUT);
  line(&m, LOOK_DO_COPY);
  line(&m, LOOK_DO_PASTE);
  line(&m, LOOK_DO_DUPLICATE);
  gap(&m);
  line(&m, LOOK_DO_RENAME);
  line(&m, LOOK_DO_SWITCH);
  line(&order, LOOK_DO_UP);
  line(&order, LOOK_DO_DOWN);
  line(&order, LOOK_DO_INTO);
  line(&order, LOOK_DO_OUT);
  below(&m, "Order", &order);
  line(&m, LOOK_DO_FRAME);
  gap(&m);
  line(&m, LOOK_DO_DELETE);
  return m;
}

// The usual sizes of a step, and among them the one that was typed if it is another one.
static lines step_lines(look *l) {
  static const int hundredths[] = {10, 25, 50, 100, 200, 500};
  lines m = lines_for(l, LOOK_COUNT(hundredths) + 1);
  float now = look_snap_size(l);
  bool told = false;
  for (size_t i = 0; i <= LOOK_COUNT(hundredths); i++) {
    float size = i < LOOK_COUNT(hundredths) ? (float)hundredths[i] / 100 : INFINITY;
    bool same = fabsf(size - now) < 0.0005f;
    if (!told && !same && now < size)
      add(&m, LOOK_DO_SNAP_SIZE, 0, look_text(l, "%.4g m", (double)now))->checked = true;
    told = told || same || now < size;
    if (i == LOOK_COUNT(hundredths)) break;
    add(&m, LOOK_DO_SNAP_SIZE, (size_t)hundredths[i], look_text(l, "%.4g m", (double)size))->checked = same;
  }
  return m;
}

static lines scene_lines(look *l) {
  static const char *const names[LOOK_WAYS] = {"Canvas", "Workbench", "Pages"};
  lines m = lines_for(l, 24), steps = step_lines(l), zoom = lines_for(l, 3), ways = lines_for(l, LOOK_WAYS);
  line(&m, LOOK_DO_ADD);
  add(&m, LOOK_DO_PASTE, 1, NULL);
  line(&m, LOOK_DO_ALL);
  line(&m, LOOK_DO_FIND);
  gap(&m);
  line(&m, LOOK_DO_UNDO);
  line(&m, LOOK_DO_REDO);
  gap(&m);
  line(&m, LOOK_DO_FRAME);
  line(&m, LOOK_DO_HOME);
  check(&m, LOOK_DO_GRID, l->grid);
  check(&m, LOOK_DO_SNAP, ses_view_snap(l->ses) > 0);
  below(&m, look_action_of(LOOK_DO_SNAP_SIZE)->words, &steps);
  check(&m, LOOK_DO_MODE, ses_view_get_mode(l->ses) == SES_VIEW_3D);
  line(&zoom, LOOK_DO_CLOSER);
  line(&zoom, LOOK_DO_FURTHER);
  line(&zoom, LOOK_DO_FULL_SIZE);
  below(&m, "Zoom", &zoom);
  gap(&m);
  line(&m, LOOK_DO_SCENES);
  line(&m, LOOK_DO_SAVE);
  line(&m, LOOK_DO_REVERT);
  gap(&m);
  for (int way = 0; way < LOOK_WAYS; way++) {
    spfx_ui_menu_item *item = add(&ways, LOOK_DO_WAY, (size_t)way, names[way]);
    item->key = look_action_of(LOOK_DO_WAY)->keys[way].key;
    item->checked = l->way == (look_way)way;
  }
  below(&m, "Arrangement", &ways);
  if (l->way == LOOK_CANVAS) {
    check(&m, LOOK_DO_PIN_OUTLINE, l->outline_pinned);
    check(&m, LOOK_DO_PIN_CARD, l->card_pinned);
  }
  return m;
}

static bool give(look *l, spfx_ui_id target, const lines *m) {
  uint32_t command = spfx_ui_context_menu(l->ui, target, m->item, m->count);
  if (command) look_ask(l, (look_do)(command & 0xFF), command >> 8);
  return command != 0;
}

bool look_thing_menu(look *l, spfx_ui_id target) {
  if (!l->thing_menu.count) { // Many rows have the same one.
    lines m = thing_lines(l);
    l->thing_menu.item = m.item;
    l->thing_menu.count = m.count;
  }
  return give(l, target, &(lines){.item = l->thing_menu.item, .count = l->thing_menu.count});
}

static spfx_ui_id more_button(look *l, const char *label, bool *pressed) {
  *pressed = spfx_ui_button(l->ui, NULL,
                            &(spfx_ui_box){.id = "more",
                                           .label = label,
                                           .tip = label,
                                           .icon = SPFX_UI_ICON_MORE,
                                           .style = SPFX_UI_STYLE_QUIET,
                                           .width = LOOK_TOKEN(CONTROL_H),
                                           .justify = SPFX_UI_CENTER,
                                           .text_align = SPFX_UI_CENTER,
                                           .pad_x = SPFX_UI_PT(1)});
  return spfx_ui_last_id(l->ui);
}

// The menu hangs below the button, as after the Menu key, and not where in the button the pointer was.
static void open_at(look *l, spfx_ui_id button) {
  spfx_ui_perform(l->ui, l->screen, button, SPFX_UI_ACT_MENU, NULL);
}

void look_thing_more(look *l) {
  bool pressed;
  spfx_ui_id button = more_button(l, look_text(l, "What can be done with %s", l->title), &pressed);
  look_thing_menu(l, button);
  if (pressed) open_at(l, button);
}

void look_scene_more(look *l) {
  bool pressed;
  spfx_ui_id button = more_button(l, "Everything you can do", &pressed);
  lines m = scene_lines(l);
  give(l, button, &m);
  l->more = button;
  if (!pressed) return;
  l->menu_pointed = false;
  open_at(l, button);
}

void look_part_more(look *l, size_t section) {
  const look_section *s = &l->sections[section];
  bool pressed;
  spfx_ui_id button = more_button(l, look_text(l, "What can be done with %s", s->name), &pressed);
  lines m = lines_for(l, 2);
  if (s->script)
    add(&m, LOOK_DO_OPEN_FILE, section,
        look_text(l, "Open %s", look_short(l, look_file_name(l, look_script_file(l, section)))));
  add(&m, LOOK_DO_REMOVE_PART, section,
      look_text(l, s->script ? "Remove the script %s" : "Remove %s", look_short(l, s->name)));
  give(l, button, &m);
  if (pressed) open_at(l, button);
}

void look_value_ways(look *l, const look_prop *p) {
  spfx_ui_id box = spfx_ui_last_id(l->ui); // The one that has just begun.
  size_t prop = (size_t)(p - l->props);
  const look_action *reset = look_action_of(LOOK_DO_RESET), *menu = look_action_of(LOOK_DO_MENU);
  // Asked for here, a key counts only while the keyboard is in this box, and before the same key elsewhere.
  if (spfx_ui_shortcut(l->ui, reset->keys[0].mods, reset->keys[0].key)) look_ask(l, LOOK_DO_RESET, prop);
  bool asked = false;
  for (size_t i = 0; i < LOOK_COUNT(menu->keys); i++)
    if (menu->keys[i].key && spfx_ui_shortcut(l->ui, menu->keys[i].mods, menu->keys[i].key)) asked = true;
  lines m = lines_for(l, 5);
  spfx_ui_menu_item *item = add(&m, LOOK_DO_RESET, prop, look_text(l, "Reset %s", look_short(l, p->p.label)));
  const char *why = look_why_no_reset(l, p);
  if (why) item->disabled = true, item->tip = why;
  if (p->tuned) {
    gap(&m);
    item = add(&m, LOOK_DO_KEEP, prop, NULL);
    item->disabled = p->cannot_keep != NULL;
    item->tip = look_keep_tip(l, p);
    add(&m, LOOK_DO_DISCARD, prop, NULL)->tip = look_discard_tip(l, p, false);
    bool several = false;
    if (p->restores) ses_property_saved(l->ses, &p->p, &several);
    if (p->restores) add(&m, LOOK_DO_RESTORE, prop, several ? "Go back to the saved values" : NULL);
  }
  uint32_t command = spfx_ui_context_menu(l->ui, box, m.item, m.count);
  if (command) look_ask_row(l, (look_do)(command & 0xFF), command >> 8);
  if (asked) open_at(l, box); // Only a box that has been given its menu can open it.
}

// ---- In the scene ----

bool look_pointed(look *l, ses_item *out) {
  ses_item under = ses_hovered(l->ses);
  uint64_t id = look_node_id(under);
  if (!id) return false;
  float k = look_pixels_per_point(l);
  size_t count = ses_view_shapes(l->ses, NULL, 0);
  ses_outline_shape *shapes = look_keep(l, (count + 1) * sizeof(*shapes));
  size_t got = ses_view_shapes(l->ses, shapes, count);
  for (size_t i = 0; i < got && i < count; i++) // What fills the view shows no outline, so it isn't meant.
    if (look_node_id(shapes[i].item) == id && !look_backdrop(l, &shapes[i], k)) {
      *out = under;
      return true;
    }
  return false;
}

// A box without a size catches no press, so the scene below it has the pointer to itself. A menu hangs from
// it all the same.
static spfx_ui_id spot(look *l, const char *id, const char *label) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = id,
                                     .label = label,
                                     .role = SPFX_UI_ROLE_GROUP,
                                     .width = SPFX_UI_PT(0),
                                     .height = SPFX_UI_PT(0),
                                     .offset = l->menu_at});
  return spfx_ui_last_id(l->ui);
}

void look_menu_spot(look *l) {
  spfx_ui_id thing = spot(l, "thing menu", "Menu of what is chosen");
  look_thing_menu(l, thing);
  spfx_ui_id scene = spot(l, "scene menu", "Menu of the scene");
  lines m = scene_lines(l);
  give(l, scene, &m);
  if (l->menu) open_at(l, l->menu == LOOK_MENU_THING ? thing : scene);
  l->menu = LOOK_NO_MENU;
}
