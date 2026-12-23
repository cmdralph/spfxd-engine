// Virtual rows and the list made of them. Rows have one height, so which of them show is a division, and a
// list of ten million costs what its view does. A row that has the focus or an edit is built wherever it is.
#include "ui/widgets.h"

#define OVERSCAN 4   // Rows built beyond each edge.
#define SEARCH   256 // How far a row is looked for, by its key, when the data shifts.

// ---- Rows ----

static double pads_of(const ui_node *n) {
  return n->pad[UI_Y][0] + n->pad[UI_Y][1];
}

void ui_rows_plan(ui_rows *rows, ui_node *container, int64_t count, double height) {
  *rows = (ui_rows){.count = BAS_MAX(count, 0), .height = height};
  double extent = (double)rows->count * height, view = container->size[UI_Y];
  double most = BAS_MAX(extent + pads_of(container) - view, 0.0);
  container->scroll[UI_Y] = BAS_MAX(BAS_MIN(container->scroll[UI_Y], most), 0.0);
  double from = container->scroll[UI_Y] - container->pad[UI_Y][0];
  int64_t first = (int64_t)floor(from / height) - OVERSCAN, end = (int64_t)ceil((from + view) / height);
  rows->first = BAS_MAX(BAS_MIN(first, rows->count), 0);
  rows->end = BAS_MAX(BAS_MIN(end + OVERSCAN, rows->count), rows->first);
  rows->next = rows->first;
  container->decl.extent = extent;
  container->decl.covered_from = (double)rows->first * height;
  container->decl.covered_to = (double)rows->end * height;
}

void ui_rows_keep(ui_rows *rows, int64_t row) {
  if (row < 0 || row >= rows->count || (row >= rows->first && row < rows->end)) return;
  int at = 0;
  while (at < rows->extras && rows->extra[at] < row) at++;
  if (rows->extras == UI_ROW_EXTRAS || (at < rows->extras && rows->extra[at] == row)) return;
  memmove(&rows->extra[at + 1], &rows->extra[at], sizeof(rows->extra[0]) * (size_t)(rows->extras - at));
  rows->extra[at] = row;
  rows->extras++;
}

bool ui_rows_next(ui_rows *rows, int64_t *row) {
  bool waiting = rows->extra_next < rows->extras;
  if (waiting && rows->extra[rows->extra_next] < rows->first) {
    *row = rows->extra[rows->extra_next++];
  } else if (rows->next < rows->end) {
    *row = rows->next++;
  } else if (waiting) {
    *row = rows->extra[rows->extra_next++];
  } else {
    return false;
  }
  return true;
}

ui_node *ui_rows_open(spfx_ui *ui, const ui_rows *rows, int64_t row, spfx_ui_box box, ui_widget widget,
                      const char *name) {
  box.height = SPFX_UI_PT((float)rows->height);
  box.width = SPFX_UI_GROW;
  box.layout = SPFX_UI_ROW;
  box.align = SPFX_UI_CENTER;
  box.flags |= SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE | SPFX_UI_CLIP;
  ui_node *n = ui_open(ui, &box, widget, name);
  if (!n->id) return n;
  n->decl.placed_at = true;
  n->decl.at = (double)row * rows->height;
  n->decl.position = (int32_t)BAS_MIN(row + 1, INT32_MAX);
  n->decl.set_size = (int32_t)BAS_MIN(rows->count, INT32_MAX);
  n->decl.keys = UI_KEYS_Y | UI_KEYS_PAGES | UI_KEYS_ACTIVATE;
  n->decl.no_tab = true; // The list is one Tab stop.
  return n;
}

void ui_anchor_take(ui_anchor *anchor, const ui_node *container, int64_t count, double height) {
  double scroll = container->scroll[UI_Y], at = scroll - container->pad[UI_Y][0];
  *anchor = (ui_anchor){.count = count, .height = height, .scroll = scroll};
  if (at <= 0 || !count) return;
  anchor->held = true;
  anchor->row = BAS_MIN((int64_t)(at / height), count - 1);
  anchor->into = at / height - (double)anchor->row;
}

bool ui_anchor_follows(const ui_anchor *anchor, int64_t row, uint64_t before, uint64_t after) {
  return row == anchor->row || (before && before == anchor->before) || (after && after == anchor->after);
}

void ui_anchor_hold(const ui_anchor *anchor, ui_node *container, int64_t row, double height) {
  double scroll = container->scroll[UI_Y], pad = container->pad[UI_Y][0];
  // Nothing moved it, or it has been scrolled back to the start since.
  if (!anchor->held || (row == anchor->row && !(fabs(height - anchor->height) > 0)) || scroll <= pad) return;
  double since = (scroll - anchor->scroll) * (height / anchor->height);
  container->scroll[UI_Y] = pad + ((double)row + anchor->into) * height + since;
}

bool ui_rows_show(ui_node *container, double height, int64_t row) {
  double view = container->size[UI_Y] - pads_of(container), at = container->scroll[UI_Y];
  double top = (double)row * height;
  if (view <= 0) return false;
  double to = top < at ? top : top + height > at + view ? BAS_MIN(top, top + height - view) : at;
  container->scroll[UI_Y] = to;
  return to != at;
}

ui_node *ui_rows_holding(const ui_surface *surface, const ui_node *container, uint64_t id) {
  for (ui_node *n = id ? ui_node_by_id(surface, id) : NULL; n && n->parent; n = ui_at(surface, n->parent))
    if (n->parent == container->index)
      return n->decl.widget == UI_W_ROW || n->decl.widget == UI_W_TREE_ROW ? n : NULL;
  return NULL;
}

bool ui_rows_await(const ui_surface *surface, const ui_node *container) {
  for (int i = 0; i < surface->popup_count; i++)
    if (ui_rows_holding(surface, container, surface->popups[i].focus_before)) return true;
  return false;
}

uint64_t ui_row_around(const spfx_ui *ui) {
  for (int d = ui->depth - 1; d > 0; d--) {
    const ui_node *n = ui_at(ui->building, ui->stack[d]);
    if (n->decl.widget == UI_W_ROW || n->decl.widget == UI_W_TREE_ROW) return n->id;
    if (n->decl.widget == UI_W_POPUP || n->decl.widget == UI_W_MENU) break;
  }
  return 0;
}

void ui_rows_leave(ui_surface *s, const ui_node *container, const ui_node *row, int64_t at, double height) {
  if (s->focus == row->id || s->reveal == s->focus) return; // A box about to be shown is not gone.
  const ui_node *focus = ui_node_by_id(s, s->focus);
  if (!focus || !(focus->decl.keys & UI_KEYS_TEXT)) return;
  spfx_rect r = container->rect, c = container->clip;
  double top = (double)r.y + container->pad[UI_Y][0] + (double)at * height - container->scroll[UI_Y];
  float from = BAS_MAX(r.y, c.y), to = BAS_MIN(r.y + r.h, c.y + c.h);
  if (!(r.h > 0) || (top + height > (double)from && top < (double)to)) return;
  s->focus = row->id; // Without scrolling back. The field sees it in this build and ends its edit.
  s->dirty = true;
}

int64_t ui_rows_step(const ui_rows *rows, const ui_node *container, const spfx_ui_event *event, int64_t row) {
  bool key = event->type == SPFX_UI_EVENT_KEY_DOWN, pad = event->type == SPFX_UI_EVENT_NAV;
  int64_t page = BAS_MAX((int64_t)((container->size[UI_Y] - pads_of(container)) / rows->height), 1), to;
  if ((key && event->key == SPFX_UI_KEY_UP) || (pad && event->nav == SPFX_UI_NAV_UP))
    to = row - 1;
  else if ((key && event->key == SPFX_UI_KEY_DOWN) || (pad && event->nav == SPFX_UI_NAV_DOWN))
    to = row + 1;
  else if (key && event->key == SPFX_UI_KEY_HOME)
    to = 0;
  else if (key && event->key == SPFX_UI_KEY_END)
    to = rows->count - 1;
  else if (key && event->key == SPFX_UI_KEY_PAGE_UP)
    to = row - page;
  else if (key && event->key == SPFX_UI_KEY_PAGE_DOWN)
    to = row + page;
  else
    return -1;
  to = BAS_MAX(BAS_MIN(to, rows->count - 1), 0);
  return to == row || !rows->count ? -1 : to;
}

// ---- The list ----

typedef struct ui_list {
  ui_rows rows;
  uint64_t (*key)(void *user, int64_t row);
  void *user;
  uint16_t row_style;
  int64_t cursor; // The row that has, or last had, the focus.
  uint64_t cursor_key;
  bool has_cursor;
  int64_t reveal, target; // Row + 1: to be scrolled to; to be focused when built.
  int64_t heir;           // Row that takes the focus from the list itself.
  uint64_t heir_id;
  int64_t successor; // Row + 1: takes the focus from a row that is no longer there.
  double extent;     // Of the last build.
  ui_anchor anchor;
} ui_list;

static void list_drop(spfx_ui *ui, void *state) {
  BAS_DELETE(ui->allocator, (ui_list *)state);
}

static uint64_t row_key(const ui_list *l, int64_t row) {
  uint64_t key = l->key ? l->key(l->user, row) : (uint64_t)row + 1;
  return key ? key : UINT64_MAX; // Zero would mean that the box has no key.
}

static void set_cursor(ui_list *l, int64_t row) {
  l->cursor = row;
  l->cursor_key = row_key(l, row);
  l->has_cursor = true;
}

// The row with `key` that was at `near`, or -1. It is looked for around that place, and around where it is if
// as many rows were added or removed above it as the list has gained or lost.
static int64_t find_key(const ui_list *l, int64_t count, uint64_t key, int64_t near) {
  int64_t shifted = near + count - l->anchor.count;
  for (int64_t d = 0; d <= SEARCH; d++)
    for (int side = 0; side < 4; side++) {
      int64_t row = (side < 2 ? near : shifted) + (side % 2 ? d : -d);
      if (row >= 0 && row < count && row_key(l, row) == key) return row;
    }
  return -1;
}

// The keys beside a row, 0 past the ends.
static uint64_t key_before(const ui_list *l, int64_t row) {
  return row > 0 ? row_key(l, row - 1) : 0;
}

static uint64_t key_after(const ui_list *l, int64_t row, int64_t count) {
  return row + 1 < count ? row_key(l, row + 1) : 0;
}

// Where the row that was at the top is now; else its old place, for whatever has moved into it.
static int64_t top_row(const ui_list *l, int64_t count) {
  int64_t row = l->key ? find_key(l, count, l->anchor.key, l->anchor.row) : -1;
  if (row >= 0 && ui_anchor_follows(&l->anchor, row, key_before(l, row), key_after(l, row, count)))
    return row;
  return BAS_MIN(l->anchor.row, count - 1);
}

// Finds the cursor's row again after the data changed. False if it is gone.
static bool find_cursor(ui_list *l, int64_t count) {
  if (!count) return false;
  if (!l->key) {
    set_cursor(l, BAS_MIN(l->cursor, count - 1));
    return true;
  }
  int64_t row = find_key(l, count, l->cursor_key, l->cursor);
  if (row >= 0) l->cursor = row;
  return row >= 0;
}

static int64_t row_at(const ui_list *l, const ui_node *row) {
  return l->rows.height > 0 ? llround(row->decl.at / l->rows.height) : 0;
}

static void list_placed(spfx_ui *ui, ui_surface *s, ui_node *n) {
  (void)ui;
  ui_list *l = n->widget;
  if (!l->reveal || n->size[UI_Y] <= 0) return;
  if (ui_rows_show(n, l->rows.height, l->reveal - 1)) s->dirty = true;
  l->reveal = 0;
}

// The focus moves among the rows by keys and pad. This happens before the rows are built. True if the list
// scrolled for it.
static bool list_keys(ui_surface *s, ui_node *n, ui_list *l, int64_t count, double height) {
  const spfx_ui_event *e = &s->routed.e;
  if (e->type != SPFX_UI_EVENT_KEY_DOWN && e->type != SPFX_UI_EVENT_NAV) return false;
  const ui_node *told = ui_node_by_id(s, s->signal_id);
  if (!told || told->parent != n->index || told->decl.widget != UI_W_ROW) return false;
  ui_rows all = {.count = count, .height = height};
  int64_t to = ui_rows_step(&all, n, e, row_at(l, told));
  if (to >= 0) {
    l->target = to + 1;
    l->successor = 0;
    return ui_rows_show(n, height, to);
  }
  if (e->type == SPFX_UI_EVENT_NAV)
    ui_focus_move(s, (spfx_ui_nav)e->nav); // A pad leaves the list at its ends.
  return false;
}

void spfx_ui_list_begin(spfx_ui *ui, const char *name, const spfx_ui_list_desc *desc) {
  spfx_ui_box box = desc->box;
  box.flags |= SPFX_UI_SCROLL_Y;
  box.layout = SPFX_UI_COLUMN;
  box.text = NULL;
  ui_default_size(&box.width, SPFX_UI_GROW, 0);
  ui_default_size(&box.height, SPFX_UI_GROW, 0);
  ui_node *n = ui_open(ui, &box, UI_W_LIST, name);
  if (!n->id) return;
  ui_surface *s = ui->building;
  n->decl.keyed_cells = desc->keyed_cells;
  ui_list *l = ui_widget_state(ui, n, sizeof(*l), list_drop);
  double height = ui_row_height(ui, s, desc->row_height);
  int64_t count = BAS_MAX(desc->count, 0);
  l->key = desc->key;
  l->user = desc->user;
  l->row_style = desc->row_style;

  ui_node *held = ui_rows_holding(s, n, s->focus), *edited = ui_rows_holding(s, n, s->editing);
  if (held) {
    l->cursor = row_at(l, held);
    l->cursor_key = held->decl.box.key;
    l->has_cursor = true;
  }
  l->successor = 0;
  if (l->has_cursor) {
    bool found = find_cursor(l, count);
    if (held && count && (!found || l->cursor_key != held->decl.box.key)) {
      // The focused row is gone: the one now in its place, or the last, takes over. Its edit ends.
      set_cursor(l, BAS_MIN(l->cursor, count - 1));
      l->successor = l->cursor + 1;
      held = edited = NULL;
    } else if (!found) {
      l->has_cursor = false;
      if (held) ui_focus_set(s, 0); // No row is left to take it.
      held = edited = NULL;
    }
  }
  // While a row has the focus, Tab passes the list by.
  if (!held && !l->successor) n->decl.box.flags |= SPFX_UI_FOCUSABLE;

  bool at_end = n->scroll[UI_Y] >= l->extent + pads_of(n) - n->size[UI_Y] - 0.5;
  if (l->anchor.held && count) ui_anchor_hold(&l->anchor, n, top_row(l, count), height);
  if (list_keys(s, n, l, count, height))
    at_end = n->scroll[UI_Y] >= (double)count * height + pads_of(n) - n->size[UI_Y] - 0.5;
  if (desc->stick_to_end && at_end) n->scroll[UI_Y] = (double)count * height + pads_of(n);
  l->extent = (double)count * height;
  if (l->reveal > count) l->reveal = count;
  if (l->reveal && n->size[UI_Y] > 0) {
    ui_rows_show(n, height, l->reveal - 1);
    l->reveal = 0;
  }
  if (held && !l->successor) ui_rows_leave(s, n, held, l->cursor, height);
  int64_t edited_row = edited ? row_at(l, edited) : -1;
  ui_rows_plan(&l->rows, n, count, height);
  ui_anchor_take(&l->anchor, n, count, height);
  if (l->anchor.held) {
    l->anchor.key = row_key(l, l->anchor.row);
    l->anchor.before = key_before(l, l->anchor.row);
    l->anchor.after = key_after(l, l->anchor.row, count);
  }

  l->heir = -1;
  l->heir_id = 0;
  if (s->focus == n->id && count) {
    l->heir = l->has_cursor ? l->cursor : BAS_MIN((int64_t)(n->scroll[UI_Y] / height), count - 1);
    ui_rows_keep(&l->rows, l->heir);
    if (s->focus_visible) ui_rows_show(n, height, l->heir);
  }
  if (l->has_cursor && (held || ui_rows_await(s, n))) ui_rows_keep(&l->rows, l->cursor);
  ui_rows_keep(&l->rows, l->target - 1);
  ui_rows_keep(&l->rows, l->successor - 1);
  ui_rows_keep(&l->rows, edited_row);
  n->decl.placed = list_placed;
}

// The depth of the innermost open box of this kind, or -1.
static int open_depth(const spfx_ui *ui, ui_widget widget) {
  for (int d = ui->depth; d > 0; d--)
    if (ui_at(ui->building, ui->stack[d])->decl.widget == widget) return d;
  return -1;
}

// Closes the row that is open and returns the list's box, or NULL if there is no list.
static ui_node *back_to_list(spfx_ui *ui) {
  if (!ui->building || ui->ignored) return NULL;
  int depth = open_depth(ui, UI_W_LIST);
  if (depth < 0) return NULL;
  BAS_ASSERT(ui->depth <= depth + 1, "A box begun inside a list row wasn't ended.");
  while (ui->depth > depth) ui_close(ui);
  return ui_at(ui->building, ui->stack[depth]);
}

bool spfx_ui_list_next(spfx_ui *ui, int64_t *row) {
  ui_node *n = back_to_list(ui);
  if (!n) return false;
  ui_surface *s = ui->building;
  ui_list *l = n->widget;
  int64_t at;
  if (!ui_rows_next(&l->rows, &at)) return false;
  spfx_ui_box box = {.key = row_key(l, at),
                     .style = l->row_style,
                     .pad_x = UI_TOKEN_SIZE(UI_S),
                     .gap = UI_TOKEN_SIZE(UI_XS)};
  ui_node *r = ui_rows_open(ui, &l->rows, at, box, UI_W_ROW, NULL);
  if (!r->id) {
    ui_close(ui);
    return false;
  }
  spfx_ui_signal signal = ui_signal_of(s, r);
  if (signal.pressed || signal.context) {
    // Without scrolling, so that the second click of a double click lands on the same row.
    s->focus = r->id;
    s->dirty = true;
    set_cursor(l, at);
    l->heir = -1;
  }
  if (l->target == at + 1) {
    ui_focus_set(s, r->id);
    set_cursor(l, at);
    l->target = 0;
  }
  if (l->successor == at + 1) {
    s->focus = r->id; // Without scrolling: the view may have been moved elsewhere.
    s->dirty = true;
    l->successor = 0;
  }
  if (l->heir == at) l->heir_id = r->id;
  *row = at;
  return true;
}

void spfx_ui_list_end(spfx_ui *ui) {
  ui_node *n = back_to_list(ui);
  if (n) {
    ui_surface *s = ui->building;
    ui_list *l = n->widget;
    if (s->focus == n->id && l->heir_id) {
      if (s->focus_visible) {
        ui_focus_set(s, l->heir_id);
      } else {
        s->focus = l->heir_id;
        s->dirty = true;
      }
      set_cursor(l, l->heir);
    }
    l->target = 0;
  }
  ui_close(ui);
}

void ui_list_start(spfx_ui *ui, int64_t row) {
  ui_node *n = ui->building && !ui->ignored ? ui_at(ui->building, ui->stack[ui->depth]) : NULL;
  if (!n || n->widget_free != list_drop) return;
  ui_list *l = n->widget;
  if (row < 0 || row >= l->rows.count) return;
  set_cursor(l, row);
  l->reveal = row + 1;
  ui_rows_keep(&l->rows, row);
  if (l->heir >= 0) l->heir = row;
}

void spfx_ui_list_reveal(spfx_ui *ui, spfx_ui_id list, int64_t row) {
  ui_surface *s;
  ui_node *n = ui_find_node(ui, list.id, &s);
  if (!n || n->widget_free != list_drop || row < 0) return;
  ((ui_list *)n->widget)->reveal = row + 1;
  s->dirty = true;
}
