// Dragging an entry of the index moves the thing, as in every list: a line shows between which two it will
// land, an edge that it goes into one, and where it can't go there is neither (docs/design/actions.md, 8).
#include "look/parts.h"

#define STEP       20.0f // For each level, as the entries are set in.
#define EDGE_ZONE  24.0f // This near the list's upper or lower edge, it goes on by itself,
#define EDGE_EVERY 0.1   // by a row in this many seconds.
#define LINE       2.0f
#define AWAY       12.0f // From the pointer to the name of what it carries.

enum { BEFORE, INTO, AFTER }; // look.drag.where.

static bool is_carried(const uint64_t *carried, size_t count, uint64_t id) {
  for (size_t i = 0; i < count; i++)
    if (carried[i] == id) return true;
  return false;
}

// What goes along: everything chosen if a chosen one was taken, else just that one. What lies in another one
// that goes is not named again.
static size_t carried_things(look *l, uint64_t **out) {
  uint64_t *ids = look_keep(l, (l->entry_count + 1) * sizeof(*ids));
  size_t count = 0;
  const look_node *pressed = look_node_of(l, l->drag.node);
  *out = ids;
  if (!pressed) return 0;
  if (!ses_selected(l->ses, pressed->row.item)) {
    ids[0] = pressed->id;
    return 1;
  }
  for (size_t i = 0; i < l->entry_count; i++) {
    const look_node *n = &l->nodes[l->entries[i].node];
    bool inside = false;
    for (uint32_t up = n->parent; up; up = l->nodes[up].parent)
      inside |= is_carried(ids, count, l->nodes[up].id);
    if (!inside && ses_selected(l->ses, n->row.item)) ids[count++] = n->id;
  }
  return count;
}

// The nearest sibling before `n` that stays where it is, or 0.
static uint64_t before(const look *l, const look_node *n, const uint64_t *carried, size_t count) {
  const look_node *parent = &l->nodes[n->parent];
  uint64_t found = 0;
  for (uint32_t i = 0; i < parent->count; i++) {
    const look_node *child = &l->nodes[parent->first + i];
    if (child == n) break;
    if (!is_carried(carried, count, child->id)) found = child->id;
  }
  return found;
}

static uint64_t parent_of(const look *l, const look_node *n) {
  return n->parent ? l->nodes[n->parent].id : 0;
}

// Whether the entry is what is being carried, or lies in it.
static bool in_hand(const look *l, const look_node *n, const uint64_t *carried, size_t count) {
  if (is_carried(carried, count, n->id)) return true;
  for (uint32_t up = n->parent; up; up = l->nodes[up].parent)
    if (is_carried(carried, count, l->nodes[up].id)) return true;
  return false;
}

// Where it would land with the pointer `part` of the way down the entry and `x` into its column.
static void place(look *l, size_t at, float part, float x) {
  uint64_t *carried;
  size_t count = carried_things(l, &carried);
  if (!count) return;
  const look_entry *e = &l->entries[at];
  const look_node *n = &l->nodes[e->node];
  if (in_hand(l, n, carried, count)) return; // Where it is already. Nothing needs to be said about that.
  l->drag.over = n->id;
  l->drag.where = part < 0.25f ? BEFORE : part < 0.75f ? INTO : AFTER;
  l->drag.depth = e->depth;
  if (l->drag.where == BEFORE) {
    l->drag.parent = parent_of(l, n);
    l->drag.after = before(l, n, carried, count);
  } else if (l->drag.where == INTO) {
    l->drag.parent = n->id;
    l->drag.after = 0;
    for (uint32_t i = 0; i < n->count; i++)
      if (!is_carried(carried, count, l->nodes[n->first + i].id)) l->drag.after = l->nodes[n->first + i].id;
  } else if (at + 1 < l->entry_count && l->entries[at + 1].depth > e->depth) {
    l->drag.parent = n->id; // Below a thing that is followed by its parts: before the first of them.
    l->drag.after = 0;
    l->drag.depth = e->depth + 1;
  } else {
    // At the end of what lies in something, how far to the left the pointer is says how far out.
    int least = at + 1 < l->entry_count ? l->entries[at + 1].depth : 0;
    float edge = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S);
    while (l->drag.depth > least && x < edge + STEP * (float)l->drag.depth) {
      l->drag.depth--;
      n = &l->nodes[n->parent];
    }
    l->drag.parent = parent_of(l, n);
    l->drag.after = n->id;
  }
  l->drag.offered = look_can_move(l, carried, (int64_t)count, l->drag.parent, l->drag.after);
  if (l->drag.offered && l->drag.told) l->notice.until = 0; // It was about where it was held before.
  l->drag.told = !l->drag.offered;
}

// Near an edge of the list, and a little beyond it, more of it comes into view.
static void go_on(look *l, spfx_rect list, spfx_vec2 p) {
  bool up = p.y < list.y + EDGE_ZONE && p.y > list.y - EDGE_ZONE;
  bool down = p.y > list.y + list.h - EDGE_ZONE && p.y < list.y + list.h + EDGE_ZONE;
  if (p.x < list.x || p.x >= list.x + list.w || (!up && !down)) {
    l->drag.scrolled =
        l->clock; // Only what stays there goes on: the way out of the list leads across the edge.
    return;
  }
  if (l->clock - l->drag.scrolled < EDGE_EVERY) return;
  // The row that is cut at that edge comes wholly into view.
  float edge = up ? list.y : list.y + list.h - 1;
  int64_t row = (int64_t)floorf((edge - l->index_at.origin.y) / l->index_at.row);
  if (row < 0 || row >= (int64_t)l->index_at.rows) return;
  l->drag.scrolled = l->clock;
  spfx_ui_list_reveal(l->ui, l->index_at.list, row);
}

static void over_list(look *l, spfx_vec2 p) {
  spfx_rect list = spfx_ui_rect_of(l->ui, l->index_at.list);
  go_on(l, list, p);
  size_t rows = l->index_at.rows, count = l->entry_count;
  if (!rows || !count || p.x < list.x || p.x >= list.x + list.w || p.y < list.y || p.y >= list.y + list.h)
    return;
  float across = l->index_at.each + l->index_at.apart;
  float column = floorf((p.x - l->index_at.origin.x) / across);
  column = fminf(fmaxf(column, 0), (float)(l->index_at.columns - 1));
  float down = fmaxf((p.y - l->index_at.origin.y) / l->index_at.row, 0);
  size_t row = (size_t)down, first = (size_t)column * rows, at = first + row;
  float part = down - (float)row;
  if (row >= rows || at >= count) { // Below the last one of a column.
    at = first + rows - 1 < count ? first + rows - 1 : count - 1;
    part = 1;
  }
  place(l, at, part, p.x - l->index_at.origin.x - column * across);
}

// A move changes what the rest of this build was made of, as a choice in a tree does.
static void drop(look *l) {
  uint64_t *carried;
  size_t count = carried_things(l, &carried);
  if (count) look_move(l, carried, (int64_t)count, l->drag.parent, l->drag.after);
  spfx_app_redraw(l->app);
}

void look_index_give_up(look *l) {
  if (l->drag.told) l->notice.until = 0; // It was about where it was held.
  memset(&l->drag, 0, sizeof(l->drag));
}

void look_index_drag(look *l) {
  if (!l->drag.id.id) return;
  spfx_ui_signal s = spfx_ui_get_signal(l->ui, l->drag.id);
  // The toolkit still says "dragging" in the build in which the button goes up. It doesn't once the press was
  // taken back without that: the window lost the keyboard, or the entry's box went.
  if (!s.dragging) {
    look_index_give_up(l);
    return;
  }
  if (!l->drag.given_up) {
    spfx_rect box = spfx_ui_rect_of(l->ui, l->drag.id);
    l->drag.pointer = (spfx_vec2){box.x + s.pointer.x, box.y + s.pointer.y};
    l->drag.over = 0;
    l->drag.offered = false;
    over_list(l, l->drag.pointer); // Also as it is let go: it may just have got there.
  }
  if (s.held) {
    l->index_again |= !l->drag.given_up; // It goes on for as long as the button is down.
    return;
  }
  if (!l->drag.given_up && l->drag.offered) drop(l);
  memset(&l->drag, 0, sizeof(l->drag));
}

static void draw_mark(spfx_ui_draw *draw, spfx_rect r, void *user) {
  look *l = user;
  spfx_color accent = spfx_ui_draw_color(draw, SPFX_UI_C_ACCENT);
  float radius = spfx_ui_points(l->ui, SPFX_UI_N_RADIUS_S);
  if (l->drag.where == INTO) {
    spfx_ui_draw_rect(draw, r, (spfx_color){0}, radius, LINE, accent);
    return;
  }
  float x = r.x + spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S) + STEP * (float)l->drag.depth;
  float y = l->drag.where == BEFORE ? r.y : r.y + r.h - LINE;
  spfx_ui_draw_rect(draw, (spfx_rect){x, y, r.x + r.w - x, LINE}, accent, LINE / 2, 0, accent);
}

void look_index_mark(look *l, const look_node *n, spfx_ui_box *box) {
  if (!l->drag.id.id || l->drag.given_up) return;
  if (n->id == l->drag.node) box->cursor = l->drag.offered ? SPFX_UI_CURSOR_ARROW : SPFX_UI_CURSOR_NO;
  if (n->id != l->drag.over || !l->drag.offered) return;
  box->draw = draw_mark;
  box->draw_user = l;
}

void look_index_carried(look *l) {
  if (!l->drag.id.id || l->drag.given_up) return;
  uint64_t *carried;
  size_t count = carried_things(l, &carried);
  const look_node *first = count ? look_node_of(l, carried[0]) : NULL;
  if (!first) return;
  spfx_rect box = spfx_ui_rect_of(l->ui, l->index_at.box);
  float x = l->drag.pointer.x - box.x + AWAY, y = l->drag.pointer.y - box.y + AWAY;
  float high = spfx_ui_points(l->ui, SPFX_UI_N_CONTROL_H);
  if (y + high > box.h) y -= high + AWAY + AWAY / 2; // Above the pointer where there is no room below.
  spfx_ui_label(l->ui, count == 1 ? first->row.name : look_text(l, "%zu things", count),
                &(spfx_ui_box){.id = "carried",
                               .style = SPFX_UI_STYLE_TOOLTIP,
                               .anchor = SPFX_UI_TOP_LEFT,
                               .offset = {x, y},
                               .pad_x = LOOK_TOKEN(SPACE_S),
                               .pad_y = LOOK_TOKEN(SPACE_XS),
                               .flags = SPFX_UI_PASSTHROUGH});
}
