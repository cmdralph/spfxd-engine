// The index under the scene: everything in it in rows, in as many columns as fit, children after their parent
// (docs/design/pages.md).
#include "look/parts.h"

#define COLUMN_W  210.0f // Of a column, at least.
#define STEP      20.0f  // For each level.
#define FADE_ROWS 2      // What the fade at the lower edge may lie on.

#define MANY 6

// Twelve pieces of ground are one thing to a reader. Whoever wants a piece finds it on the page of the whole.
static bool is_heap(const look *l, const look_node *n) {
  if (n->count <= MANY) return false;
  for (uint32_t i = 0; i < n->count; i++) {
    const look_node *child = &l->nodes[n->first + i];
    if (child->count || child->row.scripted || child->row.problems || ses_selected(l->ses, child->row.item))
      return false;
  }
  return true;
}

static void collect(look *l, const look_node *n, int depth) {
  for (uint32_t i = 0; i < n->shown; i++) {
    const look_node *child = look_child(l, n, i);
    bool found = l->filter[0], folded = !found && is_heap(l, child);
    // What was looked for stands alone, without what it lies in.
    if (!found || look_matches(child->row.name, l->filter))
      l->entries[l->entry_count++] =
          (look_entry){.node = (uint32_t)(child - l->nodes), .depth = found ? 0 : depth, .folded = folded};
    if (!folded) collect(l, child, depth + 1);
  }
}

// Only when the outline, the filter or what is chosen changed: there may be thousands.
static void read_entries(look *l) {
  uint64_t now = (l->matched * 31 + look_node_id(l->chosen)) * 31 + l->chosen_count + 1;
  if (now == l->entries_for) return;
  l->entries_for = now;
  if (l->entry_room < l->node_count) {
    l->entry_room = l->node_room;
    l->entries = look_grow(l->entries, l->entry_room, sizeof(*l->entries));
  }
  l->entry_count = 0;
  collect(l, l->nodes, 0);
  uint64_t chosen = l->chosen_count ? look_node_id(l->chosen) : 0;
  l->entry_chosen = l->entry_count;
  for (size_t i = 0; chosen && i < l->entry_count; i++)
    if (l->nodes[l->entries[i].node].id == chosen) l->entry_chosen = i;
}

static bool index_entry(look *l, const look_entry *e, uint64_t lit, float width) {
  const look_node *node = &l->nodes[e->node];
  const ses_row *row = &node->row;
  bool chosen = ses_selected(l->ses, row->item);
  look_class style = chosen ? LOOK_ROW_CHOSEN : lit == node->id ? LOOK_ROW_HOVERED : LOOK_ROW;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "thing",
                                      .key = node->id,
                                      .label = row->name,
                                      .role = SPFX_UI_ROLE_LIST_ITEM,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_S),
                                      .style = l->classes[style],
                                      .width = SPFX_UI_PT(width),
                                      .height = SPFX_UI_GROW,
                                      .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE});
  if (e->depth)
    look_gap(l, STEP * (float)e->depth - spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S)); // And the row's.
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                     .icon = (uint8_t)look_kind_icon(row->kind),
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  if (look_renames(l, node->id))
    look_name_field(l, &(spfx_ui_box){.width = SPFX_UI_GROW});
  else
    spfx_ui_label(l->ui, row->name,
                  &(spfx_ui_box){.id = "name",
                                 .width = SPFX_UI_GROW,
                                 .tip = strlen(row->name) > 18 ? row->name : NULL,
                                 .style = row->active ? 0 : SPFX_UI_STYLE_MUTED});
  if (row->off) look_off_eye(l, node, 20);
  if (e->folded)
    spfx_ui_label(l->ui, look_text(l, "%u parts", node->count),
                  &(spfx_ui_box){.id = "parts", .style = l->classes[LOOK_SMALL]});
  if (row->problems)
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "problem",
                                       .icon = SPFX_UI_ICON_PROBLEM,
                                       .label = "Has a problem",
                                       .style = l->classes[LOOK_ALARM]});
  spfx_ui_end(l->ui);
  spfx_ui_id id = spfx_ui_last_id(l->ui);
  spfx_ui_signal s = spfx_ui_get_signal(l->ui, id);
  if (s.activated) {
    l->wanted = row->item;
    look_place_stop(l);
    look_ask(l, LOOK_DO_CHOOSE, 0);
  }
  if (s.context && !chosen) { // A menu is about what is chosen.
    ses_select_item(l->ses, row->item, SES_SELECT_ONLY);
    spfx_ui_invalidate(l->ui, l->screen);
  }
  if (s.focused) l->listed = true;
  if (look_thing_menu(l, id)) l->listed = true; // So a name is changed here.
  return s.hovered;
}

void look_index(look *l, float width, float height) {
  read_entries(l);
  const look_entry *all = l->entries;
  size_t count = l->entry_count;
  size_t columns = (size_t)fmaxf(1, floorf((width - 32) / COLUMN_W)), rows = (count + columns - 1) / columns;
  // Between the columns, and at both ends that of the list and that of its rows.
  float space = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S);
  float each = floorf((width - space * (float)(columns + 3)) / (float)columns);
  uint64_t lit = look_lit(l);
  ses_item under = {0};
  int64_t row;
  int64_t top = 0; // The first row that is wholly in view.
  if (l->finding) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "find",
                                        .style = l->classes[LOOK_SIDE],
                                        .pad_x = LOOK_TOKEN(SPACE_L),
                                        .pad_y = LOOK_TOKEN(SPACE_XS),
                                        .width = SPFX_UI_GROW});
    look_filter(l);
    spfx_ui_end(l->ui);
  }
  spfx_ui_id last = {0}, *ids = look_keep(l, (rows + 1) * sizeof(*ids));
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "index",
                                      .style = l->classes[LOOK_SIDE],
                                      .layout = SPFX_UI_STACK,
                                      // Around the list and not in it, where cut rows would show.
                                      .pad_y = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(height)});
  look_list_empty(l);
  spfx_ui_list_begin(l->ui, "Everything in the scene",
                     &(spfx_ui_list_desc){.count = (int64_t)rows,
                                          .box = {.style = l->classes[LOOK_SIDE],
                                                  .width = SPFX_UI_GROW,
                                                  .height = SPFX_UI_GROW,
                                                  .pad_x = LOOK_TOKEN(SPACE_S)}});
  while (spfx_ui_list_next(l->ui, &row)) {
    // The rows are only there to hold the columns, so the keyboard goes on to the first thing in one.
    bool forward = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).focused;
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "row",
                                        .layout = SPFX_UI_ROW,
                                        .gap = LOOK_TOKEN(SPACE_S),
                                        .width = SPFX_UI_GROW,
                                        .height = SPFX_UI_GROW});
    for (size_t c = 0; c < columns; c++) { // Read down, then across, as an index is.
      size_t at = (size_t)row + c * rows;
      if (at >= count)
        spfx_ui_leaf(l->ui,
                     &(spfx_ui_box){.id = "none", .width = SPFX_UI_PT(each), .role = SPFX_UI_ROLE_HIDDEN});
      else if (index_entry(l, &all[at], lit, each))
        under = l->nodes[all[at].node].row.item;
      if (forward && !c) spfx_ui_focus(l->ui, spfx_ui_last_id(l->ui));
    }
    spfx_ui_end(l->ui);
    ids[row] = spfx_ui_last_id(l->ui);
    if (row + 1 == (int64_t)rows) last = ids[row];
  }
  spfx_ui_list_end(l->ui);
  // What was chosen in the scene is found in the index without looking for it.
  spfx_ui_id list = spfx_ui_last_id(l->ui);
  l->outline = list;
  spfx_rect box = spfx_ui_rect_of(l->ui, list), end = spfx_ui_rect_of(l->ui, last);
  while (top < (int64_t)rows && (!ids[top].id || spfx_ui_rect_of(l->ui, ids[top]).y < box.y)) top++;
  uint64_t shows = 0;
  size_t i = l->entry_chosen;
  if (i < count) {
    shows = look_node_id(l->chosen);
    int64_t at = (int64_t)(i % rows),
            below = at + FADE_ROWS < (int64_t)rows ? at + FADE_ROWS : (int64_t)rows - 1;
    size_t place = (i * 31 + rows) * 31 + columns; // It moves when others come and go.
    // Whoever has scrolled to something else isn't pulled back by a game that makes things all the time.
    if (shows != l->index_shows || (place != l->index_place && l->index_seen)) {
      l->index_settles = 2;
      l->index_seen = true;
      // One that is further down comes up as far as the fade reaches, or it would look switched off there.
      spfx_ui_list_reveal(l->ui, list, at < top ? at : below);
    } else if (place == l->index_place && !l->index_settles) {
      spfx_rect r = spfx_ui_rect_of(l->ui, ids[at]);
      l->index_seen = ids[at].id && r.y >= box.y - 1 && r.y + r.h <= box.y + box.h + 1;
    }
    l->index_place = place;
  }
  l->index_shows = shows;
  // The list scrolls with the next frame, and only the one after it can tell where the end is.
  if (l->index_settles) {
    l->index_settles--;
    spfx_ui_invalidate(l->ui, l->screen);
  }
  // Without this a list whose rows end exactly at the edge looks complete.
  if (!last.id || end.y + end.h > box.y + box.h + 1) look_goes_on(l);
  spfx_ui_end(l->ui);
  uint64_t now = look_node_id(under);
  if (now || l->lit_by_list) ses_set_hovered(l->ses, under);
  l->lit_by_list = now != 0;
}
