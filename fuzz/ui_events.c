// Any order of input, time and changes to the screen. Input comes from devices, remote control and other
// programs' clipboards, so nothing it does may break the tree or lose count of presses.
#include "ui/internal.h"

#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

enum { // What the input can switch in the program behind the screen.
  LEAVE_OUT_LIST = 1,
  LEAVE_OUT_FIELD = 2,
  LEAVE_OUT_POPUP = 4,
  MODAL = 8,
  REORDER = 16,
  DISABLE = 32,
  FADE = 64,
  LOCK = 128
};

typedef struct program {
  const uint8_t *data;
  size_t size, at;
  int64_t live_bytes;
  uint8_t state;
  bool open_popup;
  int presses, clicks; // Told to boxes.
} program;

static uint8_t next(program *p) {
  return p->at < p->size ? p->data[p->at++] : 0;
}

static float next_float(program *p) { // Any bits at all, NaN and infinity included.
  uint8_t bytes[4] = {next(p), next(p), next(p), next(p)};
  float v;
  memcpy(&v, bytes, sizeof(v));
  return v;
}

static const char *next_text(program *p, char out[256]) {
  size_t length = next(p);
  if (length > p->size - p->at) length = p->size - p->at;
  if (length) memcpy(out, p->data + p->at, length);
  out[length] = 0;
  p->at += length;
  return out;
}

static void *count_memory(void *user, void *ptr, size_t old_size, size_t new_size) {
  program *p = user;
  p->live_bytes += (int64_t)new_size - (int64_t)(ptr ? old_size : 0);
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  return heap.fn(heap.user, ptr, old_size, new_size);
}

static void ignore(void *user, const spfx_diag *diag) {
  (void)user;
  if (!diag->message || !diag->message[0]) abort();
}

#define BOX(...) (&(spfx_ui_box){__VA_ARGS__})

// ---- The screen ----

static spfx_ui_signal add(spfx_ui *ui, program *p, ui_widget widget, const spfx_ui_box *box) {
  ui_node *n = ui_open(ui, box, widget, box->id);
  ui_surface *s = ui->building;
  spfx_ui_signal signal = ui_signal_of(s, n);
  const ui_event *ev = ui_event_of(ui, n);
  p->presses += signal.pressed;
  p->clicks += signal.activated;
  n->decl.context_menu = widget == UI_W_ROW;
  n->decl.actions = 0xffff;
  if (widget == UI_W_SPLITTER) {
    n->decl.grab = 4;
    n->decl.drags = n->decl.no_click_focus = n->decl.cancels = true;
    if (signal.pressed) s->editing = n->id;
    if (signal.pressed && (p->state & LOCK)) ui_pointer_lock(ui, s, true);
    if (s->editing == n->id && (!signal.held || ev)) s->editing = 0;
  }
  if (widget == UI_W_FIELD) {
    if (ev && ev->e.type == SPFX_UI_EVENT_TEXT) s->editing = n->id;
    if (s->editing == n->id && (s->commit_edit || (ev && ev->e.key == SPFX_UI_KEY_ESCAPE))) s->editing = 0;
    if (ev && ev->e.key == 'v') ui_clipboard_read(ui, s);
    if (ev && ev->e.text) ui_clipboard_write(ui, ev->e.text);
    if (signal.focused) ui_text_input(ui, s, &n->rect);
  }
  int *count = spfx_ui_state(ui, (spfx_ui_id){n->id}, sizeof(int)); // Memory that must outlive the build.
  if (count) ++*count;
  ui_close(ui);
  return signal;
}

static void add_list(spfx_ui *ui, program *p) {
  double row = ui_row_height(ui, ui->building, SPFX_UI_TOKEN(ROW_H));
  ui_node *n = ui_open(ui,
                       BOX(.id = "list", .width = SPFX_UI_PT(100), .height = SPFX_UI_PT(80),
                           .flags = SPFX_UI_SCROLL_Y | SPFX_UI_SCROLL_X | SPFX_UI_FOCUSABLE),
                       UI_W_LIST, NULL);
  double from = floor(n->scroll[UI_Y] / row), to = BAS_MIN(from + ceil(80 / row) + 2, 1e7);
  n->decl.extent = row * 1e7;
  n->decl.covered_from = from * row;
  n->decl.covered_to = to * row;
  for (double i = from; i < to; i++) {
    ui_node *r =
        ui_open(ui,
                BOX(.key = (uint64_t)i + 1, .width = SPFX_UI_PT(150), .height = SPFX_UI_PT((float)row),
                    .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE),
                UI_W_ROW, NULL);
    r->decl.no_tab = r->decl.placed_at = true;
    r->decl.at = i * row;
    add(ui, p, UI_W_BUTTON,
        BOX(.id = "more", .width = SPFX_UI_PT(20), .height = SPFX_UI_GROW, .flags = SPFX_UI_CLICKABLE));
    ui_close(ui);
  }
  ui_close(ui);
}

#define ACTS (SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE)

static void build(spfx_ui *ui, void *user) {
  program *p = user;
  uint8_t state = p->state;
  ui_open(ui,
          BOX(.id = "side", .width = SPFX_UI_PT(120), .height = SPFX_UI_PERCENT(90),
              .style = SPFX_UI_STYLE_PANEL, .flags = SPFX_UI_SCROLL_Y | SPFX_UI_FOCUS_SCOPE,
              .fade = state & FADE ? 1.0f : 0.0f),
          UI_W_BOX, NULL);
  for (int i = 0; i < 3; i++) {
    static const char *const names[] = {"one", "two", "three"};
    add(ui, p, UI_W_BUTTON,
        BOX(.key = (uint64_t)(state & REORDER ? 3 - i : i + 1), .text = names[i], .tip = "What it does",
            .flags = ACTS | (i == 1 && (state & DISABLE) ? SPFX_UI_DISABLED : 0)));
  }
  if (!(state & LEAVE_OUT_FIELD))
    add(ui, p, UI_W_FIELD, BOX(.id = "field", .width = SPFX_UI_PT(80), .text = "words", .flags = ACTS));
  if (!(state & LEAVE_OUT_LIST)) add_list(ui, p);
  add(ui, p, UI_W_LABEL, BOX(.text = "A longer text that has to wrap somewhere", .flags = SPFX_UI_WRAP));
  ui_close(ui);
  add(ui, p, UI_W_SPLITTER,
      BOX(.id = "split", .offset = {120, 0}, .width = SPFX_UI_PT(1), .height = SPFX_UI_GROW,
          .flags = SPFX_UI_CLICKABLE));
  uint64_t menu = ui_popup_id(ui, "menu");
  if (add(ui, p, UI_W_BUTTON, BOX(.id = "menu", .anchor = SPFX_UI_TOP_RIGHT, .text = "Menu", .flags = ACTS))
          .activated ||
      spfx_ui_shortcut(ui, SPFX_UI_MOD_PRIMARY, 'm') || p->open_popup)
    ui_popup_push(ui, ui->building, menu, state & MODAL);
  p->open_popup = false;
  if (ui_popup_index(ui->building, menu) < 0 || (state & LEAVE_OUT_POPUP)) return;
  ui_node *n = ui_open(ui, BOX(.id = "menu", .flags = state & MODAL ? SPFX_UI_MODAL : 0), UI_W_POPUP, "menu");
  n->decl.place = state & 3;
  n->decl.anchor = (spfx_rect){150, 20, 30, 20};
  add(ui, p, UI_W_MENU_ITEM, BOX(.text = "Open", .flags = ACTS));
  if (add(ui, p, UI_W_MENU_ITEM, BOX(.text = "Close", .flags = ACTS)).activated)
    ui_popup_pop_to(ui->building, 0);
  ui_close(ui);
}

// ---- What it does ----

static uint32_t next_key(program *p) {
  static const uint32_t keys[] = {SPFX_UI_KEY_TAB,
                                  SPFX_UI_KEY_ESCAPE,
                                  SPFX_UI_KEY_ENTER,
                                  ' ',
                                  SPFX_UI_KEY_LEFT,
                                  SPFX_UI_KEY_RIGHT,
                                  SPFX_UI_KEY_UP,
                                  SPFX_UI_KEY_DOWN,
                                  SPFX_UI_KEY_HOME,
                                  SPFX_UI_KEY_END,
                                  SPFX_UI_KEY_PAGE_DOWN,
                                  SPFX_UI_KEY_MENU,
                                  'm',
                                  'v',
                                  'z',
                                  0xffffffff};
  return keys[next(p) % BAS_COUNT(keys)];
}

static bool next_event(program *p, char text[256], spfx_ui_event *out) {
  uint8_t kind = next(p);
  *out = (spfx_ui_event){0};
  switch (kind % 8) {
  case 0:
  case 1:
  case 2: {
    uint8_t how = next(p);
    out->type = (uint8_t)(SPFX_UI_EVENT_POINTER_MOVE + kind % 8);
    out->button = how & 3;
    out->touch = how & 4;
    out->clicks = how >> 6;
    out->mods = how >> 3 & 7;
    out->x = next(p);
    out->y = next(p);
    return true;
  }
  case 3:
    out->type = SPFX_UI_EVENT_SCROLL;
    out->x = next(p);
    out->y = next(p);
    out->dx = (float)(int8_t)next(p) / 8;
    out->dy = (float)(int8_t)next(p) / 8;
    return true;
  case 4:
    out->type = kind & 8 ? SPFX_UI_EVENT_KEY_UP : SPFX_UI_EVENT_KEY_DOWN;
    out->repeat = kind & 16;
    out->mods = next(p);
    out->key = next_key(p);
    return true;
  case 5:
    out->type = (uint8_t)(SPFX_UI_EVENT_TEXT + next(p) % 3);
    out->text = next_text(p, text);
    return true;
  case 6:
    out->type = SPFX_UI_EVENT_NAV;
    out->nav = next(p) % 12;
    return true;
  default: // Anything whatever.
    out->type = next(p);
    out->button = next(p);
    out->nav = next(p);
    out->mods = next(p);
    out->key = (uint32_t)next(p) << 24 | next(p);
    out->x = next_float(p);
    out->y = next_float(p);
    out->dx = next_float(p);
    out->dy = next_float(p);
    return true;
  }
}

static void check(const ui_surface *s) {
  if (!s->order.count) return;
  if (s->popup_count < 0 || s->popup_count > UI_MAX_POPUPS || s->event_head > s->events.count) abort();
  if (s->focus && !ui_node_by_id(s, s->focus)) abort();
  if (s->editing && !ui_node_by_id(s, s->editing)) abort();
  for (int i = 0; i < s->order.count; i++) {
    const ui_node *n = ui_at(s, s->order.items[i]);
    if (n->order != (uint32_t)i || n->end <= n->order || n->end > (uint32_t)s->order.count) abort();
    if (!isfinite(n->rect.x + n->rect.y + n->rect.w + n->rect.h) || n->rect.w < 0 || n->rect.h < 0) abort();
    for (int axis = 0; axis < 2; axis++)
      if (!(n->scroll[axis] >= 0) || n->scroll[axis] > ui_scroll_max(n, axis) + 0.001) abort();
  }
}

static void change(spfx_ui *ui, spfx_ui_surface surface, program *p) {
  uint8_t what = next(p), value = next(p);
  if (what % 4 == 0) {
    p->state = value;
  } else if (what % 4 == 1) {
    p->open_popup = true;
  } else if (what % 4 == 2) {
    spfx_ui_set_prefs(ui, &(spfx_ui_prefs){.density = (spfx_ui_density)(value & 3),
                                           .reduced_motion = value & 4,
                                           .text_scale = (float)(value >> 5) / 2,
                                           .zoom = (float)(value >> 3 & 3)});
  } else {
    const spfx_ui_prefs own = {
        .density = (spfx_ui_density)(value & 3), .text_scale = 1.5f, .zoom = (float)(value >> 6)};
    spfx_ui_surface_set(ui, surface,
                        &(spfx_ui_surface_desc){.width = (float)value * 2,
                                                .height = (float)next(p),
                                                .scale = (float)(value & 7) / 2,
                                                .on_demand = value & 8,
                                                .prefs = value & 16 ? &own : NULL});
  }
  spfx_ui_invalidate(ui, surface);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  program p = {.data = data, .size = BAS_MIN(size, 4096)};
  spfx_ui *ui = spfx_ui_create(&(spfx_ui_desc){.allocator = {count_memory, &p},
                                               .diag = {ignore, &p},
                                               .bundled_fonts_only = true,
                                               .audit_redraw = true});
  if (!ui) abort();
  spfx_ui_surface surface = spfx_ui_surface_create(
      ui, &(spfx_ui_surface_desc){
              .width = 256, .height = 200, .on_demand = next(&p) & 1, .build = build, .user = &p});
  uint64_t now = 1;
  bool taken[3] = {false}; // How the last press of each button was answered.
  int downs = 0, triggers = 0;
  char text[256];
  spfx_ui_update(ui, now);
  while (p.at < p.size) {
    ui_surface *s = ui_surface_of(ui, surface);
    uint8_t op = next(&p);
    spfx_ui_event e;
    if (op < 160) {
      if (!next_event(&p, text, &e)) continue;
      bool answer = spfx_ui_feed(ui, surface, &e);
      triggers++;
      if (e.type == SPFX_UI_EVENT_POINTER_DOWN && e.button < 3) {
        taken[e.button] = answer;
        downs++;
      } else if (e.type == SPFX_UI_EVENT_POINTER_UP && e.button < 3) {
        if (answer != taken[e.button]) abort(); // A game would miss a release or see a stray one.
        taken[e.button] = false;
      }
    } else if (op < 220) {
      uint8_t step = next(&p);
      now += step == 255 ? 3000000000ull : (uint64_t)step * 1000000;
      spfx_ui_update(ui, now);
      check(s);
    } else if (op < 235) {
      change(ui, surface, &p);
    } else if (op < 248) {
      uint8_t place = next(&p), action = next(&p);
      uint64_t id = place < s->order.count ? ui_at(s, s->order.items[place])->id : place;
      triggers += spfx_ui_perform(ui, surface, (spfx_ui_id){id}, (spfx_ui_action)action, next_text(&p, text));
    } else {
      spfx_ui_id id = spfx_ui_find(ui, surface, next_text(&p, text));
      if (id.id && !ui_node_by_id(s, id.id)) abort();
    }
  }
  spfx_ui_update(ui, now + 1000000);
  check(ui_surface_of(ui, surface));
  // Nothing may be told twice, however often a build is repeated.
  if (p.presses > downs || p.clicks > triggers) abort();
  spfx_ui_destroy(ui);
  if (p.live_bytes) abort();
  return 0;
}
