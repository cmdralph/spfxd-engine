// Applying queued events, one build at a time: moves and scrolls run on until something happens to a box, and
// then the program gets to see it before the next event is looked at.
#include "ui/internal.h"

#define NOTCH_POINTS 48.0 // A wheel notch: two rows.

void ui_signals_clear(ui_surface *surface) {
  if (surface->redeliver) return; // Nobody has seen them yet.
  if (surface->released) {
    surface->dragging = false;
    surface->drag = (spfx_vec2){0};
  }
  surface->signal_id = surface->released = 0;
  surface->signal = (spfx_ui_signal){0};
  surface->routed = (ui_event){0};
  surface->hit_shortcut = (ui_shortcut){0};
  surface->commit_edit = false;
  surface->context_by_key = false;
}

spfx_ui_signal ui_signal_of(const ui_surface *surface, const ui_node *node) {
  if (!node->id) return (spfx_ui_signal){0};
  spfx_ui_signal out = surface->signal_id == node->id ? surface->signal : (spfx_ui_signal){0};
  out.hovered = ui_hovered(surface, node);
  out.held = surface->active == node->id;
  out.focused = surface->focus == node->id;
  out.focus_ring = out.focused && surface->focus_visible;
  out.focus_within = ui_focus_within(surface, node);
  out.pointer = (spfx_vec2){surface->pointer.x - node->rect.x, surface->pointer.y - node->rect.y};
  if (out.held || surface->released == node->id) {
    out.dragging = surface->dragging;
    out.drag = surface->drag;
    out.mods = surface->press_mods;
  }
  return out;
}

const ui_event *ui_event_of(const spfx_ui *ui, const ui_node *node) {
  const ui_surface *s = ui->building;
  if (!s || !node->id || s->signal_id != node->id) return NULL;
  return s->routed.e.type || s->routed.action ? &s->routed : NULL;
}

void ui_release_pointer(spfx_ui *ui, ui_surface *surface) {
  surface->active = surface->bar_node = 0;
  surface->dragging = surface->panning = false;
  surface->drag = (spfx_vec2){0};
  if (surface->touch) surface->pointer_inside = false;
  ui_pointer_lock(ui, surface, false);
}

// Tells one box one thing.
static bool tell(ui_surface *s, const ui_node *n, spfx_ui_signal signal) {
  if (!n) return false;
  s->signal_id = n->id;
  s->signal = signal;
  return true;
}

static bool pass_on(ui_surface *s, const ui_event *ev, uint64_t id) {
  s->signal_id = id;
  s->routed = *ev;
  return true;
}

// ---- Pointer ----

static void point(ui_surface *s, const spfx_ui_event *e) {
  s->pointer = (spfx_vec2){e->x, e->y};
  s->pointer_inside = true;
  s->touch = e->touch;
  s->mods = e->mods;
}

static void track_drag(ui_surface *s) {
  if (!s->active) return;
  if (!s->pointer_locked) s->drag = (spfx_vec2){s->pointer.x - s->press_at.x, s->pointer.y - s->press_at.y};
  if (hypotf(s->drag.x, s->drag.y) > (s->touch ? UI_SLOP_TOUCH : UI_SLOP_MOUSE)) s->dragging = true;
}

static void route_move(spfx_ui *ui, ui_surface *s, const spfx_ui_event *e) {
  spfx_vec2 before = s->pointer;
  point(s, e);
  if (s->pointer_locked) {
    s->drag.x += e->dx;
    s->drag.y += e->dy;
  }
  spfx_vec2 delta = {s->pointer.x - before.x, s->pointer.y - before.y};
  if (s->panning) {
    ui_pan_move(s, delta);
  } else if (s->bar_node) {
    ui_bar_drag(ui, s);
  } else if (s->touch && s->pan_node && !s->pointer_locked && !s->carrying) {
    const ui_node *active = ui_node_by_id(s, s->active);
    ui_node *pressed = ui_node_by_id(s, s->pan_node);
    spfx_vec2 moved = {s->pointer.x - s->press_at.x, s->pointer.y - s->press_at.y};
    bool far = hypotf(moved.x, moved.y) > UI_SLOP_TOUCH;
    if (far && pressed && !(active && active->decl.drags) && ui_pan_begin(ui, s, pressed, moved)) {
      s->active = 0; // The finger scrolls now, so what it pressed is let go without being activated.
      s->dragging = false;
      ui_pan_move(s, moved);
    }
  }
  track_drag(s);
}

// The place on the popup stack of the popup around a box, or -1.
static int popup_around(const ui_surface *s, const ui_node *n) {
  for (; n; n = n->parent ? ui_at(s, n->parent) : NULL) {
    int i = ui_popup_index(s, n->id);
    if (i >= 0) return i;
  }
  return -1;
}

// Which click of a quick series a press is, for the box it lands on. The platform counts everything within
// half a second and 32 points, so it also counts a click on the row above. Only that is a first click again:
// on the same box a shaky hand may land anywhere, and a list may move under a pointer that rests.
static uint8_t count_clicks(ui_surface *s, const spfx_ui_event *e, uint64_t on) {
  uint8_t clicks = e->clicks ? e->clicks : 1;
  bool there = hypotf(s->pointer.x - s->press_at.x, s->pointer.y - s->press_at.y) <= UI_SLOP_CLICK;
  if (clicks <= s->press_earlier) s->press_earlier = 0; // The platform began again.
  if (!s->touch && !there && on != s->press_on) s->press_earlier = clicks - 1;
  return clicks - s->press_earlier;
}

static bool route_press(spfx_ui *ui, ui_surface *s, const ui_event *ev) {
  const spfx_ui_event *e = &ev->e;
  point(s, e);
  s->gliding = false;
  s->focus_visible = false;
  if (!s->panning) s->pan_node = 0; // Left from a glide. This press may be none of that list's business.
  if (!ev->taken) {
    if (!s->game_drag) s->through = ui_through(s, s->pointer);
    s->game_drag = true;
    ui_focus_set(s, 0); // The user went to what lies below: a scene, the game or its interface.
    return false;
  }
  ui_hit hit = ui_hit_test(ui, s, s->pointer, e->button == 1);
  if (s->popup_count) {
    int inside = popup_around(s, hit.node);
    const ui_popup *modal = ui_modal(s);
    int keep = BAS_MAX(inside, modal ? (int)(modal - s->popups) : -1) + 1;
    if (keep < s->popup_count) ui_popup_pop_to(s, keep);
    if (inside < 0) {
      // Closing was all it did. The next press is a first one, also on what was clicked before.
      if (e->button == 0) {
        s->press_earlier = e->clicks ? e->clicks : 1;
        s->press_on = 0;
      }
      return false;
    }
  }
  if (!hit.node || e->button == 2) return false;
  ui_node *target = ui_click_target(s, hit.node);
  if (e->button == 1) {
    ui_node *menu = ui_context_target(s, hit.node);
    ui_focus_click(s, hit.node);
    return tell(s, menu ? menu : target,
                (spfx_ui_signal){.context = true, .at_pointer = true, .mods = e->mods});
  }
  if (s->active || s->bar_node) return false;
  if (hit.bar) {
    ui_bar_press(ui, s, hit.node, hit.bar - 1);
    return false;
  }
  uint64_t on = target ? target->id : 0;
  s->press_clicks = count_clicks(s, e, on);
  s->press_on = on;
  s->press_at = s->pointer;
  s->press_mods = e->mods;
  s->drag = (spfx_vec2){0};
  s->dragging = false;
  s->pan_node = s->touch ? hit.node->id : 0;
  ui_focus_click(s, hit.node);
  if (!target) return false;
  s->active = target->id;
  return tell(s, target, (spfx_ui_signal){.pressed = true, .mods = e->mods});
}

static bool route_release(spfx_ui *ui, ui_surface *s, const ui_event *ev) {
  const spfx_ui_event *e = &ev->e;
  if (!s->pointer_locked) point(s, e);
  if (!ev->taken) s->game_drag = false;
  if (e->button != 0) return false;
  s->bar_node = 0;
  bool panned = s->panning;
  if (panned) ui_pan_end(s);
  if (!s->gliding) s->pan_node = 0;
  track_drag(s);
  const ui_node *held = ui_node_by_id(s, s->active);
  bool inside = false;
  if (held) {
    ui_hit hit = ui_hit_test(ui, s, s->pointer, false);
    inside = s->pointer_locked || (!hit.bar && ui_click_target(s, hit.node) == held);
  }
  s->active = 0;
  if (s->touch) s->pointer_inside = false;
  ui_pointer_lock(ui, s, false);
  if (!held || ui_inert(held)) {
    s->dragging = false;
    return false;
  }
  s->released = held->id;
  return tell(s, held,
              (spfx_ui_signal){.activated = inside,
                               .double_clicked = inside && s->press_clicks == 2,
                               .mods = s->press_mods});
}

static void route_scroll(spfx_ui *ui, ui_surface *s, const spfx_ui_event *e, bool taken) {
  point(s, e);
  if (!taken) return;
  ui_hit hit = ui_hit_test(ui, s, s->pointer, false);
  if (!hit.node || (s->popup_count && popup_around(s, hit.node) < 0)) return;
  double dx = (double)e->dx * NOTCH_POINTS, dy = (double)e->dy * NOTCH_POINTS;
  if ((e->mods & SPFX_UI_MOD_SHIFT) && dx == 0) {
    dx = dy;
    dy = 0;
  }
  s->gliding = false;
  ui_scroll_by(s, hit.node, dx, dy);
}

// ---- Keys, pad and text ----

static void scroll_by_key(ui_surface *s, uint32_t key) {
  ui_node *focus = ui_node_by_id(s, s->focus);
  for (ui_node *n = focus; n; n = n->parent ? ui_at(s, n->parent) : NULL) {
    if (!(n->decl.box.flags & SPFX_UI_SCROLL_Y) || ui_scroll_max(n, UI_Y) <= 0) continue;
    double page = n->size[UI_Y] * 0.9, all = ui_scroll_max(n, UI_Y);
    ui_scroll_by(s, n, 0,
                 key == SPFX_UI_KEY_HOME      ? -all
                 : key == SPFX_UI_KEY_END     ? all
                 : key == SPFX_UI_KEY_PAGE_UP ? -page
                                              : page);
    return;
  }
}

static spfx_ui_nav direction_of(const spfx_ui_event *e) {
  if (e->type == SPFX_UI_EVENT_NAV) return (spfx_ui_nav)e->nav;
  return e->key == SPFX_UI_KEY_LEFT    ? SPFX_UI_NAV_LEFT
         : e->key == SPFX_UI_KEY_RIGHT ? SPFX_UI_NAV_RIGHT
         : e->key == SPFX_UI_KEY_UP    ? SPFX_UI_NAV_UP
                                       : SPFX_UI_NAV_DOWN;
}

static bool route_key(spfx_ui *ui, ui_surface *s, const ui_event *ev) {
  const spfx_ui_event *e = &ev->e;
  ui_node *focus = ui_node_by_id(s, s->focus);
  switch (ui_use_of(s, e)) {
  case UI_USE_FOCUS: return pass_on(s, ev, s->focus);
  case UI_USE_CANCEL: return pass_on(s, ev, s->editing);
  case UI_USE_ABANDON: // What was dragged sees in the next build that it is no longer held.
    ui_release_pointer(ui, s);
    s->carrying = 0;
    return false;
  case UI_USE_ACTIVATE:
    s->focus_visible = true;
    return !e->repeat && tell(s, focus, (spfx_ui_signal){.activated = true, .mods = e->mods});
  case UI_USE_CONTEXT:
    s->focus_visible = true;
    s->context_by_key = true;
    return !e->repeat &&
           tell(s, ui_context_target(s, focus), (spfx_ui_signal){.context = true, .mods = e->mods});
  case UI_USE_SHORTCUT:
    if (e->repeat) return false;
    s->hit_shortcut = *ui_shortcut_for(s, e);
    return true;
  case UI_USE_CLOSE: ui_popup_pop_to(s, s->popup_count - 1); return false;
  case UI_USE_STEP: {
    bool back = e->type == SPFX_UI_EVENT_NAV ? e->nav == SPFX_UI_NAV_PREV : e->mods & SPFX_UI_MOD_SHIFT;
    s->focus_visible = true;
    return ui_focus_step(s, back ? -1 : 1);
  }
  case UI_USE_MOVE: {
    // A menu that was clicked open shows no item as the current one yet: the first press shows where it
    // starts.
    bool unseen = focus && focus->decl.widget == UI_W_MENU_ITEM && !s->focus_visible && !ui_hovered(s, focus);
    s->focus_visible = true;
    if (!unseen) return ui_focus_move(s, direction_of(e));
    s->dirty = true;
    return true;
  }
  case UI_USE_SCROLL: scroll_by_key(s, e->key); return false;
  default: return false;
  }
}

// Consecutive text becomes one event, so that fast typing or a script costs one build, not one per letter.
static void join_text(ui_surface *s, ui_event *ev) {
  size_t size = strlen(ev->e.text);
  int last = s->event_head;
  while (last < s->events.count && s->events.items[last].e.type == SPFX_UI_EVENT_TEXT) {
    size_t more = strlen(s->events.items[last].e.text);
    if (size + more > UI_MAX_EVENT_TEXT) break;
    size += more;
    last++;
  }
  if (last == s->event_head) return;
  char *all = bas_arena_alloc(&s->event_text, size + 1), *at = all;
  size_t length = strlen(ev->e.text);
  memcpy(at, ev->e.text, length);
  at += length;
  for (; s->event_head < last; s->event_head++) {
    const char *text = s->events.items[s->event_head].e.text;
    length = strlen(text);
    memcpy(at, text, length);
    at += length;
  }
  *at = 0;
  ev->e.text = all;
}

static bool route_text(ui_surface *s, ui_event *ev) {
  const ui_node *focus = ui_node_by_id(s, s->focus);
  uint8_t keys = ui_keys_of(focus);
  bool text = ev->e.type == SPFX_UI_EVENT_TEXT;
  if (text) join_text(s, ev);
  if (!(keys & (text ? UI_KEYS_TEXT | UI_KEYS_FIND : UI_KEYS_TEXT))) return false;
  return pass_on(s, ev, focus->id);
}

static bool route_action(ui_surface *s, const ui_event *ev) {
  const ui_node *n = ui_node_by_id(s, ev->target);
  if (!n || ui_inert(n)) return false;
  switch (ev->action) {
  case SPFX_UI_ACT_ACTIVATE: return tell(s, n, (spfx_ui_signal){.activated = true});
  case SPFX_UI_ACT_MENU: return tell(s, n, (spfx_ui_signal){.context = true});
  case SPFX_UI_ACT_FOCUS:
    s->focus_visible = true;
    ui_focus_set(s, n->id);
    return true;
  case SPFX_UI_ACT_SHOW: s->reveal = n->id; return false;
  default: return pass_on(s, ev, n->id);
  }
}

// ---- The loop ----

// True if the event takes the user away from the box being edited, whose edit must be over before anything
// else happens, so that undo steps never interleave.
static bool leaves_edit(const spfx_ui *ui, const ui_surface *s, const ui_event *ev) {
  const spfx_ui_event *e = &ev->e;
  if (ev->action) return ev->action != SPFX_UI_ACT_SHOW && ev->target != s->editing;
  switch (e->type) {
  case SPFX_UI_EVENT_FOCUS_LOST: return true;
  case SPFX_UI_EVENT_POINTER_DOWN: {
    const ui_node *edited = ui_node_by_id(s, s->editing);
    ui_hit hit = ui_hit_test(ui, s, (spfx_vec2){e->x, e->y}, e->button == 1);
    return !edited || !hit.node || !ui_within(hit.node, edited);
  }
  case SPFX_UI_EVENT_KEY_DOWN:
  case SPFX_UI_EVENT_NAV: {
    ui_use use = ui_use_of(s, e);
    return use != UI_USE_NONE && use != UI_USE_CANCEL && use != UI_USE_ABANDON && use != UI_USE_BLOCKED &&
           use != UI_USE_SCROLL && !(use == UI_USE_FOCUS && s->focus == s->editing);
  }
  default: return false;
  }
}

static bool route_one(spfx_ui *ui, ui_surface *s, ui_event *ev) {
  if (ev->action) return route_action(s, ev);
  spfx_ui_event_type type = ev->e.type;
  bool pointer = type == SPFX_UI_EVENT_POINTER_DOWN || type == SPFX_UI_EVENT_SCROLL ||
                 (type == SPFX_UI_EVENT_POINTER_MOVE && (ev->e.x != s->pointer.x || ev->e.y != s->pointer.y));
  bool keys = type == SPFX_UI_EVENT_KEY_DOWN || type == SPFX_UI_EVENT_NAV || type == SPFX_UI_EVENT_TEXT ||
              type == SPFX_UI_EVENT_COMPOSITION;
  if (s->pointer_led ? keys : pointer) {
    s->pointer_led = pointer;
    s->takeovers++;
  }
  switch (ev->e.type) {
  case SPFX_UI_EVENT_POINTER_MOVE: route_move(ui, s, &ev->e); return false;
  case SPFX_UI_EVENT_POINTER_DOWN: return route_press(ui, s, ev);
  case SPFX_UI_EVENT_POINTER_UP: return route_release(ui, s, ev);
  case SPFX_UI_EVENT_POINTER_LEAVE: s->pointer_inside = false; return false;
  case SPFX_UI_EVENT_SCROLL: route_scroll(ui, s, &ev->e, ev->taken); return false;
  case SPFX_UI_EVENT_KEY_DOWN:
  case SPFX_UI_EVENT_NAV: return route_key(ui, s, ev);
  case SPFX_UI_EVENT_TEXT:
  case SPFX_UI_EVENT_COMPOSITION:
  case SPFX_UI_EVENT_PASTE: return route_text(s, ev);
  case SPFX_UI_EVENT_FOCUS_LOST:
    ui_release_pointer(ui, s);
    s->pointer_inside = s->game_drag = s->gliding = false;
    return false;
  default: return false;
  }
}

bool ui_route(spfx_ui *ui, ui_surface *surface, bool *consumed) {
  if (surface->redeliver) return true;
  ui_signals_clear(surface);
  int left = surface->events.count - surface->event_head;
  if (surface->event_head) { // Nothing refers to the ones before any more.
    memmove(surface->events.items, surface->events.items + surface->event_head,
            sizeof(ui_event) * (size_t)left);
    surface->events.count = left;
    surface->event_head = 0;
  }
  if (!left) bas_arena_reset(&surface->event_text);
  bool told = false;
  while (!told && surface->event_head < surface->events.count) {
    ui_event ev = surface->events.items[surface->event_head];
    if (surface->editing && leaves_edit(ui, surface, &ev)) {
      surface->commit_edit = true;
      return true; // The event waits for the edit to end.
    }
    surface->event_head++;
    *consumed = true;
    told = route_one(ui, surface, &ev);
  }
  if (*consumed) ui_hover(ui, surface);
  return told;
}
