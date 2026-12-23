// The index under the scene: everything in it in rows, in as many columns as fit, children after their
// parent. It is one stop for Tab, and the arrow keys walk in it (docs/design/pages.md).
#include "look/parts.h"

#include <ctype.h>
#include <stdio.h>

#define COLUMN_W 210.0f // Of a column, at least.
#define STEP     20.0f  // For each level.
#define FIND_W   320.0f // The field for finding, at most.
#define AT_REST  0.15   // Seconds without moving after which the list settles on a whole row.
#define MANY     6      // More parts than this that are all alike are one row.

// "Grass 7" is called "Grass".
static size_t stem(const char *name) {
  size_t length = strlen(name);
  while (length && (isdigit((unsigned char)name[length - 1]) || name[length - 1] == ' ')) length--;
  return length;
}

// Twelve pieces of ground are one thing to a reader. Whoever wants a piece finds it on the page of the whole.
static bool is_heap(const look *l, const look_node *n) {
  if (n->count <= MANY) return false;
  const ses_row *first = &l->nodes[n->first].row;
  size_t length = stem(first->name);
  for (uint32_t i = 0; i < n->count; i++) {
    const look_node *child = &l->nodes[n->first + i];
    const ses_row *row = &child->row;
    if (child->count || row->scripted || row->problems || row->off || row->kind != first->kind ||
        stem(row->name) != length || strncmp(row->name, first->name, length) != 0 ||
        ses_selected(l->ses, row->item))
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
  if (!l->filter[0]) l->index_whole = l->entry_count;
  uint64_t chosen = l->chosen_count ? look_node_id(l->chosen) : 0;
  l->entry_chosen = l->entry_count;
  for (size_t i = 0; chosen && i < l->entry_count; i++)
    if (l->nodes[l->entries[i].node].id == chosen) l->entry_chosen = i;
}

static uint64_t id_at(const look *l, size_t entry) {
  return l->nodes[l->entries[entry].node].id;
}

// ---- The keyboard ----

// The entry the keyboard is on: the one it was on, or else the chosen one, or else the first.
static size_t cursor_at(const look *l) {
  for (size_t i = 0; i < l->entry_count; i++)
    if (id_at(l, i) == l->index_cursor) return i;
  return l->entry_chosen < l->entry_count ? l->entry_chosen : 0;
}

// The columns are read down, then across, so one to the side is a column's length away.
static void walk(look *l, uint32_t key) {
  size_t count = l->entry_count, rows = l->index_at.rows, i = cursor_at(l), to = i;
  if (!count || !rows) return;
  if (key == SPFX_UI_KEY_UP && i) to = i - 1;
  if (key == SPFX_UI_KEY_DOWN && i + 1 < count) to = i + 1;
  if (key == SPFX_UI_KEY_LEFT && i >= rows) to = i - rows;
  // The last column may be shorter than the others, and is still to the right of them.
  if (key == SPFX_UI_KEY_RIGHT && i / rows < (count - 1) / rows) to = i + rows < count ? i + rows : count - 1;
  l->index_cursor = id_at(l, to);
  l->index_go = true;
}

// Within the index these go before what the arrows and Escape do elsewhere.
static void keys(look *l) {
  static const uint32_t arrows[] = {SPFX_UI_KEY_UP, SPFX_UI_KEY_DOWN, SPFX_UI_KEY_LEFT, SPFX_UI_KEY_RIGHT};
  for (size_t i = 0; i < LOOK_COUNT(arrows); i++)
    if (spfx_ui_shortcut(l->ui, 0, arrows[i])) walk(l, arrows[i]);
  if (l->drag.id.id && !l->drag.given_up && spfx_ui_shortcut(l->ui, 0, SPFX_UI_KEY_ESCAPE)) {
    l->drag.given_up = true;
    l->notice.until = 0; // What was said was about where it was held.
    spfx_ui_invalidate(l->ui, l->screen);
  }
}

// ---- One entry ----

// A click chooses one. With the command key it adds or takes away, with Shift everything up to it.
static void choose(look *l, size_t entry, uint8_t mods) {
  ses_item item = l->nodes[l->entries[entry].node].row.item;
  look_place_stop(l); // Something else is wanted now.
  l->index_cursor = id_at(l, entry);
  l->index_go = true;
  if (mods & SPFX_UI_MOD_PRIMARY) {
    ses_select_item(l->ses, item, SES_SELECT_TOGGLE);
  } else if ((mods & SPFX_UI_MOD_SHIFT) && l->entry_chosen < l->entry_count) {
    size_t from = l->entry_chosen < entry ? l->entry_chosen : entry;
    size_t to = l->entry_chosen < entry ? entry : l->entry_chosen;
    for (size_t i = from; i <= to; i++)
      ses_select_item(l->ses, l->nodes[l->entries[i].node].row.item, SES_SELECT_ADD);
  } else {
    l->wanted = item;
    look_ask(l, LOOK_DO_CHOOSE, 0);
  }
  spfx_ui_invalidate(l->ui, l->screen);
}

static void name_of(look *l, const look_node *node, bool folded) {
  const ses_row *row = &node->row;
  if (look_renames(l, node->id)) {
    look_name_field(l, &(spfx_ui_box){.width = SPFX_UI_GROW});
    return;
  }
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = "names", .layout = SPFX_UI_ROW, .align = SPFX_UI_CENTER, .width = SPFX_UI_GROW});
  spfx_ui_label(l->ui, row->name,
                &(spfx_ui_box){.id = "name",
                               .tip = strlen(row->name) > 18 ? row->name : NULL,
                               .style = row->active ? 0 : SPFX_UI_STYLE_MUTED});
  if (folded)
    spfx_ui_label(l->ui, look_text(l, ", %u parts", node->count),
                  &(spfx_ui_box){.id = "parts", .style = SPFX_UI_STYLE_MUTED});
  spfx_ui_end(l->ui);
}

static bool index_entry(look *l, size_t entry, uint64_t lit, float width, bool *held) {
  const look_entry *e = &l->entries[entry];
  const look_node *node = &l->nodes[e->node];
  const ses_row *row = &node->row;
  bool chosen = ses_selected(l->ses, row->item);
  look_class style = chosen ? LOOK_ROW_CHOSEN : lit == node->id ? LOOK_ROW_HOVERED : LOOK_ROW;
  spfx_ui_box box = {.id = "thing",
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
                     .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE};
  look_index_mark(l, node, &box);
  spfx_ui_begin(l->ui, &box);
  if (e->depth)
    look_gap(l, STEP * (float)e->depth - spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S)); // And the row's.
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                     .icon = (uint8_t)look_kind_icon(row->kind),
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  name_of(l, node, e->folded);
  if (row->off) look_off_eye(l, node, 20);
  if (row->problems)
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "problem",
                                       .icon = SPFX_UI_ICON_PROBLEM,
                                       .label = "Has a problem",
                                       .style = l->classes[LOOK_ALARM]});
  spfx_ui_end(l->ui);
  spfx_ui_id id = spfx_ui_last_id(l->ui);
  spfx_ui_signal s = spfx_ui_get_signal(l->ui, id);
  *held |= s.held;
  bool carried = l->drag.id.id == id.id; // Letting go of what was dragged doesn't choose it.
  if (s.dragging && !l->drag.id.id) {
    if (!chosen)
      ses_select_item(l->ses, row->item, SES_SELECT_ONLY); // What is taken is chosen, as in a tree.
    l->drag.id = id;
    l->drag.scrolled = l->clock;
    l->drag.node = node->id;
    spfx_ui_focus(l->ui, id); // Its row stays built then, however far the list scrolls on.
    spfx_ui_invalidate(l->ui, l->screen);
  }
  if (s.focused && !l->index_go && !carried) l->index_cursor = node->id;
  if (s.activated && !carried) choose(l, entry, s.mods);
  if (s.context && !chosen) { // A menu is about what is chosen.
    ses_select_item(l->ses, row->item, SES_SELECT_ONLY);
    spfx_ui_invalidate(l->ui, l->screen);
  }
  if (l->index_go && l->index_cursor == node->id) {
    spfx_ui_focus(l->ui, id);
    l->index_go = false;
  }
  look_thing_menu(l, id);
  return s.hovered;
}

// ---- The field for finding ----

size_t look_index_entries(look *l) {
  read_entries(l);
  return l->index_whole;
}

float look_index_find_height(look *l) {
  return spfx_ui_points(l->ui, SPFX_UI_N_CONTROL_H) + 2 * spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S);
}

// True if nothing is looked for and nobody is writing, so that there is no reason for a field.
static bool find_field(look *l, float area) {
  bool fresh = l->find; // It gets the keyboard with this build.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "find",
                                      .style = l->classes[LOOK_SIDE],
                                      .pad_x = LOOK_TOKEN(SPACE_L), // Its words begin where the signs do.
                                      .pad_y = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(area)});
  spfx_ui_begin(
      l->ui, &(spfx_ui_box){.id = "field", .width = {.kind = SPFX_UI_SIZE_GROW, .value = 1, .max = FIND_W}});
  look_filter(l);
  bool left = !spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).focused;
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  return !fresh && left && !l->filter[0];
}

// ---- All of it ----

// The room above the first row and below the last: half a row each, so that rows are cut in their middle
// where there is more. While finding, the list begins right under the field.
static float lead_of(const look *l) {
  return l->finding ? 0 : l->index_at.row / 2;
}

// The keyboard has come to the list or to one of its rows, which only hold the entries: it goes on to the one
// it was on. After a press it takes one that is in view instead, so that the list doesn't move away from
// under the pointer.
static void arrive(look *l, spfx_ui_signal s) {
  if (!s.focused) return;
  l->index_go = true;
  size_t rows = l->index_at.rows;
  if (s.focus_ring || !rows || !l->entry_count) return;
  spfx_rect box = spfx_ui_rect_of(l->ui, l->index_at.list);
  float height = l->index_at.row, row = (float)(cursor_at(l) % rows);
  float top = l->index_at.origin.y + row * height;
  if (top >= box.y - 1 && top + height <= box.y + box.h + 1) return;
  int64_t first = (int64_t)ceilf((box.y - l->index_at.origin.y) / height);
  if (first >= 0 && first < (int64_t)rows) l->index_cursor = id_at(l, (size_t)first);
}

// Rows are cut in their middle at both ends, which shows that there is more. Wherever the list was left by a
// wheel or a finger, it moves on to where that is so, once it has come to rest.
static void settle(look *l) {
  spfx_rect box = spfx_ui_rect_of(l->ui, l->index_at.list);
  float row = l->index_at.row, lead = lead_of(l), scrolled = box.y + lead - l->index_at.origin.y;
  if (fabsf(scrolled - l->index_scroll) > 0.5f) l->index_still = l->clock;
  l->index_scroll = scrolled;
  float over = fmodf(scrolled, row);
  // At the very end it stays: the last row ends where the window does.
  float end = (float)l->index_at.rows * row + 2 * lead - box.h;
  if (box.h <= 0 || over < 0.5f || over > row - 0.5f || scrolled > end - 0.5f || l->drag.id.id) return;
  if (l->clock - l->index_still >= AT_REST && !spfx_ui_get_signal(l->ui, l->index_at.list).held) {
    // The row that is cut at the nearer end comes wholly into view, which moves the list that way. While
    // finding, the list is no whole number of rows high and rests counted from its top only.
    float edge = l->finding || over <= row / 2 ? scrolled : scrolled + box.h - row;
    spfx_ui_list_reveal(l->ui, l->index_at.list, (int64_t)floorf(edge / row));
  }
  spfx_ui_invalidate(l->ui, l->screen);
}

// Another thing is looked for: the matches are read from the first, wherever the list was before.
static void from_the_first(look *l, spfx_ui_id list) {
  if (!strcmp(l->index_typed, l->filter)) return;
  snprintf(l->index_typed, sizeof(l->index_typed), "%s", l->filter);
  if (!l->filter[0]) return; // The whole list shows what is chosen again, which follow() sees to.
  spfx_ui_list_reveal(l->ui, list, 0);
  l->index_shows = look_node_id(l->chosen);
  l->index_seen = false;
  spfx_ui_invalidate(l->ui, l->screen);
}

static void follow(look *l, const spfx_ui_id *ids, int64_t rows) {
  spfx_ui_id list = l->index_at.list;
  spfx_rect box = spfx_ui_rect_of(l->ui, list);
  uint64_t shows = 0;
  size_t i = l->entry_chosen;
  if (l->drag.id.id) { // Nothing moves under what is being carried, not even to show what was just taken.
    l->index_shows = look_node_id(l->chosen);
    l->index_seen = false;
    return;
  }
  if (i < l->entry_count) {
    shows = look_node_id(l->chosen);
    // A fade lies on two rows at each edge. A list of three rows has room for one: the chosen one between.
    int64_t at = (int64_t)i % rows;
    size_t place = (i * 31 + (size_t)rows) * 31 + l->index_at.columns; // It moves when others come and go.
    // Whoever has scrolled to something else isn't pulled back by a game that makes things all the time.
    if (shows != l->index_shows || (place != l->index_place && l->index_seen)) {
      l->index_settles = 2;
      l->index_seen = true;
      spfx_ui_list_reveal(l->ui, list, at);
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
}

void look_index(look *l, float width, float height) {
  read_entries(l);
  size_t count = l->entry_count;
  size_t columns = (size_t)fmaxf(1, floorf((width - 32) / COLUMN_W));
  // Between the columns, and at both ends that of the list and that of its rows.
  float space = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S);
  float each = floorf((width - space * (float)(columns + 3)) / (float)columns);
  l->index_at.each = each;
  l->index_at.apart = space;
  l->index_at.row = spfx_ui_points(l->ui, SPFX_UI_N_ROW_H);
  // A column is filled to the height of the index before the next one begins. More than that makes all of
  // them longer, and the list scrolls.
  float found = l->finding ? look_index_find_height(l) : 0, row_of = l->index_at.row;
  size_t fit = (size_t)fmaxf(1, floorf((height - found - 2 * lead_of(l)) / row_of));
  size_t needed = (count + columns - 1) / columns;
  size_t rows = !count ? 0 : needed > fit ? needed : fit;
  l->index_at.rows = rows;
  l->index_at.columns = columns;
  // The keyboard's place goes along with what gets chosen elsewhere.
  if (l->entry_chosen < count && look_node_id(l->chosen) != l->index_shows)
    l->index_cursor = look_node_id(l->chosen);
  if (count) l->index_cursor = id_at(l, cursor_at(l));
  uint64_t lit = look_lit(l);
  ses_item under = {0};
  bool unused = false, held = false; // Of the field for finding, and of an entry.
  if (l->finding) {                  // The scene keeps its size: the field takes its room from the list.
    unused = find_field(l, found);
    height -= found;
  }
  spfx_ui_id *ids = look_keep(l, (rows + 1) * sizeof(*ids));
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "index",
                                      .style = l->classes[LOOK_SIDE],
                                      .layout = SPFX_UI_STACK,
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(height)});
  l->index_at.box = spfx_ui_last_id(l->ui);
  l->listed |= spfx_ui_get_signal(l->ui, l->index_at.box).focus_within;
  keys(l);
  look_index_drag(l);
  spfx_ui_list_begin(l->ui, "Everything in the scene",
                     &(spfx_ui_list_desc){.count = (int64_t)rows,
                                          // A row holds several things, and must not answer as one.
                                          .row_style = l->classes[LOOK_SIDE],
                                          .box = {.style = l->classes[LOOK_SIDE],
                                                  .width = SPFX_UI_GROW,
                                                  .height = SPFX_UI_GROW,
                                                  .pad_x = LOOK_TOKEN(SPACE_S),
                                                  // Inside what scrolls.
                                                  .pad_y = SPFX_UI_PT(lead_of(l))}});
  int64_t row, built = -1;
  while (spfx_ui_list_next(l->ui, &row)) {
    arrive(l, spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)));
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
      else if (index_entry(l, at, lit, each, &held))
        under = l->nodes[l->entries[at].node].row.item;
    }
    spfx_ui_end(l->ui);
    ids[row] = spfx_ui_last_id(l->ui);
    if (built < 0) built = row;
  }
  spfx_ui_list_end(l->ui);
  l->index_at.list = spfx_ui_last_id(l->ui);
  l->outline = l->index_at.list;
  look_list_empty(l); // Over the list, whose ground would hide the words.
  if (built >= 0) {
    spfx_rect r = spfx_ui_rect_of(l->ui, ids[built]);
    l->index_at.origin = (spfx_vec2){r.x, r.y - (float)built * l->index_at.row};
  }
  arrive(l, spfx_ui_get_signal(l->ui, l->index_at.list)); // Where Tab and the shortcut for the list lead.
  settle(l);
  follow(l, ids, (int64_t)rows);
  from_the_first(l, l->index_at.list); // After follow(), whose wish this overrules.
  if (l->index_go && count) {          // The row the keyboard goes to may not be built yet.
    spfx_ui_list_reveal(l->ui, l->index_at.list, (int64_t)(cursor_at(l) % rows));
    spfx_ui_invalidate(l->ui, l->screen);
  }
  look_index_carried(l);
  spfx_ui_end(l->ui);
  uint64_t now = look_node_id(under);
  if (now || l->lit_by_list) ses_set_hovered(l->ses, under);
  l->lit_by_list = now != 0;
  if (!unused || held) return; // The entries mustn't move up under a press: its release would miss.
  l->finding = false;
  spfx_ui_invalidate(l->ui, l->screen);
}
