// Numbers and sliders: the two ways to change a value by dragging, with the same phases as a field. A number
// can also be typed, sums included.
#include "ui/widgets.h"

#include <stdio.h>
#include <stdlib.h>

#define NUMBER_TEXT_MAX 256 // What the sum reader takes.
#define DRAG_STEP       0.01
#define LINE_FROM       80.0f // Points. In a narrower box, the line for the range looks like a slip.
#define RANGE_POINTS    200.0 // Dragging this far crosses a range that has no step of its own.
#define SLIDER_STEPS    100.0 // Arrow presses from one end to the other.

// ---- Values ----

static double limit(double v, double min, double max) {
  if (min == 0 && max == 0) return v;
  if (max < min) return v;
  return v < min ? min : v > max ? max : v;
}

static double to_step(double v, double step) {
  double count = v / step;
  if (!(fabs(count) < 1e15)) return v;
  // Dividing by a whole number of steps per unit gives 1.23 where multiplying gives 1.2300000000000002.
  double per_unit = 1 / step;
  return fabs(per_unit - round(per_unit)) < 1e-9 ? round(count) / round(per_unit) : round(count) * step;
}

static void format_shown(char *out, size_t size, double v, int decimals) {
  if (v == 0) v = 0; // No minus zero.
  if (!(fabs(v) < 1e15)) {
    snprintf(out, size, "%.15g", v);
    return;
  }
  snprintf(out, size, "%.*f", decimals > 0 ? BAS_MIN(decimals, 12) : 3, v);
  if (decimals <= 0 && strchr(out, '.')) {
    size_t n = strlen(out);
    while (out[n - 1] == '0') out[--n] = 0;
    if (out[n - 1] == '.') out[--n] = 0;
  }
  if (strcmp(out, "-0") == 0) snprintf(out, size, "0");
}

// The shortest of two forms that reads back as the same value, so that Enter alone changes nothing.
static void format_full(char *out, size_t size, double v) {
  snprintf(out, size, "%.15g", v);
  if (strtod(out, NULL) != v) snprintf(out, size, "%.17g", v);
}

static double factor(uint8_t mods) {
  return mods & SPFX_UI_MOD_SHIFT ? 0.1 : mods & SPFX_UI_MOD_PRIMARY ? 10 : 1;
}

// ---- Number ----

typedef struct ui_number {
  ui_line line;
  ui_line_view view;
  bool typing, dragging, spent, invalid; // `spent`: this press has had its edit.
  bool editing;                          // BEGAN was reported and neither end yet.
  bool by_click;                         // Typing began with a click, so Enter gives the keys back.
  double original, current, raw;
  float drag_x;
  float kept;     // The width of a box that fits its text.
  char start[32]; // What typing began with.
  // For drawing.
  double min, max;
  char shown[48];
  const char *prefix, *unit;
} ui_number;

static void number_drop(spfx_ui *ui, void *state) {
  ui_number *d = state;
  ui_line_free(ui, &d->line);
  BAS_DELETE(ui->allocator, d);
}

// The points the value takes: its text, or the dash that stands for several values.
static float value_span(spfx_ui *ui, const ui_surface *s, const ui_node *n) {
  const ui_number *d = n->widget;
  if ((n->decl.box.flags & SPFX_UI_MIXED) && !d->typing) return spfx_ui_points(ui, SPFX_UI_N_MARK);
  return ui_text_span(ui, s, n, d->view.text) + (d->typing ? UI_CARET_W : 0);
}

// English writes 70% and 45° without a space, and 1.5 m with one.
static bool stands_close(const char *unit) {
  return !strcmp(unit, "%") || !strcmp(unit, "°");
}

static float unit_gap(const spfx_ui *ui, const char *unit) {
  return stands_close(unit) ? UI_SIGN_GAP : spfx_ui_points(ui, UI_XS);
}

// The room the prefix and the unit take, with their gap. A number must never look like another one, so when
// room lacks the unit goes first, then the prefix, and only then is the value cut, which shows.
void ui_number_sides(spfx_ui *ui, const ui_surface *s, const ui_node *n, float *before, float *after) {
  const ui_number *d = n->widget;
  float gap = spfx_ui_points(ui, UI_XS);
  float room = n->rect.w - (float)(n->pad[UI_X][0] + n->pad[UI_X][1]) + 0.5f / s->scale;
  float value = value_span(ui, s, n);
  *before = d->prefix && d->prefix[0] ? ui_text_span(ui, s, n, d->prefix) + gap : 0;
  *after = d->unit && d->unit[0] ? ui_text_span(ui, s, n, d->unit) + unit_gap(ui, d->unit) : 0;
  if (value + *before + *after > room) *after = 0;
  if (value + *before > room) *before = 0;
}

// Where the value shows: between the prefix and the unit.
static spfx_rect number_area(spfx_ui *ui, const ui_surface *s, const ui_node *n) {
  float before, after;
  ui_number_sides(ui, s, n, &before, &after);
  float left = (float)n->pad[UI_X][0] + before, right = (float)n->pad[UI_X][1] + after;
  return (spfx_rect){n->rect.x + left, n->rect.y, BAS_MAX(n->rect.w - left - right, 0.0f), n->rect.h};
}

static void number_placed(spfx_ui *ui, ui_surface *s, ui_node *n) {
  ui_number *d = n->widget;
  bool focused = s->focus == n->id && !ui_inert(n);
  if (d->typing || focused)
    ui_line_follow(ui, s, n, &d->line, &d->view, number_area(ui, s, n), focused);
  else
    d->line.scroll = 0;
}

static void draw_side(spfx_ui_draw *draw, const ui_node *n, const char *text, float x) {
  const txt_layout *layout = ui_plain_text(draw->ui, draw->surface, n, text);
  float scale = draw->surface->scale, height = txt_layout_size(layout).line_height / scale;
  spfx_vec2 at = {x, n->rect.y + (n->rect.h - height) / 2};
  ui_draw_layout(draw, layout, at, ui_muted(draw->ui, n));
}

static void number_paint(spfx_ui_draw *draw, const ui_node *n) {
  const ui_number *d = n->widget;
  spfx_ui *ui = draw->ui;
  const ui_surface *s = draw->surface;
  spfx_rect r = n->rect, area = number_area(ui, s, n);
  bool focused = s->focus == n->id && !ui_inert(n);
  bool mixed = n->decl.box.flags & SPFX_UI_MIXED;
  bool wide = r.w >= LINE_FROM;
  if (d->max > d->min && !mixed && (d->dragging || (wide && (s->hot == n->id || focused)))) {
    double t = limit((d->current - d->min) / (d->max - d->min), 0, 1);
    spfx_color accent = ui_color(ui, SPFX_UI_C_ACCENT);
    spfx_ui_draw_rect(draw, (spfx_rect){r.x, r.y + r.h - UI_ACCENT_LINE, r.w * (float)t, UI_ACCENT_LINE},
                      accent, 0, 0, accent);
  }
  if (d->invalid) {
    spfx_color danger = ui_color(ui, SPFX_UI_C_DANGER);
    spfx_ui_draw_rect(draw, r, (spfx_color){0}, ui_points(ui, ui_style_of(ui, n)->radius),
                      spfx_ui_points(ui, SPFX_UI_N_BORDER_W), danger);
  }
  float before, after;
  ui_number_sides(ui, s, n, &before, &after);
  if (before > 0) draw_side(draw, n, d->prefix, r.x + (float)n->pad[UI_X][0]);
  if (after > 0)
    draw_side(draw, n, d->unit, r.x + r.w - (float)n->pad[UI_X][1] - ui_text_span(ui, s, n, d->unit));
  if (d->typing) {
    ui_line_paint(draw, n, &d->line, &d->view, area, focused);
  } else if (mixed) {
    float side = spfx_ui_points(ui, SPFX_UI_N_MARK);
    ui_draw_icon(draw, SPFX_UI_ICON_DASH, (spfx_rect){area.x, area.y + (area.h - side) / 2, side, side},
                 ui_muted(ui, n));
  } else {
    const txt_layout *layout = ui_cut_text(ui, s, n, d->shown, area.w);
    float height = txt_layout_size(layout).line_height / s->scale;
    spfx_color color = n->disabled ? ui_color(ui, SPFX_UI_C_TEXT_DISABLED)
                                   : ui_ink(ui, ui_style_of(ui, n)->normal.text, SPFX_UI_C_TEXT);
    ui_draw_layout(draw, layout, (spfx_vec2){area.x, area.y + (area.h - height) / 2}, color);
  }
}

// One number during one build.
typedef struct number_call {
  spfx_ui *ui;
  ui_surface *s;
  ui_node *n;
  ui_number *d;
  const spfx_ui_number_desc *desc;
  double *value;
  double step; // Per point dragged or key press.
  bool mixed;
  uint64_t row; // The row of a list or tree around it, or 0.
  uint32_t flags;
} number_call;

// Writes a new value, beginning the edit with the first.
static void apply(number_call *c, double v) {
  v = limit(v, c->desc->min, c->desc->max);
  if (!c->d->editing) {
    if (v == *c->value && !c->mixed) return; // Where values differ, it is new for some of them.
    c->d->editing = true;
    c->d->original = *c->value;
    c->flags |= SPFX_UI_EDIT_BEGAN | SPFX_UI_EDIT_CHANGED;
  }
  if (v != c->d->current) c->flags |= SPFX_UI_EDIT_CHANGED;
  c->d->current = *c->value = v;
}

static void finish(number_call *c, bool commit) {
  ui_number *d = c->d;
  if (d->editing) {
    if (commit) {
      *c->value = d->current;
      c->flags |= SPFX_UI_EDIT_COMMITTED;
    } else {
      *c->value = d->current = d->original;
      c->flags |= SPFX_UI_EDIT_CANCELLED | SPFX_UI_EDIT_CHANGED;
    }
  }
  d->editing = d->typing = d->dragging = d->invalid = false;
  ui_line_forget(c->ui, &d->line);
}

static void nudge(number_call *c, double by) {
  double step = c->step * factor(c->s->routed.e.mods);
  double from = isfinite(*c->value) ? *c->value : 0;
  apply(c, to_step(from + by * step, step));
  if (c->d->editing) finish(c, true);
}

static void start_typing(number_call *c) {
  ui_number *d = c->d;
  if (d->typing) return;
  d->typing = true;
  d->invalid = false;
  d->current = d->original = *c->value;
  if (c->mixed)
    d->start[0] = 0;
  else
    format_full(d->start, sizeof(d->start), *c->value);
  ui_line_forget(c->ui, &d->line);
  ui_line_set(c->ui, &d->line, d->start, strlen(d->start), NUMBER_TEXT_MAX);
  ui_line_select_all(&d->line);
  d->line.typed_ns = c->ui->now_ns;
}

static bool touched(const ui_number *d) {
  return strcmp(d->line.text, d->start) != 0;
}

// Ends typing because of Enter or because the user went elsewhere. A sum that can't be read stays open for
// Enter and is undone when left.
static void end_typing(number_call *c, bool leaving) {
  ui_number *d = c->d;
  double v;
  bool reads = ui_expr_eval((spfx_str){d->line.text, d->line.len}, &v);
  if (touched(d) && !reads) {
    if (leaving)
      finish(c, false);
    else
      d->invalid = true;
    return;
  }
  // What typing began with stands there again, so nothing was typed. Where values differ that is nothing.
  bool typed = touched(d);
  if (typed) apply(c, v);
  finish(c, typed);
}

// In a row the keys go back to the row. Else someone who clicked in wants the next key to reach the game or
// the scene again.
static void let_go(number_call *c) {
  if ((c->row || c->d->by_click) && !c->d->typing && c->s->focus == c->n->id) ui_focus_set(c->s, c->row);
}

static void typed(number_call *c, const ui_event *ev) {
  ui_number *d = c->d;
  unsigned did = ui_line_event(c->ui, c->s, c->n, &d->line, ev);
  if (did & UI_LINE_CHANGED) {
    d->invalid = false;
    double v;
    if (ui_expr_eval((spfx_str){d->line.text, d->line.len}, &v)) apply(c, v);
  }
  if (did & UI_LINE_ESCAPE)
    finish(c, false);
  else if (did & UI_LINE_ENTER)
    end_typing(c, false);
  if (did & (UI_LINE_ESCAPE | UI_LINE_ENTER)) let_go(c);
}

// Copy, cut, paste and select all on a number that isn't being typed into. Copying leaves it so; the others
// open it, as Delete does.
static void clipboard_key(number_call *c, const ui_event *ev) {
  uint32_t key = ev->e.key;
  if (key == 'c') {
    char text[64];
    format_full(text, sizeof(text), *c->value);
    if (!c->mixed) ui_clipboard_write(c->ui, text);
  } else if (key == 'v') {
    ui_clipboard_read(c->ui, c->s); // What it reads arrives as a paste.
  } else {
    c->d->by_click = false;
    start_typing(c); // With everything selected.
    if (key == 'x') typed(c, ev);
  }
}

// The pad and the arrows leave a number sideways or up and down, whichever they don't use to change it.
static bool moves_away(number_call *c, const spfx_ui_event *e) {
  if (e->type == SPFX_UI_EVENT_NAV) {
    if (e->nav != SPFX_UI_NAV_UP && e->nav != SPFX_UI_NAV_DOWN) return false;
    ui_focus_move(c->s, (spfx_ui_nav)e->nav);
    return true;
  }
  if (c->d->typing || (e->key != SPFX_UI_KEY_LEFT && e->key != SPFX_UI_KEY_RIGHT)) return false;
  ui_focus_move(c->s, e->key == SPFX_UI_KEY_LEFT ? SPFX_UI_NAV_LEFT : SPFX_UI_NAV_RIGHT);
  return true;
}

static void number_event(number_call *c, const ui_event *ev) {
  ui_number *d = c->d;
  const spfx_ui_event *e = &ev->e;
  if (ev->action) {
    double v;
    if (ev->action == SPFX_UI_ACT_INCREMENT || ev->action == SPFX_UI_ACT_DECREMENT) {
      if (d->typing) end_typing(c, true);
      nudge(c, ev->action == SPFX_UI_ACT_INCREMENT ? 1 : -1);
    } else if (ev->action == SPFX_UI_ACT_SET_VALUE && ui_expr_eval(bas_str(e->text), &v)) {
      apply(c, v);
      finish(c, true);
    }
    return;
  }
  bool pressed = e->type == SPFX_UI_EVENT_KEY_DOWN, pad = e->type == SPFX_UI_EVENT_NAV;
  if (d->dragging) {
    if ((pressed && e->key == SPFX_UI_KEY_ESCAPE) || (pad && e->nav == SPFX_UI_NAV_CANCEL)) {
      finish(c, false);
      d->spent = true;
      ui_pointer_lock(c->ui, c->s, false);
    }
    return;
  }
  if ((pressed || pad) && moves_away(c, e)) return;
  if (d->typing) {
    typed(c, ev);
    return;
  }
  if (c->row && ((pressed && e->key == SPFX_UI_KEY_ESCAPE) || (pad && e->nav == SPFX_UI_NAV_CANCEL))) {
    let_go(c);
  } else if (pressed && (e->mods & SPFX_UI_MOD_PRIMARY) &&
             (e->key == 'c' || e->key == 'x' || e->key == 'v' || e->key == 'a')) {
    clipboard_key(c, ev);
  } else if (pressed && (e->key == SPFX_UI_KEY_UP || e->key == SPFX_UI_KEY_DOWN)) {
    nudge(c, e->key == SPFX_UI_KEY_UP ? 1 : -1);
  } else if (pad && (e->nav == SPFX_UI_NAV_LEFT || e->nav == SPFX_UI_NAV_RIGHT)) {
    nudge(c, e->nav == SPFX_UI_NAV_RIGHT ? 1 : -1);
  } else if ((pressed && e->key == SPFX_UI_KEY_ENTER) || (pad && e->nav == SPFX_UI_NAV_ACCEPT)) {
    d->by_click = false;
    start_typing(c);
  } else if (pressed && (e->key == SPFX_UI_KEY_BACKSPACE || e->key == SPFX_UI_KEY_DELETE)) {
    d->by_click = false;
    start_typing(c);
    typed(c, ev);
  } else if (e->type == SPFX_UI_EVENT_TEXT || e->type == SPFX_UI_EVENT_PASTE ||
             e->type == SPFX_UI_EVENT_COMPOSITION) {
    // Typing over a number replaces it.
    if (e->text && e->text[0]) {
      d->by_click = false;
      start_typing(c);
      typed(c, ev);
    }
  }
}

static void number_drag(number_call *c, const spfx_ui_signal *signal) {
  ui_number *d = c->d;
  if (!signal->held) d->spent = false;
  if (signal->held && signal->dragging && !d->dragging && !d->typing && !d->spent) {
    d->dragging = true;
    d->editing = true;
    d->original = d->current = *c->value;
    d->raw = isfinite(*c->value) ? *c->value : 0;
    // What it took to start the drag moves nothing, so that the first step is as small as any other.
    float slop = c->s->touch ? UI_SLOP_TOUCH : UI_SLOP_MOUSE;
    d->drag_x = copysignf(BAS_MIN(fabsf(signal->drag.x), slop), signal->drag.x);
    c->flags |= SPFX_UI_EDIT_BEGAN;
    ui_pointer_lock(c->ui, c->s, true);
  }
  if (!d->dragging) return;
  float moved = signal->drag.x - d->drag_x;
  d->drag_x = signal->drag.x;
  if (moved != 0) {
    double step = c->step * factor(c->s->mods);
    // The limit holds the unrounded value too, so that turning back answers at once.
    d->raw = limit(d->raw + (double)moved * step, c->desc->min, c->desc->max);
    apply(c, to_step(d->raw, step));
  }
  if (!signal->held) {
    finish(c, true);
    d->spent = false;
  }
}

uint32_t spfx_ui_number(spfx_ui *ui, const char *name, double *value, const spfx_ui_number_desc *desc) {
  static const spfx_ui_number_desc defaults = {0};
  if (!desc) desc = &defaults;
  spfx_ui_box box = desc->box;
  box.flags |= SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE | SPFX_UI_CLIP | SPFX_UI_TABULAR;
  box.text = NULL;
  bool fits = ui_fits_text(box.width);
  if (!fits) ui_default_size(&box.width, SPFX_UI_GROW, UI_CONTROL_MIN_W);
  ui_default_size(&box.height, SPFX_UI_TOKEN(CONTROL_H), 0);
  ui_node *n = ui_open(ui, &box, UI_W_NUMBER, name);
  if (!n->id || !value) {
    ui_close(ui);
    return 0;
  }
  ui_number *d = ui_widget_state(ui, n, sizeof(*d), number_drop);
  double range = desc->max > desc->min ? desc->max - desc->min : 0;
  number_call c = {
      .ui = ui,
      .s = ui->building,
      .n = n,
      .d = d,
      .desc = desc,
      .value = value,
      .step = desc->step > 0 ? desc->step
              : range > 0    ? range / RANGE_POINTS
                             : DRAG_STEP,
      .mixed = box.flags & SPFX_UI_MIXED,
      .row = ui_row_around(ui),
  };
  ui_surface *s = c.s;
  bool disabled = ui_declared_disabled(ui);
  if (!d->editing && !d->typing) d->current = *value;
  spfx_ui_signal signal = ui_signal_of(s, n);
  if (signal.activated && !disabled && !d->dragging && !d->spent) {
    // A click or a test: type into it.
    if (!d->typing) d->by_click = s->released == n->id && s->focus != n->id;
    if (s->focus != n->id) {
      ui_focus_set(s, n->id);
      s->editing = n->id;
    }
    start_typing(&c);
  }
  bool focused = s->focus == n->id && !disabled;
  if (d->typing && focused && (signal.pressed || (signal.held && signal.dragging))) {
    spfx_vec2 at = {n->rect.x + signal.pointer.x, n->rect.y + signal.pointer.y};
    bool extend = !signal.pressed || (signal.mods & SPFX_UI_MOD_SHIFT);
    ui_line_pointer(ui, s, n, &d->line, number_area(ui, s, n), at, signal.pressed ? s->press_clicks : 1,
                    extend);
  }
  if (!disabled) number_drag(&c, &signal);
  const ui_event *ev = disabled ? NULL : ui_event_of(ui, n);
  if (ev) number_event(&c, ev);

  bool leaving = disabled || (s->commit_edit && s->editing == n->id) || (d->typing && s->focus != n->id);
  if (leaving && d->typing) {
    ui_line_force(ui, s, &d->line);
    end_typing(&c, true);
  } else if (leaving && d->dragging) {
    finish(&c, true);
    d->spent = true;
    ui_pointer_lock(ui, s, false);
  }
  // While it is edited the widget's own value wins over outside writes.
  if (d->editing)
    *value = d->current;
  else
    d->current = *value;
  if (d->editing || d->typing)
    s->editing = n->id;
  else if (s->editing == n->id)
    s->editing = 0;

  d->min = desc->min;
  d->max = desc->max;
  d->prefix = desc->prefix ? bas_arena_strdup(ui->arena, bas_str(desc->prefix)) : NULL;
  d->unit = desc->unit ? bas_arena_strdup(ui->arena, bas_str(desc->unit)) : NULL;
  format_shown(d->shown, sizeof(d->shown), *value, desc->decimals);
  if (d->typing) {
    d->view = ui_line_look(ui, &d->line);
    n->decl.value = d->view.text;
    n->decl.cursor = SPFX_UI_CURSOR_TEXT;
  } else {
    d->view = (ui_line_view){.text = d->shown, .len = strlen(d->shown), .caret = strlen(d->shown)};
    if (!(box.flags & SPFX_UI_MIXED))
      n->decl.value =
          d->unit ? bas_arena_printf(ui->arena, "%s%s%s", d->shown, stands_close(d->unit) ? "" : " ", d->unit)
                  : bas_arena_strdup(ui->arena, bas_str(d->shown));
  }
  float digits = c.mixed && !d->typing ? spfx_ui_points(ui, SPFX_UI_N_MARK)
                                       : ui_text_span(ui, s, n, d->view.text) + UI_CARET_W;
  if (fits) {
    float gap = spfx_ui_points(ui, UI_XS);
    float before = ui_text_span(ui, s, n, d->prefix), after = ui_text_span(ui, s, n, d->unit);
    digits += (before > 0 ? before + gap : 0) + (after > 0 ? after + unit_gap(ui, d->unit) : 0);
    ui_fit_width(ui, n, digits, &d->kept, d->editing || d->typing);
  } else {
    // It keeps room for its own digits, and while it is edited it doesn't give any up.
    d->kept = d->editing || d->typing ? BAS_MAX(d->kept, digits) : digits;
    ui_keep_room(ui, n, d->kept);
  }
  n->decl.keys = UI_KEYS_TEXT | UI_KEYS_X | UI_KEYS_Y | (c.row ? UI_KEYS_ROW : 0);
  n->decl.actions |= 1u << SPFX_UI_ACT_SET_VALUE | 1u << SPFX_UI_ACT_INCREMENT | 1u << SPFX_UI_ACT_DECREMENT;
  n->decl.paint = number_paint;
  n->decl.placed = number_placed;
  n->decl.no_click_focus = true;
  n->decl.cancels = d->dragging;
  if (d->typing && s->focus == n->id) ui_line_blink(ui, &d->line);
  ui_close(ui);
  return c.flags;
}

// ---- Slider ----

typedef struct ui_slider {
  bool dragging, spent; // Held, and done with until it is let go.
  bool editing;         // The hold has changed the value.
  float grab;           // Where on the handle it was taken, from the handle's middle.
  double original, current;
  float fraction;
  bool mixed;
} ui_slider;

static void slider_drop(spfx_ui *ui, void *state) {
  BAS_DELETE(ui->allocator, (ui_slider *)state);
}

bool ui_slider_handle(const spfx_ui *ui, const ui_node *node, spfx_rect *out) {
  if (node->widget_free != slider_drop) return false;
  const ui_slider *d = node->widget;
  if (d->mixed) return false;
  spfx_rect r = node->rect;
  float side = BAS_MIN(spfx_ui_points(ui, SPFX_UI_N_MARK), r.h), travel = BAS_MAX(r.w - side, 0.0f);
  *out = (spfx_rect){r.x + travel * d->fraction, r.y + (r.h - side) / 2, side, side};
  return true;
}

static void slider_paint(spfx_ui_draw *draw, const ui_node *n) {
  spfx_ui *ui = draw->ui;
  spfx_rect r = n->rect, handle;
  bool outlined = ui->scheme->prefs.high_contrast, has_handle = ui_slider_handle(ui, n, &handle);
  float middle = r.y + r.h / 2;
  spfx_color filled = ui_color(ui, n->disabled ? SPFX_UI_C_TEXT_DISABLED
                                   : outlined  ? SPFX_UI_C_ACCENT_FILL
                                               : SPFX_UI_C_ACCENT);
  ui_draw_track(draw, (spfx_rect){r.x, middle - UI_TRACK_H / 2, r.w, UI_TRACK_H},
                has_handle ? handle.x + handle.w / 2 - r.x : 0, ui_color(ui, SPFX_UI_C_BORDER), filled,
                outlined);
  if (!has_handle) {
    float side = BAS_MIN(spfx_ui_points(ui, SPFX_UI_N_MARK), r.h);
    ui_draw_icon(draw, SPFX_UI_ICON_DASH, (spfx_rect){r.x + (r.w - side) / 2, middle - side / 2, side, side},
                 ui_muted(ui, n));
    return;
  }
  bool held = draw->surface->active == n->id;
  spfx_color accent = ui_color(ui, n->disabled ? SPFX_UI_C_TEXT_DISABLED : SPFX_UI_C_ACCENT);
  spfx_ui_draw_rect(draw, handle, ui_color(ui, SPFX_UI_C_ON_ACCENT), handle.w / 2, 1,
                    held ? accent : ui_color(ui, SPFX_UI_C_BORDER_FIELD));
}

typedef struct slider_call {
  ui_slider *d;
  double *value;
  double min, max;
  bool mixed;
  uint32_t flags;
} slider_call;

static void slide_to(slider_call *c, double v) {
  v = c->max > c->min ? limit(v, c->min, c->max) : c->min;
  if (v != *c->value || (c->mixed && !c->d->editing)) c->flags |= SPFX_UI_EDIT_CHANGED;
  c->d->current = *c->value = v;
}

// A key or a test: a whole edit at once.
static void slide_once(slider_call *c, double v) {
  slide_to(c, v);
  if (c->flags & SPFX_UI_EDIT_CHANGED) c->flags |= SPFX_UI_EDIT_BEGAN | SPFX_UI_EDIT_COMMITTED;
}

static void slider_key(slider_call *c, const ui_event *ev) {
  const spfx_ui_event *e = &ev->e;
  double step = (c->max - c->min) / SLIDER_STEPS, at = *c->value;
  if (e->mods & SPFX_UI_MOD_SHIFT) step /= 10;
  if (ev->action) {
    double v;
    if (ev->action == SPFX_UI_ACT_INCREMENT) slide_once(c, at + step);
    if (ev->action == SPFX_UI_ACT_DECREMENT) slide_once(c, at - step);
    if (ev->action == SPFX_UI_ACT_SET_VALUE && ui_expr_eval(bas_str(e->text), &v)) slide_once(c, v);
    return;
  }
  uint32_t key = e->type == SPFX_UI_EVENT_KEY_DOWN ? e->key : 0;
  uint8_t nav = e->type == SPFX_UI_EVENT_NAV ? e->nav : 0;
  if (key == SPFX_UI_KEY_LEFT || nav == SPFX_UI_NAV_LEFT) slide_once(c, at - step);
  if (key == SPFX_UI_KEY_RIGHT || nav == SPFX_UI_NAV_RIGHT) slide_once(c, at + step);
  if (key == SPFX_UI_KEY_PAGE_DOWN) slide_once(c, at - step * 10);
  if (key == SPFX_UI_KEY_PAGE_UP) slide_once(c, at + step * 10);
  if (key == SPFX_UI_KEY_HOME) slide_once(c, c->min);
  if (key == SPFX_UI_KEY_END) slide_once(c, c->max);
}

uint32_t spfx_ui_slider(spfx_ui *ui, const char *name, double *value, double min, double max,
                        const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.flags |= SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE;
  box.text = NULL;
  ui_default_size(&box.width, SPFX_UI_GROW, UI_CONTROL_MIN_W);
  ui_default_size(&box.height, SPFX_UI_TOKEN(CONTROL_H), 0);
  ui_node *n = ui_open(ui, &box, UI_W_SLIDER, name);
  if (!n->id || !value) {
    ui_close(ui);
    return 0;
  }
  ui_surface *s = ui->building;
  ui_slider *d = ui_widget_state(ui, n, sizeof(*d), slider_drop);
  slider_call c = {.d = d, .value = value, .min = min, .max = max, .mixed = box.flags & SPFX_UI_MIXED};
  bool disabled = ui_declared_disabled(ui);
  spfx_ui_signal signal = ui_signal_of(s, n);
  if (d->editing) *value = d->current;
  if (!signal.held) d->spent = false;
  if (!disabled && signal.pressed && !d->spent) {
    d->dragging = true;
    d->editing = false;
    spfx_rect handle;
    d->grab = 0; // On the track, the handle jumps to the pointer.
    if (ui_slider_handle(ui, n, &handle)) {
      float off = signal.pointer.x - (handle.x + handle.w / 2 - n->rect.x);
      if (fabsf(off) <= handle.w / 2) d->grab = off;
    }
  }
  const ui_event *ev = disabled ? NULL : ui_event_of(ui, n);
  bool done = false, cancelled = false;
  if (d->dragging) {
    float side = BAS_MIN(spfx_ui_points(ui, SPFX_UI_N_MARK), n->rect.h), travel = n->rect.w - side;
    bool moved = (signal.pressed && !(fabsf(d->grab) > 0)) || signal.dragging;
    if (moved && travel > 0 && max > min) {
      double before = *value, at = (double)((signal.pointer.x - d->grab - side / 2) / travel);
      slide_to(&c, min + (max - min) * limit(at, 0, 1));
      if (!d->editing && (c.flags & SPFX_UI_EDIT_CHANGED)) {
        d->editing = true;
        d->original = before;
        c.flags |= SPFX_UI_EDIT_BEGAN;
      }
    }
    cancelled = ev && ((ev->e.type == SPFX_UI_EVENT_KEY_DOWN && ev->e.key == SPFX_UI_KEY_ESCAPE) ||
                       (ev->e.type == SPFX_UI_EVENT_NAV && ev->e.nav == SPFX_UI_NAV_CANCEL));
    done = !signal.held || disabled || (s->commit_edit && s->editing == n->id);
  } else if (ev) {
    slider_key(&c, ev);
  }
  if (cancelled) {
    if (d->editing) {
      *value = d->original;
      c.flags |= SPFX_UI_EDIT_CANCELLED | SPFX_UI_EDIT_CHANGED;
    }
    d->spent = true;
  } else if (done) {
    if (d->editing) c.flags |= SPFX_UI_EDIT_COMMITTED;
    d->spent = signal.held;
  }
  if (d->dragging && (done || cancelled)) {
    d->dragging = d->editing = false;
    if (s->editing == n->id) s->editing = 0;
    s->dirty = true;
  }
  if (d->dragging) s->editing = n->id; // Also before it moves, so that Escape comes here.

  d->mixed = box.flags & SPFX_UI_MIXED;
  d->fraction = max > min ? (float)limit((*value - min) / (max - min), 0, 1) : 0;
  char shown[48];
  format_shown(shown, sizeof(shown), *value, 0);
  if (!d->mixed) n->decl.value = bas_arena_strdup(ui->arena, bas_str(shown));
  n->decl.keys = UI_KEYS_X | UI_KEYS_PAGES;
  n->decl.no_click_focus = true;
  n->decl.cancels = d->dragging;
  n->decl.actions |= 1u << SPFX_UI_ACT_SET_VALUE | 1u << SPFX_UI_ACT_INCREMENT | 1u << SPFX_UI_ACT_DECREMENT;
  n->decl.paint = slider_paint;
  ui_close(ui);
  return c.flags;
}
