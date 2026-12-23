// The text field, and the one-line editor that typed numbers share with it: caret and selection on grapheme
// boundaries, clipboard, undo within one edit, and text from input methods.
#include "ui/widgets.h"

enum { BURST_NONE, BURST_TYPING, BURST_DELETING };

// ---- The text itself ----

static spfx_str view_of(const ui_line *line) {
  return (spfx_str){line->text ? line->text : "", line->len};
}

// The grapheme boundary at or after `at`.
static size_t boundary(spfx_str text, size_t at) {
  if (at >= text.len) return text.len;
  if (!at) return 0;
  return txt_grapheme_next(text, txt_grapheme_prev(text, at));
}

static void reserve(spfx_ui *ui, ui_line *line, size_t length) {
  if (length + 1 <= line->cap) return;
  size_t cap = BAS_MAX(line->cap * 2, length + 32);
  line->text = bas_realloc(ui->allocator, line->text, line->cap, cap);
  line->cap = cap;
}

void ui_line_set(spfx_ui *ui, ui_line *line, const char *text, size_t length, size_t max) {
  line->max = max;
  if (length > max) length = txt_fit_bytes((spfx_str){text, length}, max);
  reserve(ui, line, length);
  memmove(line->text, text, length);
  line->text[length] = 0;
  line->len = length;
  line->caret = boundary(view_of(line), line->caret);
  line->anchor = boundary(view_of(line), line->anchor);
}

void ui_line_select_all(ui_line *line) {
  line->anchor = 0;
  line->caret = line->len;
  line->trailing = true;
}

static void splice(spfx_ui *ui, ui_line *line, size_t from, size_t to, const char *with, size_t length) {
  size_t after = line->len - to;
  reserve(ui, line, from + length + after);
  memmove(line->text + from + length, line->text + to, after);
  if (length) memcpy(line->text + from, with, length);
  line->len = from + length + after;
  line->text[line->len] = 0;
}

// ---- Undo ----

static void snapshot_free(spfx_ui *ui, ui_snapshot *s) {
  bas_free(ui->allocator, s->text, s->len + 1);
  *s = (ui_snapshot){0};
}

static void clear_steps(spfx_ui *ui, ui_snapshot *steps, int *count) {
  while (*count) snapshot_free(ui, &steps[--*count]);
}

static void keep_step(spfx_ui *ui, const ui_line *line, ui_snapshot *steps, int *count) {
  if (*count == UI_UNDO_MAX) {
    snapshot_free(ui, &steps[0]);
    memmove(steps, steps + 1, sizeof(*steps) * (UI_UNDO_MAX - 1));
    --*count;
  }
  ui_snapshot *s = &steps[(*count)++];
  *s = (ui_snapshot){.len = line->len, .caret = line->caret, .anchor = line->anchor};
  s->text = bas_alloc(ui->allocator, line->len + 1);
  if (line->len) memcpy(s->text, line->text, line->len);
  s->text[line->len] = 0;
}

// Records the state before a change, unless it continues the burst that the last step already covers.
static void before_change(spfx_ui *ui, ui_line *line, int burst) {
  bool same = burst != BURST_NONE && line->burst == burst && line->caret == line->anchor &&
              ui->now_ns - line->burst_ns < UI_BURST_NS && line->undo_count;
  if (!same) keep_step(ui, line, line->undo, &line->undo_count);
  clear_steps(ui, line->redo, &line->redo_count);
  line->burst = burst;
  line->burst_ns = ui->now_ns;
}

static bool step_history(spfx_ui *ui, ui_line *line, bool redo) {
  ui_snapshot *from = redo ? line->redo : line->undo, *to = redo ? line->undo : line->redo;
  int *from_count = redo ? &line->redo_count : &line->undo_count;
  int *to_count = redo ? &line->undo_count : &line->redo_count;
  if (!*from_count) return false;
  keep_step(ui, line, to, to_count);
  ui_snapshot *s = &from[--*from_count];
  splice(ui, line, 0, line->len, s->text, BAS_MIN(s->len, line->max));
  line->caret = boundary(view_of(line), s->caret);
  line->anchor = boundary(view_of(line), s->anchor);
  line->burst = BURST_NONE;
  snapshot_free(ui, s);
  return true;
}

void ui_line_forget(spfx_ui *ui, ui_line *line) {
  clear_steps(ui, line->undo, &line->undo_count);
  clear_steps(ui, line->redo, &line->redo_count);
  line->burst = BURST_NONE;
  line->composing = false;
  line->compose_len = 0;
}

void ui_line_free(spfx_ui *ui, ui_line *line) {
  ui_line_forget(ui, line);
  bas_free(ui->allocator, line->text, line->cap);
  bas_free(ui->allocator, line->compose, line->compose_cap);
  line->text = line->compose = NULL;
  line->len = line->cap = line->compose_cap = 0;
}

// ---- Changes ----

// Text from outside as one clean line: breaks and tabs become spaces, other controls go, bad bytes show.
static size_t clean(const char *text, size_t length, char *out) {
  spfx_str in = {text, length};
  size_t at = 0, n = 0;
  uint32_t before = 0;
  while (at < in.len) {
    uint32_t c = bas_utf8_next(in, &at);
    bool after_cr = before == '\r' && c == '\n';
    before = c;
    if (after_cr) continue;
    if (c == '\n' || c == '\r' || c == '\t' || c == 0x2028 || c == 0x2029) c = ' ';
    if (c < 0x20 || (c >= 0x7f && c < 0xa0)) continue;
    n += (size_t)bas_utf8_encode(c, out + n);
  }
  return n;
}

// Replaces the selection. True if the text is different now.
static bool insert(spfx_ui *ui, ui_line *line, const char *text, int burst) {
  size_t length = text ? strlen(text) : 0, room = length * 3 + 1;
  char *flat = bas_alloc(ui->allocator, room);
  size_t n = clean(text ? text : "", length, flat);
  size_t from = BAS_MIN(line->caret, line->anchor), to = BAS_MAX(line->caret, line->anchor);
  size_t left = line->len - (to - from);
  n = txt_fit_bytes((spfx_str){flat, n}, line->max > left ? line->max - left : 0);
  bool changes = n != to - from || (n && memcmp(line->text + from, flat, n) != 0);
  if (changes) {
    before_change(ui, line, burst);
    splice(ui, line, from, to, flat, n);
  }
  line->caret = line->anchor = boundary(view_of(line), from + n);
  line->trailing = true;
  bas_free(ui->allocator, flat, room);
  return changes;
}

static bool erase(spfx_ui *ui, ui_line *line, size_t to, int burst) {
  size_t from = BAS_MIN(line->caret, line->anchor), end = BAS_MAX(line->caret, line->anchor);
  if (from == end) {
    from = BAS_MIN(line->caret, to);
    end = BAS_MAX(line->caret, to);
  }
  if (from == end) return false;
  before_change(ui, line, burst);
  splice(ui, line, from, end, NULL, 0);
  line->caret = line->anchor = boundary(view_of(line), from);
  return true;
}

// Where deleting a word ends: past the spaces, then to the far side of the word there. It goes by the order
// of the text, not by what is seen, so in mixed text it can differ from where a move by word goes.
static size_t word_edge(const ui_line *line, bool forward) {
  spfx_str text = view_of(line);
  size_t at = line->caret, start = 0, end = 0;
  if (forward) {
    while (at < text.len && text.ptr[at] == ' ') at++;
    if (at >= text.len) return text.len;
    txt_word_at(text, at, &start, &end);
    return BAS_MAX(end, at);
  }
  while (at && text.ptr[at - 1] == ' ') at--;
  if (!at) return 0;
  txt_word_at(text, txt_grapheme_prev(text, at), &start, &end);
  return BAS_MIN(start, at);
}

// ---- Keys ----

#ifdef __APPLE__
#define WORD_MOD SPFX_UI_MOD_ALT
#else
#define WORD_MOD SPFX_UI_MOD_CTRL
#endif

static float caret_x(const txt_layout *layout, size_t at) {
  return txt_layout_caret(layout, (txt_pos){.byte = (uint32_t)at}).x;
}

static void move_caret(spfx_ui *ui, const ui_surface *s, const ui_node *node, ui_line *line, txt_move move,
                       bool extend) {
  const txt_layout *layout = ui_plain_text(ui, s, node, line->text ? line->text : "");
  bool step = move == TXT_LEFT || move == TXT_RIGHT;
  if (step && !extend && line->caret != line->anchor) {
    // An arrow leaves a selection at the end it points to, which in mixed text isn't the logical one.
    bool anchor_left = caret_x(layout, line->anchor) < caret_x(layout, line->caret);
    if (anchor_left == (move == TXT_LEFT)) line->caret = line->anchor;
  } else {
    float goal = -1;
    txt_pos to = txt_layout_move(layout, (txt_pos){(uint32_t)line->caret, line->trailing}, move, &goal);
    line->caret = BAS_MIN((size_t)to.byte, line->len);
    line->trailing = to.trailing;
  }
  if (!extend) line->anchor = line->caret;
  line->burst = BURST_NONE;
}

static void copy_selection(spfx_ui *ui, const ui_line *line) {
  size_t from = BAS_MIN(line->caret, line->anchor), to = BAS_MAX(line->caret, line->anchor);
  if (from == to) return;
  char *text = bas_arena_strdup(ui->arena, (spfx_str){line->text + from, to - from});
  ui_clipboard_write(ui, text);
}

// Editing with the platform's main modifier. True if the text changed.
static bool command(spfx_ui *ui, ui_surface *s, ui_line *line, const spfx_ui_event *e) {
  switch (e->key) {
  case 'a': ui_line_select_all(line); return false;
  case 'c': copy_selection(ui, line); return false;
  case 'x': copy_selection(ui, line); return erase(ui, line, line->caret, BURST_NONE);
  case 'v': ui_clipboard_read(ui, s); return false;
  case 'z': return step_history(ui, line, e->mods & SPFX_UI_MOD_SHIFT);
  case 'y': return step_history(ui, line, true);
  default: return false;
  }
}

static unsigned key(spfx_ui *ui, ui_surface *s, const ui_node *node, ui_line *line, const spfx_ui_event *e) {
  // While composing, keys belong to the input method, and so do the Return and Escape that end it.
  if (line->composing) return 0;
  if ((e->key == SPFX_UI_KEY_ENTER || e->key == SPFX_UI_KEY_ESCAPE) && line->composed_ns == ui->now_ns)
    return 0;
  bool shift = e->mods & SPFX_UI_MOD_SHIFT, primary = e->mods & SPFX_UI_MOD_PRIMARY;
  bool word = e->mods & WORD_MOD, whole = false;
#ifdef __APPLE__
  whole = primary; // Cmd and an arrow goes to the end of the line.
  if ((e->mods & SPFX_UI_MOD_CTRL) && !primary && (e->key == 'a' || e->key == 'e')) {
    move_caret(ui, s, node, line, e->key == 'a' ? TXT_LINE_START : TXT_LINE_END, shift);
    return 0;
  }
#endif
  bool changed = false;
  switch (e->key) {
  case SPFX_UI_KEY_ENTER: return UI_LINE_ENTER;
  case SPFX_UI_KEY_ESCAPE: return UI_LINE_ESCAPE;
  case SPFX_UI_KEY_LEFT:
    move_caret(ui, s, node, line, whole ? TXT_LINE_START : word ? TXT_WORD_LEFT : TXT_LEFT, shift);
    break;
  case SPFX_UI_KEY_RIGHT:
    move_caret(ui, s, node, line, whole ? TXT_LINE_END : word ? TXT_WORD_RIGHT : TXT_RIGHT, shift);
    break;
  case SPFX_UI_KEY_HOME: move_caret(ui, s, node, line, TXT_LINE_START, shift); break;
  case SPFX_UI_KEY_END: move_caret(ui, s, node, line, TXT_LINE_END, shift); break;
  case SPFX_UI_KEY_BACKSPACE:
    changed = erase(ui, line,
                    whole  ? 0
                    : word ? word_edge(line, false)
                           : txt_grapheme_prev(view_of(line), line->caret),
                    BURST_DELETING);
    break;
  case SPFX_UI_KEY_DELETE:
    changed = erase(ui, line,
                    whole  ? line->len
                    : word ? word_edge(line, true)
                           : txt_grapheme_next(view_of(line), line->caret),
                    BURST_DELETING);
    break;
  default:
    if (primary) changed = command(ui, s, line, e);
    break;
  }
  return changed ? UI_LINE_CHANGED : 0;
}

// The byte after `count` code points.
static size_t byte_of(spfx_str text, int32_t count) {
  size_t at = 0;
  for (int32_t i = 0; i < count && at < text.len; i++) bas_utf8_next(text, &at);
  return at;
}

static void compose(spfx_ui *ui, ui_line *line, const spfx_ui_event *e) {
  const char *text = e->text ? e->text : "";
  size_t length = strlen(text);
  if (!length) {
    if (line->composing) line->composed_ns = ui->now_ns;
    line->composing = false;
    line->compose_len = 0;
    return;
  }
  size_t room = length * 3 + 1;
  if (room > line->compose_cap) {
    line->compose = bas_realloc(ui->allocator, line->compose, line->compose_cap, room);
    line->compose_cap = room;
  }
  line->compose_len = clean(text, length, line->compose);
  line->compose[line->compose_len] = 0;
  spfx_str shown = {line->compose, line->compose_len};
  line->compose_from = e->sel_start < 0 ? shown.len : byte_of(shown, e->sel_start);
  line->compose_to = line->compose_from;
  if (e->sel_start >= 0 && e->sel_length > 0)
    line->compose_to +=
        byte_of((spfx_str){shown.ptr + line->compose_from, shown.len - line->compose_from}, e->sel_length);
  line->composing = true;
}

unsigned ui_line_event(spfx_ui *ui, ui_surface *s, const ui_node *node, ui_line *line, const ui_event *ev) {
  const spfx_ui_event *e = &ev->e;
  if (ev->action) {
    if (ev->action != SPFX_UI_ACT_SET_VALUE) return 0;
    ui_line_select_all(line);
    bool changed = insert(ui, line, e->text, BURST_NONE);
    return (changed ? UI_LINE_CHANGED : 0) | UI_LINE_ENTER;
  }
  unsigned out = 0;
  switch (e->type) {
  case SPFX_UI_EVENT_TEXT:
    // Text may end a composition before the event that empties it: Return in this update is still the input
    // method's.
    if (line->composing) line->composed_ns = ui->now_ns;
    line->composing = false;
    line->compose_len = 0;
    out = insert(ui, line, e->text, BURST_TYPING) ? UI_LINE_CHANGED : 0;
    break;
  case SPFX_UI_EVENT_PASTE: out = insert(ui, line, e->text, BURST_NONE) ? UI_LINE_CHANGED : 0; break;
  case SPFX_UI_EVENT_COMPOSITION: compose(ui, line, e); break;
  case SPFX_UI_EVENT_KEY_DOWN: out = key(ui, s, node, line, e); break;
  case SPFX_UI_EVENT_NAV:
    if (e->nav == SPFX_UI_NAV_ACCEPT) out = UI_LINE_ENTER;
    if (e->nav == SPFX_UI_NAV_CANCEL) out = UI_LINE_ESCAPE;
    break;
  default: break;
  }
  line->typed_ns = ui->now_ns;
  return out;
}

bool ui_line_force(spfx_ui *ui, ui_surface *s, ui_line *line) {
  if (!line->composing) return false;
  line->composing = false;
  bool changed = insert(ui, line, line->compose, BURST_TYPING);
  line->compose_len = 0;
  // Stopping throws away what the input method still has queued, so it doesn't arrive a second time.
  ui_text_input(ui, s, NULL);
  return changed;
}

// ---- Pointer ----

static spfx_vec2 origin_of(const ui_surface *s, const txt_layout *layout, spfx_rect area, float scroll) {
  float scale = s->scale, height = txt_layout_size(layout).line_height / scale;
  float x = area.x - scroll, y = area.y + (area.h - height) / 2;
  return (spfx_vec2){floorf(x * scale + 0.5f) / scale, floorf(y * scale + 0.5f) / scale};
}

void ui_line_pointer(spfx_ui *ui, const ui_surface *s, const ui_node *node, ui_line *line, spfx_rect area,
                     spfx_vec2 at, int clicks, bool extend) {
  const txt_layout *layout = ui_plain_text(ui, s, node, line->text ? line->text : "");
  spfx_vec2 origin = origin_of(s, layout, area, line->scroll);
  float scale = s->scale;
  txt_pos pos = txt_layout_hit(layout, (at.x - origin.x) * scale, (at.y - origin.y) * scale);
  size_t byte = BAS_MIN((size_t)pos.byte, line->len);
  line->trailing = pos.trailing;
  line->burst = BURST_NONE;
  line->typed_ns = ui->now_ns;
  if (clicks >= 3) {
    ui_line_select_all(line);
  } else if (clicks == 2) {
    size_t start = 0, end = 0;
    txt_word_at(view_of(line), byte, &start, &end);
    line->anchor = start;
    line->caret = end;
  } else {
    line->caret = byte;
    if (!extend) line->anchor = byte;
  }
}

// ---- Showing it ----

ui_line_view ui_line_look(spfx_ui *ui, const ui_line *line) {
  size_t from = BAS_MIN(line->caret, line->anchor), to = BAS_MAX(line->caret, line->anchor);
  if (!line->composing) {
    const char *text = bas_arena_strdup(ui->arena, view_of(line));
    return (ui_line_view){
        .text = text,
        .len = line->len,
        .caret = line->caret,
        .select_from = from,
        .select_to = to,
        .trailing = line->trailing,
    };
  }
  size_t length = line->len - (to - from) + line->compose_len;
  char *text = bas_arena_alloc(ui->arena, length + 1);
  if (from) memcpy(text, line->text, from);
  memcpy(text + from, line->compose, line->compose_len);
  if (line->len > to) memcpy(text + from + line->compose_len, line->text + to, line->len - to);
  text[length] = 0;
  return (ui_line_view){
      .text = text,
      .len = length,
      .caret = from + line->compose_to,
      .select_from = from + line->compose_from,
      .select_to = from + line->compose_to,
      .under_from = from,
      .under_to = from + line->compose_len,
      .trailing = true,
  };
}

// The caret in points, relative to the top left of the text.
static spfx_rect caret_rect(const ui_surface *s, const txt_layout *layout, const ui_line_view *view) {
  spfx_rect c = txt_layout_caret(layout, (txt_pos){(uint32_t)view->caret, view->trailing});
  float x = c.x / s->scale - UI_CARET_W / 2; // Centred on the gap between the letters.
  if (!view->caret) { // Before the first letter it would touch it, so it stands a little into the padding.
    float width = txt_layout_size(layout).width;
    if (c.x <= 0.5f)
      x -= UI_CARET_START;
    else if (c.x >= width - 0.5f) // Right to left.
      x += UI_CARET_START;
  }
  return (spfx_rect){x, c.y / s->scale, UI_CARET_W, c.h / s->scale};
}

void ui_line_follow(spfx_ui *ui, ui_surface *s, const ui_node *node, ui_line *line, const ui_line_view *view,
                    spfx_rect area, bool focused) {
  const txt_layout *layout = ui_plain_text(ui, s, node, view->text);
  spfx_rect caret = caret_rect(s, layout, view);
  float width = txt_layout_size(layout).width / s->scale + caret.w; // With the caret after the last letter.
  if (!focused) {
    line->scroll = 0;
    return;
  }
  if (caret.x + caret.w - line->scroll > area.w) line->scroll = caret.x + caret.w - area.w;
  if (caret.x < line->scroll) line->scroll = caret.x;
  line->scroll = BAS_MAX(BAS_MIN(line->scroll, width - area.w), 0.0f);
  spfx_vec2 origin = origin_of(s, layout, area, line->scroll);
  spfx_rect at = {origin.x + caret.x, origin.y + caret.y, caret.w, caret.h};
  ui_text_input(ui, s, &at);
}

static bool caret_shows(const spfx_ui *ui, const ui_line *line) {
  uint64_t idle = ui->now_ns - line->typed_ns;
  return idle >= UI_BLINK_STOP_NS || (idle / UI_BLINK_NS) % 2 == 0;
}

void ui_line_blink(spfx_ui *ui, const ui_line *line) {
  uint64_t idle = ui->now_ns - line->typed_ns;
  if (idle < UI_BLINK_STOP_NS) ui_wake_at(ui, line->typed_ns + (idle / UI_BLINK_NS + 1) * UI_BLINK_NS);
}

static void highlight(spfx_ui_draw *draw, const txt_layout *layout, spfx_vec2 origin, size_t from, size_t to,
                      float thickness, spfx_color color) {
  if (from >= to) return;
  spfx_rect rects[16];
  int count = txt_layout_rects(layout, (uint32_t)from, (uint32_t)to, rects, BAS_COUNT(rects));
  float scale = draw->surface->scale;
  for (int i = 0; i < BAS_MIN(count, BAS_COUNT(rects)); i++) {
    spfx_rect r = {origin.x + rects[i].x / scale, origin.y + rects[i].y / scale, rects[i].w / scale,
                   rects[i].h / scale};
    if (thickness > 0) {
      r.y += r.h - thickness;
      r.h = thickness;
    }
    spfx_ui_draw_rect(draw, r, color, 0, 0, color);
  }
}

void ui_line_paint(spfx_ui_draw *draw, const ui_node *node, const ui_line *line, const ui_line_view *view,
                   spfx_rect area, bool focused) {
  spfx_ui *ui = draw->ui;
  const txt_layout *layout = ui_plain_text(ui, draw->surface, node, view->text);
  spfx_vec2 origin = origin_of(draw->surface, layout, area, line->scroll);
  spfx_ui_color text = node->disabled ? SPFX_UI_C_TEXT_DISABLED : SPFX_UI_C_TEXT;
  spfx_color color =
      node->disabled ? ui_color(ui, text) : ui_ink(ui, ui_style_of(ui, node)->normal.text, SPFX_UI_C_TEXT);
  // Long text stops at the padding; the caret may stand just outside it.
  uint16_t outer[4];
  memcpy(outer, draw->clip, sizeof(outer));
  ui_clip(draw, area);
  if (focused)
    highlight(draw, layout, origin, view->select_from, view->select_to, 0, ui_color(ui, SPFX_UI_C_SELECTION));
  ui_draw_layout(draw, layout, origin, color);
  highlight(draw, layout, origin, view->under_from, view->under_to, 1, color);
  // While something is selected, the selection says where typing goes.
  if (focused && view->select_from == view->select_to && caret_shows(ui, line)) {
    spfx_rect c = caret_rect(draw->surface, layout, view);
    c.x += origin.x;
    c.y += origin.y;
    spfx_color accent = ui_color(ui, SPFX_UI_C_ACCENT);
    float reach = UI_CARET_W / 2 + UI_CARET_START;
    memcpy(draw->clip, outer, sizeof(outer));
    ui_clip(draw, (spfx_rect){area.x - reach, area.y, area.w + 2 * reach, area.h});
    spfx_ui_draw_rect(draw, c, accent, 0, 0, accent);
  }
}

// ---- The field ----

typedef struct ui_field {
  ui_line line;
  ui_line_view view;
  const char *placeholder; // In the build's arena.
  char *original;          // The value when the edit began.
  size_t original_len;
  bool editing, had_focus, no_drag;
  bool by_click; // Focused by the pointer, so Enter and Escape give the keys back.
  float kept;    // The width of a box that fits its text.
} ui_field;

static void drop_original(spfx_ui *ui, ui_field *f) {
  if (f->original) bas_free(ui->allocator, f->original, f->original_len + 1);
  f->original = NULL;
  f->original_len = 0;
}

static void field_drop(spfx_ui *ui, void *state) {
  ui_field *f = state;
  ui_line_free(ui, &f->line);
  drop_original(ui, f);
  BAS_DELETE(ui->allocator, f);
}

static spfx_rect field_area(const spfx_ui *ui, const ui_node *n) {
  float mark = 0;
  if (n->decl.box.icon) mark = spfx_ui_points(ui, SPFX_UI_N_MARK) + spfx_ui_points(ui, UI_XS);
  float left = (float)n->pad[UI_X][0] + mark, right = (float)n->pad[UI_X][1];
  return (spfx_rect){n->rect.x + left, n->rect.y, BAS_MAX(n->rect.w - left - right, 0.0f), n->rect.h};
}

static void field_placed(spfx_ui *ui, ui_surface *s, ui_node *n) {
  ui_field *f = n->widget;
  bool focused = s->focus == n->id && !ui_inert(n);
  ui_line_follow(ui, s, n, &f->line, &f->view, field_area(ui, n), focused);
}

static void field_paint(spfx_ui_draw *draw, const ui_node *n) {
  const ui_field *f = n->widget;
  spfx_ui *ui = draw->ui;
  spfx_rect area = field_area(ui, n);
  bool focused = draw->surface->focus == n->id && !ui_inert(n);
  spfx_color muted = ui_muted(ui, n);
  if ((n->decl.box.flags & SPFX_UI_MIXED) && !f->view.len) {
    float side = spfx_ui_points(ui, SPFX_UI_N_MARK);
    ui_draw_icon(draw, SPFX_UI_ICON_DASH, (spfx_rect){area.x, area.y + (area.h - side) / 2, side, side},
                 muted);
  } else if (f->placeholder && !f->view.len) {
    const txt_layout *layout = ui_cut_text(ui, draw->surface, n, f->placeholder, area.w);
    ui_draw_layout(draw, layout, origin_of(draw->surface, layout, area, 0), muted);
  }
  ui_line_paint(draw, n, &f->line, &f->view, area, focused);
}

// Copies the program's buffer into the line, or keeps the dash of a mixed value empty.
static void follow_buffer(spfx_ui *ui, ui_field *f, const char *buffer, size_t capacity, bool mixed) {
  size_t length = mixed ? 0 : strnlen(buffer, capacity);
  if (length >= capacity) length = txt_fit_bytes((spfx_str){buffer, length}, capacity - 1);
  if (f->line.text && f->line.len == length && f->line.max == capacity - 1 &&
      memcmp(f->line.text, buffer, length) == 0)
    return;
  ui_line_set(ui, &f->line, buffer, length, capacity - 1);
}

static void write_back(char *buffer, size_t capacity, const char *text, size_t length) {
  length = txt_fit_bytes((spfx_str){text, length}, capacity - 1);
  memcpy(buffer, text, length);
  buffer[length] = 0;
}

static void remember_original(spfx_ui *ui, ui_field *f, const char *buffer, size_t capacity) {
  drop_original(ui, f);
  f->original_len = strnlen(buffer, capacity - 1);
  f->original = bas_alloc(ui->allocator, f->original_len + 1);
  memcpy(f->original, buffer, f->original_len);
  f->original[f->original_len] = 0;
}

static void field_pointer(spfx_ui *ui, ui_surface *s, ui_node *n, ui_field *f, const spfx_ui_signal *signal) {
  if (!signal->pressed && !(signal->held && signal->dragging && !f->no_drag)) return;
  spfx_vec2 at = {n->rect.x + signal->pointer.x, n->rect.y + signal->pointer.y};
  if (signal->pressed && f->no_drag) return; // The press that selected everything keeps it.
  bool extend = !signal->pressed || (signal->mods & SPFX_UI_MOD_SHIFT);
  ui_line_pointer(ui, s, n, &f->line, field_area(ui, n), at, signal->pressed ? s->press_clicks : 1, extend);
}

uint32_t spfx_ui_field(spfx_ui *ui, const char *name, char *buffer, size_t capacity,
                       const spfx_ui_field_desc *desc) {
  static const spfx_ui_field_desc defaults = {0};
  if (!desc) desc = &defaults;
  spfx_ui_box box = desc->box;
  box.flags |= SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE | SPFX_UI_CLIP;
  box.text = NULL;
  bool fits = ui_fits_text(box.width);
  if (!fits) ui_default_size(&box.width, SPFX_UI_GROW, UI_CONTROL_MIN_W);
  ui_default_size(&box.height, SPFX_UI_TOKEN(CONTROL_H), 0);
  ui_node *n = ui_open(ui, &box, UI_W_FIELD, name);
  if (!n->id || !buffer || !capacity) {
    ui_close(ui);
    return 0;
  }
  ui_surface *s = ui->building;
  uint64_t row = ui_row_around(ui);
  if (row) n->decl.keys |= UI_KEYS_ROW;
  ui_field *f = ui_widget_state(ui, n, sizeof(*f), field_drop);
  bool disabled = ui_declared_disabled(ui), mixed = box.flags & SPFX_UI_MIXED;
  bool running = f->editing || f->line.composing;
  if (!running)
    follow_buffer(ui, f, buffer, capacity, mixed);
  else
    f->line.max = capacity - 1;
  spfx_ui_signal signal = ui_signal_of(s, n);
  if (signal.activated && s->released != n->id && !disabled) ui_focus_set(s, n->id); // Keys and tests.
  bool focused = s->focus == n->id && !disabled;
  if (focused && !f->had_focus) {
    f->line.typed_ns = ui->now_ns;
    f->no_drag = false;
    f->by_click = !s->focus_visible && s->pointer_inside && signal.pressed;
    if (s->focus_visible || desc->select_all_on_focus) {
      ui_line_select_all(&f->line);
      f->no_drag = signal.pressed;
    } else if (!signal.pressed) {
      f->line.caret = f->line.anchor = f->line.len;
    }
  }
  if (focused) field_pointer(ui, s, n, f, &signal);
  if (!signal.held && !signal.pressed) f->no_drag = false;

  const ui_event *ev = disabled ? NULL : ui_event_of(ui, n);
  unsigned did = ev ? ui_line_event(ui, s, n, &f->line, ev) : 0;
  bool leaving = !focused || (s->commit_edit && s->editing == n->id);
  if (leaving && ui_line_force(ui, s, &f->line)) did |= UI_LINE_CHANGED;

  uint32_t flags = 0;
  if ((did & UI_LINE_CHANGED) && !f->editing) {
    f->editing = true;
    remember_original(ui, f, buffer, capacity);
    flags |= SPFX_UI_EDIT_BEGAN;
  }
  if (did & UI_LINE_CHANGED) flags |= SPFX_UI_EDIT_CHANGED;
  if (f->editing) {
    bool cancel = did & UI_LINE_ESCAPE;
    bool commit = !cancel && ((did & UI_LINE_ENTER) || leaving);
    if (cancel) {
      write_back(buffer, capacity, f->original, f->original_len);
      follow_buffer(ui, f, buffer, capacity, false);
      flags |= SPFX_UI_EDIT_CANCELLED | SPFX_UI_EDIT_CHANGED;
    } else {
      write_back(buffer, capacity, f->line.text, f->line.len);
      if (commit) flags |= SPFX_UI_EDIT_COMMITTED;
    }
    if (cancel || commit) {
      f->editing = false;
      drop_original(ui, f);
      ui_line_forget(ui, &f->line);
    }
  }
  if (f->editing || f->line.composing)
    s->editing = n->id;
  else if (s->editing == n->id)
    s->editing = 0;

  bool pressed = ev && !ev->action; // Not a value set by a tool.
  if (pressed && (did & UI_LINE_ENTER)) flags |= SPFX_UI_EDIT_ENTERED;
  // In a row the keys go back to the row; a field that was clicked into gives them to whoever had them.
  if (focused && (row || f->by_click) && pressed && (did & (UI_LINE_ENTER | UI_LINE_ESCAPE))) {
    ui_focus_set(s, row);
    focused = false;
  }
  f->had_focus = focused;
  f->view = ui_line_look(ui, &f->line);
  f->placeholder = desc->placeholder ? bas_arena_strdup(ui->arena, bas_str(desc->placeholder)) : NULL;
  if (fits) {
    const char *shown = f->view.len || !f->placeholder ? f->view.text : f->placeholder;
    float icon = box.icon ? spfx_ui_points(ui, SPFX_UI_N_MARK) + spfx_ui_points(ui, UI_XS) : 0;
    ui_fit_width(ui, n, icon + ui_text_span(ui, s, n, shown) + UI_CARET_W, &f->kept,
                 f->editing || f->line.composing);
  }
  n->decl.value = f->view.text; // As shown, with what an input method is composing.
  n->decl.paint = field_paint;
  n->decl.placed = field_placed;
  n->decl.drags = true; // A finger selects.
  n->decl.actions |= 1u << SPFX_UI_ACT_SET_VALUE;
  if (focused) ui_line_blink(ui, &f->line);
  ui_close(ui);
  return flags;
}
