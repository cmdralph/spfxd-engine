// What is in the scene: a copy of the session's outline that is made anew when it changed, and the tree that
// shows it. Pointing at a row lights the thing up in the scene, and the other way round.
#include "look/parts.h"

#include <ctype.h>

#define MADE_BY_GAME (1ull << 63) // Not in the scene's file, so it has no lasting ID.

uint64_t look_node_id(ses_item item) {
  return item.id.value ? item.id.value : item.entity.id ? item.entity.id | MADE_BY_GAME : 0;
}

uint64_t look_chosen_key(const look *l) {
  return l->chosen_count ? look_node_id(l->chosen) + l->chosen_count : 0;
}

const look_node *look_node_of(const look *l, uint64_t id) {
  size_t lo = 0, hi = l->node_count ? l->node_count - 1 : 0;
  while (id && lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    uint64_t at = l->by_id[mid].id;
    if (at == id) return &l->nodes[l->by_id[mid].index];
    if (at < id)
      lo = mid + 1;
    else
      hi = mid;
  }
  return NULL;
}

uint64_t look_lit(const look *l) {
  // A running game has the pointer. What it was on before says nothing any more.
  return l->play == SES_PLAYING && !l->lit_by_list ? 0 : look_node_id(ses_hovered(l->ses));
}

// ---- Reading ----

bool look_matches(const char *name, const char *filter) {
  for (; *name; name++) {
    size_t i = 0;
    while (filter[i] && tolower((unsigned char)name[i]) == tolower((unsigned char)filter[i])) i++;
    if (!filter[i]) return true;
  }
  return !filter[0];
}

static void add_children(look *l, uint32_t parent) {
  ses_item item = l->nodes[parent].row.item;
  size_t count = ses_children(l->ses, item, NULL, 0);
  l->nodes[parent].first = (uint32_t)l->node_count;
  l->nodes[parent].count = 0;
  if (!count) return;
  ses_row *rows = look_grow(NULL, count, sizeof(*rows));
  size_t got = ses_children(l->ses, item, rows, count);
  if (got < count) count = got;
  if (l->node_count + count > l->node_room) {
    l->node_room = (l->node_count + count) * 2;
    l->nodes = look_grow(l->nodes, l->node_room, sizeof(*l->nodes));
  }
  for (size_t i = 0; i < count; i++) {
    const char *name = rows[i].name && rows[i].name[0] ? rows[i].name : look_kind_word(l, rows[i].kind);
    size_t length = strlen(name) + 1;
    if (l->names_used + length > l->names_room) {
      l->names_room = (l->names_used + length) * 2;
      l->names = look_grow(l->names, l->names_room, 1);
    }
    memcpy(l->names + l->names_used, name, length);
    l->nodes[l->node_count++] = (look_node){
        .id = look_node_id(rows[i].item), .parent = parent, .name_at = l->names_used, .row = rows[i]};
    l->names_used += length;
  }
  l->nodes[parent].count = (uint32_t)count;
  free(rows);
}

static int by_number(const void *a, const void *b) {
  uint64_t x = ((const look_place *)a)->id, y = ((const look_place *)b)->id;
  return (x > y) - (x < y);
}

static void sort_nodes(look *l) {
  l->by_id = look_grow(l->by_id, l->node_room, sizeof(*l->by_id));
  for (size_t i = 1; i < l->node_count; i++) l->by_id[i - 1] = (look_place){l->nodes[i].id, (uint32_t)i};
  qsort(l->by_id, l->node_count - 1, sizeof(*l->by_id), by_number);
}

void look_match(look *l) {
  uint64_t now = l->nodes_version ^ (look_hash(l->filter) << 1);
  if (now == l->matched) return;
  l->matched = now;
  l->matches++;
  if (l->match_room < l->node_room) {
    l->match_room = l->node_room;
    l->order = look_grow(l->order, l->match_room, sizeof(*l->order));
  }
  // Children always come after their parents, so one walk from the end finds what leads to a match.
  for (size_t i = 0; i < l->node_count; i++) {
    l->nodes[i].visible = i && look_matches(l->nodes[i].row.name, l->filter);
    l->nodes[i].shown = 0;
  }
  for (size_t i = l->node_count; i-- > 1;)
    if (l->nodes[i].visible) l->nodes[l->nodes[i].parent].visible = true;
  for (uint32_t i = 1; i < l->node_count; i++) {
    look_node *in = &l->nodes[l->nodes[i].parent];
    if (l->nodes[i].visible) l->order[in->first + in->shown++] = i;
  }
  if (!l->filter[0]) return;
  for (size_t i = 1; i < l->node_count; i++) // What a match lies in has to be open to show it.
    if (l->nodes[i].shown) spfx_ui_tree_set_open(l->tree, l->nodes[i].id, true);
}

const look_node *look_child(const look *l, const look_node *n, uint32_t index) {
  return index < n->shown ? &l->nodes[l->order[n->first + index]] : NULL;
}

static void find_marked(look *l) {
  l->scripted_count = 0;
  l->any_off = l->any_wrong = false;
  for (uint32_t i = 1; i < l->node_count; i++) {
    l->any_off |= l->nodes[i].row.off;
    l->any_wrong |= l->nodes[i].row.problems > 0;
    if (!l->nodes[i].row.scripted) continue;
    if (l->scripted_count == l->scripted_room) {
      l->scripted_room = l->scripted_room ? l->scripted_room * 2 : 64;
      l->scripted = look_grow(l->scripted, l->scripted_room, sizeof(*l->scripted));
    }
    l->scripted[l->scripted_count++] = i;
  }
}

void look_outline_read(look *l) {
  uint64_t version = ses_outline_version(l->ses) * 2 + 1;
  if (l->nodes_version != version) {
    bool first = !l->node_count;
    if (!l->node_room) {
      l->node_room = 64;
      l->nodes = look_grow(NULL, l->node_room, sizeof(*l->nodes));
    }
    l->nodes[0] = (look_node){0};
    l->node_count = 1;
    l->names_used = 0;
    for (uint32_t i = 0; i < l->node_count; i++)
      if (!i || l->nodes[i].row.has_children) add_children(l, i);
    for (size_t i = 1; i < l->node_count; i++) l->nodes[i].row.name = l->names + l->nodes[i].name_at;
    sort_nodes(l);
    find_marked(l);
    l->nodes_version = version;
    if (first) // The first level is what a person made to keep things together, so it starts open.
      for (uint32_t i = 0; i < l->nodes[0].count; i++)
        spfx_ui_tree_set_open(l->tree, l->nodes[1 + i].id, true);
  }
  look_match(l);
  look_family_read(l);

  uint64_t now = l->chosen_count == 1 ? look_node_id(l->chosen) : 0;
  if (now && now != l->revealed) spfx_ui_tree_reveal(l->tree, now);
  l->revealed = now;
}

// ---- The tree ----

static const look_node *node_at(const look *l, uint64_t id) {
  return id ? look_node_of(l, id) : l->nodes;
}

static int64_t child_count(void *user, uint64_t node) {
  const look_node *n = node_at(user, node);
  return n ? n->shown : 0;
}

static uint64_t child(void *user, uint64_t node, int64_t index) {
  const look_node *n = node_at(user, node), *child = n ? look_child(user, n, (uint32_t)index) : NULL;
  return child ? child->id : 0;
}

static uint64_t parent(void *user, uint64_t node) {
  const look *l = user;
  const look_node *n = look_node_of(l, node);
  return n ? l->nodes[n->parent].id : 0;
}

static const char *name_of(void *user, uint64_t node) {
  const look_node *n = look_node_of(user, node);
  return n ? n->row.name : "";
}

static bool selected(void *user, uint64_t node) {
  const look_node *n = look_node_of(user, node);
  return n && ses_selected(((look *)user)->ses, n->row.item);
}

static void choose(void *user, const uint64_t *nodes, int64_t count, spfx_ui_select_mode mode) {
  look *l = user;
  look_place_stop(l);                   // Something else is wanted now.
  spfx_ui_invalidate(l->ui, l->screen); // What was read before the list was built is about the thing before.
  if (mode == SPFX_UI_SELECT_SET && !count) ses_select_none(l->ses);
  for (int64_t i = 0; i < count; i++) {
    const look_node *n = look_node_of(l, nodes[i]);
    if (!n) continue;
    if (mode == SPFX_UI_SELECT_REMOVE) {
      if (ses_selected(l->ses, n->row.item)) ses_select_item(l->ses, n->row.item, SES_SELECT_TOGGLE);
    } else {
      ses_select_item(l->ses, n->row.item,
                      mode == SPFX_UI_SELECT_SET && !i ? SES_SELECT_ONLY : SES_SELECT_ADD);
    }
  }
  const look_node *one = mode == SPFX_UI_SELECT_SET && count == 1 ? look_node_of(l, nodes[0]) : NULL;
  if (!one) return;
  l->by_name = one->row.item;
  // For the keys the tree scrolls by itself. A row that was clicked stays under the pointer, for a second
  // click.
  l->revealed = one->id;
}

// The whole row around its name, from the last frame, because only the tree knows how it lays its rows out.
typedef struct row_shape {
  float corner, left, right, above, below; // Beyond the name, on each side.
  bool known;
} row_shape;

static spfx_rect row_around(spfx_rect r, const row_shape *shape) {
  return (spfx_rect){r.x - shape->left, r.y - shape->above, r.w + shape->left + shape->right,
                     r.h + shape->above + shape->below};
}

static void draw_lit(spfx_ui_draw *draw, spfx_rect r, void *user) {
  const row_shape *shape = user;
  if (!shape->known) return;
  spfx_color wash = spfx_ui_draw_color(draw, SPFX_UI_C_HOVER);
  spfx_ui_draw_rect(draw, row_around(r, shape), wash, shape->corner, 0, wash);
}

// With high contrast, where the fill of a chosen row alone would say too little.
static void draw_chosen(spfx_ui_draw *draw, spfx_rect r, void *user) {
  const row_shape *shape = user;
  if (!shape->known) return;
  spfx_ui_draw_rect(draw, row_around(r, shape), (spfx_color){0}, shape->corner, 1,
                    spfx_ui_draw_color(draw, SPFX_UI_C_ACCENT));
}

static void measure_row(look *l, spfx_ui_id row, spfx_ui_id name, row_shape *out) {
  spfx_rect a = spfx_ui_rect_of(l->ui, row), b = spfx_ui_rect_of(l->ui, name);
  *out = (row_shape){.corner = spfx_ui_points(l->ui, SPFX_UI_N_RADIUS_S),
                     .left = b.x - a.x,
                     .right = a.x + a.w - b.x - b.w,
                     .above = b.y - a.y,
                     .below = a.y + a.h - b.y - b.h,
                     .known = a.w > 0 && b.w > 0};
}

// In a box of its own, because a row takes what happens to its own boxes as meant for itself.
static void name_field(look *l) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "name", .width = SPFX_UI_GROW});
  look_name_field(l, &(spfx_ui_box){.width = SPFX_UI_GROW});
  spfx_ui_end(l->ui);
}

void look_list_empty(look *l) {
  if (l->nodes[0].shown) return;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "empty",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .pad_x = LOOK_TOKEN(SPACE_M),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  spfx_ui_label(l->ui, l->filter[0] ? "Nothing is called that." : "Nothing here yet.",
                &(spfx_ui_box){.id = "words", .style = SPFX_UI_STYLE_MUTED});
  spfx_ui_end(l->ui);
}

// A name can only be typed in a row that is there, so the tree goes to it. What a filter hides is renamed
// where the name leads the card or the table.
static void bring_name(look *l) {
  if (!l->renaming.node || !l->renaming.in_list || !l->renaming.fresh) return;
  const look_node *n = look_node_of(l, l->renaming.node);
  if (n && n->visible) {
    spfx_ui_tree_reveal(l->tree, n->id);
    return;
  }
  l->renaming.in_list = false;
  spfx_ui_invalidate(l->ui, l->screen); // That place may have been built already.
}

// The first row that the filter names, and not one that is only there because a match lies in it.
static const look_node *first_match(const look *l, const look_node *in) {
  for (uint32_t i = 0; i < in->shown; i++) {
    const look_node *n = look_child(l, in, i);
    if (look_matches(n->row.name, l->filter)) return n;
    const look_node *deeper = first_match(l, n);
    if (deeper) return deeper;
  }
  return NULL;
}

// At the right end of a row. Each sign has its column, so that they line up, but only while any row has one.
static void signs(look *l, const look_node *n) {
  float width = spfx_ui_points(l->ui, SPFX_UI_N_CONTROL_H);
  if (n->row.off)
    look_off_eye(l, n, width);
  else if (l->any_off)
    look_gap(l, width);
  if (n->row.problems)
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "problem",
                                       .icon = SPFX_UI_ICON_PROBLEM,
                                       .label = "Has a problem",
                                       .style = l->classes[LOOK_ALARM],
                                       .text_align = SPFX_UI_CENTER,
                                       .width = SPFX_UI_PT(width)});
  else if (l->any_wrong)
    look_gap(l, width);
}

void look_outline(look *l, const spfx_ui_box *box) {
  spfx_ui_tree_model model = {.user = l,
                              .version = l->matched,
                              .child_count = child_count,
                              .child = child,
                              .parent = parent,
                              .name = name_of,
                              .selected = selected,
                              .select = choose,
                              .can_move = look_can_move,
                              .move = look_move,
                              .no_find = true};
  // While something is looked for, the row that Enter would choose.
  const look_node *first = l->filter[0] ? first_match(l, l->nodes) : NULL;
  uint64_t lit = first ? first->id : look_lit(l);
  ses_item under = {0};
  bool only_chooses = false;
  look_list_empty(l);
  bring_name(l);
  l->by_name = (ses_item){0};
  spfx_ui_tree_begin(l->ui, "Outline", l->tree, &model, box);
  spfx_ui_tree_row row;
  while (spfx_ui_tree_next(l->ui, &row)) {
    const look_node *n = look_node_of(l, row.node);
    if (!n) continue;
    bool made = !n->row.item.id.value; // By the running game.
    spfx_ui_signal signal = spfx_ui_get_signal(l->ui, row.id);
    if (signal.hovered) under = n->row.item; // Then the tree lights it up itself.
    if (signal.activated && !signal.dragging) {
      only_chooses = signal.double_clicked && (signal.mods || l->first_click != n->id);
      l->first_click = signal.mods ? 0 : n->id;
    }
    if (signal.focused) l->listed = true;
    row_shape *shape = look_keep(l, sizeof(*shape));
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                       .icon = (uint8_t)look_kind_icon(n->row.kind),
                                       .style = SPFX_UI_STYLE_MUTED,
                                       .width = LOOK_TOKEN(MARK),
                                       .role = SPFX_UI_ROLE_HIDDEN});
    look_gap(l, 4);
    if (look_renames(l, n->id)) {
      name_field(l);
    } else {
      spfx_ui_label(l->ui, n->row.name,
                    &(spfx_ui_box){.id = "name",
                                   .width = SPFX_UI_GROW,
                                   .tip = n->row.name, // Shown while the row cuts it.
                                   .style = made || !n->row.active ? SPFX_UI_STYLE_MUTED : 0,
                                   .draw = row.selected ? (l->prefs.high_contrast ? draw_chosen : NULL)
                                           : lit == n->id && !signal.hovered ? draw_lit
                                                                             : NULL,
                                   .draw_user = shape});
      measure_row(l, row.id, spfx_ui_last_id(l->ui), shape); // Before it is drawn.
    }
    signs(l, n);
    if (look_thing_menu(l, row.id)) l->listed = true; // So a name is changed here.
  }
  spfx_ui_tree_result result = spfx_ui_tree_end(l->ui);
  l->outline = spfx_ui_last_id(l->ui);
  const look_node *opened = look_node_of(l, result.activated);
  // The same press may have chosen it just now, and only one wish is heard. With a key held a double click
  // changed what is chosen, twice, and is about no one thing. After a click on the crossed eye it is the
  // first one on the row.
  if (opened && !only_chooses) {
    look_ask(l, LOOK_DO_FRAME, 0);
  } else if (look_node_id(l->by_name)) { // Whoever chooses a thing by its name wants to see it.
    l->wanted = l->by_name;
    look_ask(l, LOOK_DO_CHOOSE, 0);
  }
  uint64_t now = look_node_id(under);
  if (now || l->lit_by_list) ses_set_hovered(l->ses, under);
  l->lit_by_list = now != 0;
}

void look_filter(look *l) {
  uint32_t did =
      spfx_ui_field(l->ui, "Filter", l->filter, sizeof(l->filter),
                    &(spfx_ui_field_desc){.box = {.width = SPFX_UI_GROW}, .placeholder = "Filter by name"});
  if (l->find) {
    spfx_ui_focus(l->ui, spfx_ui_last_id(l->ui));
    l->find = false;
  }
  if (did & SPFX_UI_EDIT_ENTERED) {
    const look_node *first = l->filter[0] ? first_match(l, l->nodes) : NULL;
    if (first) { // Found, so the list is whole again and shows it among its neighbours.
      l->wanted = first->row.item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
      l->filter[0] = 0;
      l->finding = false;
      did |= SPFX_UI_EDIT_CHANGED;
    }
  }
  if (!(did & (SPFX_UI_EDIT_CHANGED | SPFX_UI_EDIT_CANCELLED))) return;
  look_match(l); // Now, because the tree is built next and keeps its rows until the filter changes again.
  spfx_ui_invalidate(l->ui, l->screen); // What was measured before this field fits the old rows.
}
