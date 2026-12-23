// The name of a thing: changing it where it stands, in the list or where it leads the card, the table or the
// page, and the word behind it that says that the thing is switched off.
#include "look/parts.h"

#include <stdio.h>

#define FIELD_MOST 320.0f
#define PAGE_MOST  620.0f // As wide as the text of a page ever is.
#define PAGE_LINES 3.0f   // Of a name that leads a page. After them it is cut.

// ---- Changing it ----

void look_rename(look *l) {
  l->renaming = (look_renaming){
      .node = look_node_id(l->chosen), .in_list = l->listed, .listed = l->listed, .fresh = true};
  snprintf(l->renaming.name, sizeof(l->renaming.name), "%s", l->chosen_row.name ? l->chosen_row.name : "");
}

bool look_renames(const look *l, uint64_t node) {
  return l->renaming.node && l->renaming.in_list && l->renaming.node == node;
}

void look_rename_stop(look *l, bool by_key) {
  if (!l->renaming.node) return;
  if (by_key && l->renaming.listed) spfx_ui_focus(l->ui, l->outline); // The list goes on where it was.
  l->renaming.node = 0;
  spfx_ui_invalidate(l->ui, l->screen);
}

void look_rename_act(look *l) {
  if (!l->renaming.done) return;
  look_renaming r = l->renaming;
  l->renaming.done = false;
  look_rename_stop(l, r.by_key);
  const look_node *n = look_node_of(l, r.node);
  if (!n || l->play != SES_EDITING) return;
  if (!r.name[strspn(r.name, " \t")]) return; // Without a name it keeps the one it has.
  ses_row now;
  if (!ses_row_of(l->ses, n->row.item, &now) || !strcmp(now.name, r.name)) return;
  if (strchr(r.name, '/')) {
    look_say(l, "A name can't have a slash in it, so it is still %s.", look_short(l, n->row.name));
    return;
  }
  if (!ses_rename(l->ses, n->row.item, r.name))
    look_say(l, "%s couldn't be renamed. The problems say why.", look_short(l, n->row.name));
}

void look_rename_take(look *l) {
  if (!l->renaming.node || l->renaming.fresh) return;
  l->renaming.done = true;
  l->renaming.by_key = false;
  look_rename_act(l);
}

void look_name_field(look *l, const spfx_ui_box *box) {
  spfx_ui_box b = *box;
  b.id = "rename";
  if (!(b.width.max > 0)) b.width.max = FIELD_MOST;
  uint32_t did = spfx_ui_field(l->ui, "Name", l->renaming.name, sizeof(l->renaming.name),
                               &(spfx_ui_field_desc){.box = b,
                                                     .placeholder = look_kind_word(l, l->chosen_row.kind),
                                                     .select_all_on_focus = true});
  spfx_ui_id field = spfx_ui_last_id(l->ui);
  if (l->renaming.fresh) {
    l->renaming.fresh = false;
    l->renaming.waits = 2;
    spfx_ui_focus(l->ui, field);
    spfx_ui_invalidate(l->ui, l->screen);
    return;
  }
  bool focused = spfx_ui_get_signal(l->ui, field).focused;
  if (focused) l->renaming.waits = 0;
  if (did & SPFX_UI_EDIT_CANCELLED) {
    look_rename_stop(l, true);
  } else if (did & (SPFX_UI_EDIT_ENTERED | SPFX_UI_EDIT_COMMITTED)) {
    l->renaming.done = true;
    l->renaming.by_key = did & SPFX_UI_EDIT_ENTERED;
  } else if (!focused && l->renaming.waits-- <= 0) {
    look_rename_stop(l, false); // A click elsewhere, with nothing typed.
  }
}

// ---- Where it leads ----

typedef struct edge {
  bool lit;
} edge;

// The edge of a field, around the name and not in its way: the letters stay where they are.
static void draw_edge(spfx_ui_draw *draw, spfx_rect r, void *user) {
  if (!((const edge *)user)->lit) return;
  spfx_ui_draw_rect(draw, (spfx_rect){r.x - 6, r.y - 2, r.w + 12, r.h + 4}, (spfx_color){0}, 4, 1,
                    spfx_ui_draw_color(draw, SPFX_UI_C_BORDER_FIELD));
}

// The toolkit makes every line a whole number of pixels high, which adds up to half a point to each.
#define LINES_MORE (PAGE_LINES * 0.5f)

static float page_lines(const look *l) {
  return ceilf(PAGE_LINES * LOOK_PAGE_LINE * spfx_ui_points(l->ui, SPFX_UI_N_TEXT_XL));
}

static spfx_ui_signal name(look *l, uint16_t style, bool leads_page) {
  spfx_ui_box box = {.id = "name", .style = style, .width = {.kind = SPFX_UI_SIZE_FIT}};
  if (leads_page) {
    box.role = SPFX_UI_ROLE_HEADING;
    box.width = SPFX_UI_GROW;
    box.flags = SPFX_UI_WRAP;
    box.height = (spfx_ui_size){.kind = SPFX_UI_SIZE_FIT, .max = page_lines(l) + LINES_MORE + 0.5f};
  }
  if (l->renaming.node && !l->renaming.in_list && l->renaming.node == look_node_id(l->chosen)) {
    // On a page the name is typed as large as it is read, over all of its line.
    spfx_ui_box field = {.width = SPFX_UI_GROW};
    if (leads_page) {
      field.width.max = PAGE_MOST;
      field.height = SPFX_UI_PT(LOOK_NAME_H);
      field.text_size = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_XL);
    }
    look_name_field(l, &field);
    return (spfx_ui_signal){0};
  }
  if (!look_can(l, LOOK_DO_RENAME, NULL)) {
    box.tip = l->title; // Shows while it is cut.
    spfx_ui_label(l->ui, l->title, &box);
    return (spfx_ui_signal){0};
  }
  edge *around = look_keep(l, sizeof(*around));
  box.text = l->title;
  box.tip = look_tip(l, LOOK_DO_RENAME, "Rename");
  if (l->name_cut) box.tip = look_text(l, "%s\n%s", l->title, box.tip);
  box.cursor = SPFX_UI_CURSOR_TEXT;
  box.flags |= SPFX_UI_CLICKABLE;
  box.draw = draw_edge;
  box.draw_user = around;
  spfx_ui_leaf(l->ui, &box);
  spfx_ui_signal s = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui));
  around->lit = s.hovered && !s.dragging;
  if (s.activated && !s.dragging) {
    l->listed = false;
    look_ask(l, LOOK_DO_RENAME, 0);
  }
  return s;
}

spfx_ui_signal look_name(look *l, uint16_t style, bool leads_page) {
  spfx_ui_signal s = name(l, style, leads_page);
  bool field = l->renaming.node && !l->renaming.in_list;
  if (field) return s;
  if (leads_page) { // It fills the line. One that is cut wants more than its lines, so it takes the point as
                    // well.
    l->name_cut = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui)).h > page_lines(l) + LINES_MORE;
    return s;
  }
  look_space(l);
  // No room is left behind a name that is cut. Its tooltip has all of it then, with the next build.
  spfx_rect rest = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui));
  l->name_cut = rest.x > 0 && rest.w < 0.5f;
  return s;
}

// ---- Off ----

const look_node *look_off_above(const look *l, const look_node *n) {
  for (uint32_t i = n->parent; i; i = l->nodes[i].parent)
    if (l->nodes[i].row.off) return &l->nodes[i];
  return NULL;
}

static bool off(look *l, bool word) {
  const look_node *n = look_node_of(l, look_node_id(l->chosen));
  if (!l->family.count || !n) return false;
  if (l->family.off) {
    spfx_ui_box box = {.id = "off",
                       .icon = SPFX_UI_ICON_EYE_OFF,
                       .style = SPFX_UI_STYLE_QUIET,
                       .label = "Switch on",
                       .tip = look_tip(l, LOOK_DO_SWITCH, "Switch it on"),
                       .flags = look_can(l, LOOK_DO_SWITCH, NULL) ? 0 : SPFX_UI_DISABLED};
    if (!word) {
      box.width = LOOK_TOKEN(CONTROL_H);
      box.justify = box.text_align = SPFX_UI_CENTER;
      box.pad_x = SPFX_UI_PT(1);
    }
    if (spfx_ui_button(l->ui, word ? "Off" : NULL, &box)) look_ask(l, LOOK_DO_SWITCH, 0);
    return true;
  }
  const look_node *above = l->chosen_count == 1 ? look_off_above(l, n) : NULL;
  if (!above) return false;
  spfx_ui_box box = {.id = "off",
                     .style = l->classes[LOOK_SMALL],
                     .tip = look_text(l, "Off, because %s is off", above->row.name)};
  if (word) {
    spfx_ui_label(l->ui, "Off", &box);
  } else {
    box.icon = SPFX_UI_ICON_EYE_OFF;
    box.label = box.tip;
    spfx_ui_leaf(l->ui, &box);
  }
  return true;
}

void look_off_word(look *l) {
  off(l, true);
}

bool look_off_sign(look *l) {
  return off(l, false);
}

void look_off_eye(look *l, const look_node *n, float width) {
  // In a box of its own, because a row takes what happens to its own boxes as meant for itself.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "eye",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .justify = SPFX_UI_CENTER,
                                      .width = SPFX_UI_PT(width)});
  if (n->row.off) {
    const char *name = look_text(l, "Switch on %s", look_short(l, n->row.name));
    if (spfx_ui_button(l->ui, NULL,
                       &(spfx_ui_box){.id = "on",
                                      .label = name,
                                      .tip = name,
                                      .icon = SPFX_UI_ICON_EYE_OFF,
                                      .style = SPFX_UI_STYLE_QUIET,
                                      .width = SPFX_UI_PT(width),
                                      .height = SPFX_UI_PT(width),
                                      .justify = SPFX_UI_CENTER,
                                      .text_align = SPFX_UI_CENTER,
                                      .pad_x = SPFX_UI_PT(1),
                                      .flags = l->play == SES_EDITING ? 0 : SPFX_UI_DISABLED})) {
      l->wanted = n->row.item;
      l->first_click = 0; // The eye goes, and a second click would land on the row.
      look_ask(l, LOOK_DO_SWITCH, 1);
    }
  }
  spfx_ui_end(l->ui);
}
