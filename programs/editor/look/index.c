// The index under the scene: everything in it in rows, in as many columns as fit, children after their
// parent. It is one stop for Tab, and the arrow keys walk in it (docs/design/pages.md). An entry is its
// thing: the focus, a press and a name that is typed go with it wherever folding or moving puts it.
#include "look/parts.h"

#include <ctype.h>
#include <stdio.h>

#define COLUMN_W 210.0f // Of a column, at least.
#define STEP     20.0f  // For each level.
#define FIND_W   320.0f // The field for finding, at most.
#define AT_REST  0.15   // Seconds without moving after which the list settles on a whole row.
#define MANY     6      // More parts than this that are all alike are one row.
#define TRIES    3      // Moves that left the list where it was, after which it stays there.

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

static uint64_t id_at(const look *l, size_t entry) {
  return l->nodes[l->entries[entry].node].id;
}

// The entry of the thing with this id, or the number of entries.
static size_t entry_of(const look *l, uint64_t id) {
  size_t i = 0;
  while (i < l->entry_count && id_at(l, i) != id) i++;
  return i;
}

// What is chosen says which groups are folded.
static uint64_t choice_of(uint64_t chosen, size_t count) {
  return chosen * 31 + count + 1;
}

// Only when the outline, the filter or what is chosen changed: there may be thousands. Nothing folds by
// itself under what is carried, so a choice alone is then no reason.
static void read_entries(look *l) {
  uint64_t chosen = l->chosen_count ? look_node_id(l->chosen) : 0;
  uint64_t choice = choice_of(chosen, l->chosen_count);
  bool anew = l->entries_matched != l->matched || (choice != l->entries_folded && !l->drag.id.id);
  if (!anew && choice == l->entries_chosen) return;
  if (anew) {
    l->entries_matched = l->matched;
    l->entries_folded = choice;
    if (l->entry_room < l->node_count) {
      l->entry_room = l->node_room;
      l->entries = look_grow(l->entries, l->entry_room, sizeof(*l->entries));
    }
    l->entry_count = 0;
    collect(l, l->nodes, 0);
  }
  l->entries_chosen = choice;
  l->entry_chosen = chosen ? entry_of(l, chosen) : l->entry_count;
}

// A press that isn't over chose this thing, or one that opened a menu: the entries stay where they are.
static void keep_in_place(look *l, const look_node *n) {
  l->entries_folded = choice_of(n->id, 1);
}

// The room above the first row and below the last: half a row each, so that rows are cut in their middle
// where there is more. While finding, the list begins right under the field.
static float lead_of(const look *l) {
  return l->finding ? 0 : l->index_at.row / 2;
}

static bool in_view(const look *l, size_t row) {
  spfx_rect box = spfx_ui_rect_of(l->ui, l->index_at.list);
  float height = l->index_at.row, top = l->index_at.origin.y + (float)row * height;
  return top >= box.y - 1 && top + height <= box.y + box.h + 1;
}

// ---- The keyboard ----

// The entry the keyboard is on: the one it was on, or else the chosen one, or else the first.
static size_t cursor_at(const look *l) {
  size_t i = entry_of(l, l->index_cursor);
  if (i < l->entry_count) return i;
  return l->entry_chosen < l->entry_count ? l->entry_chosen : 0;
}

// Chooses from where the range starts to `to`, which is chosen last, so that the page is about it. It starts
// where the last choice of one thing was made, or else at `from`.
static void choose_range(look *l, size_t from, size_t to, bool add) {
  size_t anchor = entry_of(l, l->index_anchor);
  if (anchor < l->entry_count && l->chosen_count)
    from = anchor;
  else
    l->index_anchor = id_at(l, from);
  for (size_t i = from;; i = i < to ? i + 1 : i - 1) {
    ses_select_item(l->ses, l->nodes[l->entries[i].node].row.item,
                    i == from && !add ? SES_SELECT_ONLY : SES_SELECT_ADD);
    if (i == to) break;
  }
}

// As many rows as show.
static size_t page_of(const look *l) {
  spfx_rect box = spfx_ui_rect_of(l->ui, l->index_at.list);
  float rows = floorf((box.h - 2 * lead_of(l)) / l->index_at.row);
  return rows > 1 ? (size_t)rows : 1;
}

// The columns are read down, then across, so one to the side is a column's length away. As in a tree, Shift
// chooses up to where the keyboard goes.
static void walk(look *l, uint32_t key, uint8_t mods) {
  size_t count = l->entry_count, rows = l->index_at.rows, i = cursor_at(l), to = i;
  // While a name is typed in its place, what the field leaves of these keys means nothing.
  if (!count || !rows || (l->renaming.node && l->renaming.in_list)) return;
  size_t page = page_of(l);
  if (key == SPFX_UI_KEY_UP && i) to = i - 1;
  if (key == SPFX_UI_KEY_DOWN && i + 1 < count) to = i + 1;
  if (key == SPFX_UI_KEY_LEFT && i >= rows) to = i - rows;
  // The last column may be shorter than the others, and is still to the right of them.
  if (key == SPFX_UI_KEY_RIGHT && i / rows < (count - 1) / rows) to = i + rows < count ? i + rows : count - 1;
  if (key == SPFX_UI_KEY_HOME) to = 0;
  if (key == SPFX_UI_KEY_END) to = count - 1;
  if (key == SPFX_UI_KEY_PAGE_UP) to = i > page ? i - page : 0;
  if (key == SPFX_UI_KEY_PAGE_DOWN) to = i + page < count ? i + page : count - 1;
  l->index_cursor = id_at(l, to);
  l->index_go = true;
  if (!(mods & SPFX_UI_MOD_SHIFT) || to == i) return;
  look_place_stop(l);
  choose_range(l, l->entry_chosen < count ? l->entry_chosen : i, to, mods & SPFX_UI_MOD_PRIMARY);
  l->index_chose = true;
  spfx_ui_invalidate(l->ui, l->screen);
}

// Within the index these go before what the arrows and Escape do elsewhere.
static void keys(look *l) {
  static const uint32_t moves[] = {SPFX_UI_KEY_UP,      SPFX_UI_KEY_DOWN,     SPFX_UI_KEY_LEFT,
                                   SPFX_UI_KEY_RIGHT,   SPFX_UI_KEY_HOME,     SPFX_UI_KEY_END,
                                   SPFX_UI_KEY_PAGE_UP, SPFX_UI_KEY_PAGE_DOWN};
  static const uint8_t with[] = {0, SPFX_UI_MOD_SHIFT, SPFX_UI_MOD_PRIMARY,
                                 SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_SHIFT};
  for (size_t m = 0; m < LOOK_COUNT(with); m++)
    for (size_t i = 0; i < LOOK_COUNT(moves); i++)
      if (spfx_ui_shortcut(l->ui, with[m], moves[i])) walk(l, moves[i], with[m]);
  if (l->drag.id.id && !l->drag.given_up && spfx_ui_shortcut(l->ui, 0, SPFX_UI_KEY_ESCAPE)) {
    l->drag.given_up = true;
    l->notice.until = 0; // What was said was about where it was held.
    spfx_ui_invalidate(l->ui, l->screen);
  }
}

// The entries move about as groups fold and things are moved, added or deleted. The keyboard goes with its
// thing, or takes what stands in the place of one that has gone. True if it has to be brought there.
static bool keep_keyboard(look *l) {
  size_t count = l->entry_count, rows = l->index_on_rows;
  if (!spfx_ui_get_signal(l->ui, l->index_on).focused || !count || !rows || l->drag.id.id ||
      (l->renaming.node && l->renaming.in_list))
    return false;
  size_t at = entry_of(l, l->index_cursor);
  if (at < count && at == l->index_on_at && l->index_at.rows == rows) return false;
  // A running game changes the list all the time. Whoever has scrolled to something else isn't pulled back.
  if (l->play == SES_PLAYING && !in_view(l, l->index_on_at % rows)) return false;
  const look_node *n = at < count ? NULL : look_node_of(l, l->index_cursor);
  for (uint32_t up = n ? n->parent : 0; up && at == count; up = l->nodes[up].parent)
    at = entry_of(l, l->nodes[up].id); // Folded into it.
  if (at == count) at = l->index_on_at < count ? l->index_on_at : count - 1;
  l->index_cursor = id_at(l, at);
  return true;
}

// A name can only be typed in an entry that is there. What a filter hides is renamed at the head of the page.
static void bring_name(look *l) {
  if (!l->renaming.node || !l->renaming.in_list || !l->renaming.fresh) return;
  size_t at = entry_of(l, l->renaming.node);
  if (at == l->entry_count) {
    l->renaming.in_list = false;
    return;
  }
  l->index_cursor = l->renaming.node;
  l->index_go = false; // The field takes the keyboard, not its entry.
  spfx_ui_list_reveal(l->ui, l->index_at.list, (int64_t)(at % l->index_at.rows));
}

// ---- One entry ----

// A click chooses one. With the command key it adds or takes away, with Shift everything up to it.
static void choose(look *l, size_t entry, uint8_t mods) {
  ses_item item = l->nodes[l->entries[entry].node].row.item;
  look_place_stop(l); // Something else is wanted now.
  l->index_cursor = id_at(l, entry);
  l->index_go = true;
  l->index_chose = true;
  l->index_first = mods ? 0 : l->index_cursor;
  if ((mods & SPFX_UI_MOD_SHIFT) && l->chosen_count) {
    choose_range(l, l->entry_chosen < l->entry_count ? l->entry_chosen : entry, entry,
                 mods & SPFX_UI_MOD_PRIMARY);
  } else if (mods & SPFX_UI_MOD_PRIMARY) {
    l->index_anchor = l->index_cursor;
    ses_select_item(l->ses, item, SES_SELECT_TOGGLE);
  } else {
    l->wanted = item;
    look_ask(l, LOOK_DO_CHOOSE, 0);
  }
  spfx_ui_invalidate(l->ui, l->screen);
}

// The first click may have moved the rows: a cut one comes up whole, and the parts of what was chosen before
// fold. The second one is about the same thing, whatever is under the pointer now.
static bool second_click(look *l, spfx_ui_signal s) {
  if (!s.double_clicked || s.mods || !l->index_first || l->chosen_count != 1 ||
      look_node_id(l->chosen) != l->index_first)
    return false;
  l->index_cursor = l->index_first; // The press took the keyboard to where it landed.
  l->index_go = true;
  look_ask(l, LOOK_DO_FRAME, 0); // As in the outline.
  return true;
}

// Where no entry is, a click is no first one.
static void click_beside(look *l, spfx_ui_signal s, bool *held) {
  *held |= s.held;
  if (s.activated && !second_click(l, s)) l->index_first = 0;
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
                               .tip = row->name, // Shown while the column cuts it.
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
  bool carried = l->drag.id.id == id.id;
  if (s.dragging && s.held && !l->drag.id.id) {
    if (!chosen) { // What is taken is chosen, as in a tree.
      ses_select_item(l->ses, row->item, SES_SELECT_ONLY);
      l->index_cursor = node->id;
      l->index_chose = true;
    }
    l->drag.id = id;
    l->drag.scrolled = l->clock;
    l->drag.node = node->id;
    spfx_ui_focus(l->ui, id); // Its row stays built then, however far the list scrolls on.
    spfx_ui_invalidate(l->ui, l->screen);
  }
  if (s.focused) l->index_on = id;
  if (s.focused && !l->index_go && !carried) l->index_cursor = node->id;
  if (s.activated && !s.dragging && !second_click(l, s)) // Letting go of what was dragged is no click.
    choose(l, entry, s.mods);
  if (s.context) {
    if (!chosen) { // A menu is about what is chosen.
      ses_select_item(l->ses, row->item, SES_SELECT_ONLY);
      keep_in_place(l, node);
      l->index_chose = true;
      spfx_ui_invalidate(l->ui, l->screen);
    }
    l->index_cursor = node->id; // Once the menu is gone, the keyboard goes on from here.
    l->index_go = true;
  }
  if (l->index_go && l->index_cursor == node->id && !look_renames(l, node->id)) {
    spfx_ui_focus(l->ui, id);
    l->index_on = id;
    l->index_go = false;
  }
  look_thing_menu(l, id);
  return s.hovered;
}

// ---- The field for finding ----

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

// The keyboard has come to the list or to one of its rows, which only hold the entries: it goes on to the one
// it was on. After a press it takes one that is in view instead, so that the list doesn't move away from
// under the pointer; not if the rows only changed under it.
static void arrive(look *l, spfx_ui_signal s, bool moved) {
  if (!s.focused || !l->entry_count) return; // An empty list would take the keyboard back later.
  bool going = l->index_go;                  // Somebody has said where it goes.
  l->index_go = true;
  size_t rows = l->index_at.rows;
  if (going || moved || s.focus_ring || !rows || in_view(l, cursor_at(l) % rows)) return;
  spfx_rect box = spfx_ui_rect_of(l->ui, l->index_at.list);
  int64_t first = (int64_t)ceilf((box.y - l->index_at.origin.y) / l->index_at.row);
  if (first >= 0 && first < (int64_t)rows) l->index_cursor = id_at(l, (size_t)first);
}

// Rows are cut in their middle at both ends, which shows that there is more. Wherever the list was left by a
// wheel or a finger, it moves on to where that is so, once it has come to rest. Not while something in it is
// `held`: the release would miss what was pressed.
static void settle(look *l, bool held) {
  spfx_rect box = spfx_ui_rect_of(l->ui, l->index_at.list);
  float row = l->index_at.row, lead = lead_of(l), scrolled = box.y + lead - l->index_at.origin.y;
  if (fabsf(scrolled - l->index_scroll) > 0.5f || fabsf(box.h - l->index_high) > 0.5f) {
    l->index_still = l->clock;
    l->index_tries = 0;
  }
  l->index_scroll = scrolled;
  l->index_high = box.h;
  float over = fmodf(scrolled, row);
  // At the very end it stays: the last row ends where the window does.
  float end = (float)l->index_at.rows * row + 2 * lead - box.h;
  if (box.h <= 0 || over < 0.5f || over > row - 0.5f || scrolled > end - 0.5f || l->drag.id.id) return;
  // Where a point is no whole number of pixels, a row may never come to stand where it should.
  if (l->index_tries >= TRIES) return;
  held |= spfx_ui_get_signal(l->ui, l->index_at.list).held;
  if (l->clock - l->index_still >= AT_REST && !held) {
    l->index_tries++;
    // The row that is cut at the nearer end comes wholly into view, which moves the list that way. While
    // finding, the list is no whole number of rows high and rests counted from its top only.
    float edge = l->finding || over <= row / 2 ? scrolled : scrolled + box.h - row;
    spfx_ui_list_reveal(l->ui, l->index_at.list, (int64_t)floorf(edge / row));
  }
  l->index_again = true;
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
  if (l->entry_chosen < count && look_node_id(l->chosen) != l->index_shows && !l->index_chose)
    l->index_cursor = look_node_id(l->chosen);
  l->index_chose = false;
  if (l->chosen_count == 1) l->index_anchor = look_node_id(l->chosen);
  bool moved = keep_keyboard(l);
  l->index_go |= moved;
  if (count) l->index_cursor = id_at(l, cursor_at(l));
  bring_name(l);
  uint64_t lit = look_lit(l);
  ses_item under = {0};
  bool unused = false, held = false; // Of the field for finding, and of an entry or the room beside them.
  if (l->finding) {                  // The scene keeps its size: the field takes its room from the list.
    unused = find_field(l, found);
    height -= found;
  }
  spfx_ui_id *ids = look_keep(l, (rows + 1) * sizeof(*ids));
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "index",
                                      .style = l->classes[LOOK_SIDE],
                                      .layout = SPFX_UI_STACK,
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(height),
                                      .flags = SPFX_UI_CLICKABLE}); // Above the first row and below the last.
  l->index_at.box = spfx_ui_last_id(l->ui);
  click_beside(l, spfx_ui_get_signal(l->ui, l->index_at.box), &held);
  l->listed |= spfx_ui_get_signal(l->ui, l->index_at.box).focus_within;
  keys(l);
  look_index_drag(l);
  spfx_ui_list_begin(l->ui, "Everything in the scene",
                     &(spfx_ui_list_desc){.count = (int64_t)rows,
                                          // A row holds several things, and must not answer as one.
                                          .row_style = l->classes[LOOK_SIDE],
                                          .keyed_cells = true,
                                          .box = {.style = l->classes[LOOK_SIDE],
                                                  .width = SPFX_UI_GROW,
                                                  .height = SPFX_UI_GROW,
                                                  .pad_x = LOOK_TOKEN(SPACE_S),
                                                  // Inside what scrolls.
                                                  .pad_y = SPFX_UI_PT(lead_of(l))}});
  int64_t row, built = -1;
  while (spfx_ui_list_next(l->ui, &row)) {
    spfx_ui_signal cells = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)); // Those without an entry.
    arrive(l, cells, moved);
    click_beside(l, cells, &held);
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
  arrive(l, spfx_ui_get_signal(l->ui, l->index_at.list), moved); // Where Tab and the list's shortcut lead.
  settle(l, held);
  follow(l, ids, (int64_t)rows);
  from_the_first(l, l->index_at.list); // After follow(), whose wish this overrules.
  if (l->index_go && count) {          // The row the keyboard goes to may not be built yet.
    spfx_ui_list_reveal(l->ui, l->index_at.list, (int64_t)(cursor_at(l) % rows));
    spfx_ui_invalidate(l->ui, l->screen);
  }
  look_index_carried(l);
  spfx_ui_end(l->ui);
  l->index_on_at = entry_of(l, l->index_cursor);
  l->index_on_rows = rows;
  uint64_t now = look_node_id(under);
  if (now || l->lit_by_list) ses_set_hovered(l->ses, under);
  l->lit_by_list = now != 0;
  if (!unused || held) return; // The entries mustn't move up under a press: its release would miss.
  l->finding = false;
  spfx_ui_invalidate(l->ui, l->screen);
}
