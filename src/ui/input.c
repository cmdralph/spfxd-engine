// What an event means for the boxes on screen: hit testing, who wants a key, and the queue. The answer of
// spfx_ui_feed and the routing that follows use the same functions, so they agree.
#include "ui/internal.h"

// ---- Under the pointer ----

static ui_node *up(const ui_surface *s, const ui_node *n) {
  return n->parent ? ui_at(s, n->parent) : NULL;
}

bool ui_hovered(const ui_surface *surface, const ui_node *node) {
  if (!(node->decl.box.flags & SPFX_UI_CLICKABLE) || ui_inert(node)) return false;
  const ui_node *under = ui_node_by_id(surface, surface->under);
  const ui_node *active = ui_node_by_id(surface, surface->active);
  return under && ui_within(under, node) && (!active || ui_within(active, node));
}

static bool on_bar(const spfx_ui *ui, const ui_node *n, spfx_vec2 point, int axis) {
  spfx_rect track, thumb;
  return !n->disabled && ui_contains(n->clip, point) && ui_scrollbar(ui, n, axis, &track, &thumb) &&
         ui_contains(track, point);
}

static bool is_modal(const ui_node *n) {
  return n->decl.widget == UI_W_POPUP && (n->decl.box.flags & SPFX_UI_MODAL);
}

static bool within_reach(const ui_node *n, spfx_vec2 p) {
  float g = n->decl.grab;
  return ui_contains((spfx_rect){n->rect.x - g, n->rect.y - g, n->rect.w + 2 * g, n->rect.h + 2 * g}, p) &&
         ui_contains(n->clip, p);
}

static bool is_popup(const ui_node *n) {
  return n->decl.widget == UI_W_POPUP || n->decl.widget == UI_W_MENU || n->decl.widget == UI_W_OVERLAY;
}

// A splitter is thinner than the area that grabs it, which lies over the boxes on both sides, but not over a
// panel floating above all three.
static ui_node *grabber_before(const ui_surface *s, const ui_node *hit, spfx_vec2 point) {
  for (int i = (int)hit->order - 1; s->grabs && i >= 0; i--) {
    ui_node *n = ui_at(s, s->order.items[i]);
    if (n->decl.grab > 0 && n->takes && within_reach(n, point) && ui_within(hit, up(s, n))) return n;
    if (is_popup(n)) break; // What is behind a popup stays behind it.
  }
  return NULL;
}

ui_hit ui_hit_test(const spfx_ui *ui, const ui_surface *surface, spfx_vec2 point, bool secondary) {
  for (int i = surface->order.count - 1; i >= 0; i--) {
    ui_node *n = ui_at(surface, ui_painted(surface)[i]);
    if (within_reach(n, point) && (n->takes || (secondary && n->decl.context_menu && !n->invisible))) {
      ui_node *grabber = n->decl.grab > 0 || is_popup(n) ? NULL : grabber_before(surface, n, point);
      if (grabber) return (ui_hit){.node = grabber};
      // Scrollbars lie over what scrolls, so an ancestor's comes first.
      for (ui_node *a = n; a; a = up(surface, a))
        for (int axis = 0; axis < 2; axis++)
          if (on_bar(ui, a, point, axis)) return (ui_hit){.node = a, .bar = axis + 1};
      return (ui_hit){.node = n};
    }
    if (is_modal(n)) return (ui_hit){.blocked = true};
  }
  return (ui_hit){0};
}

ui_node *ui_click_target(const ui_surface *surface, ui_node *hit) {
  for (ui_node *n = hit; n; n = up(surface, n)) {
    if (n->disabled) return NULL; // A press on a disabled button mustn't reach the row behind it.
    if (n->decl.box.flags & SPFX_UI_CLICKABLE) return n;
  }
  return NULL;
}

ui_node *ui_context_target(const ui_surface *surface, ui_node *hit) {
  for (ui_node *n = hit; n; n = up(surface, n))
    if (n->decl.context_menu && !n->disabled) return n;
  return NULL;
}

// The nearest tip around the front-most box there. Unlike presses, this also finds boxes that are disabled
// or let the pointer through.
static uint64_t tip_at(const ui_surface *s, spfx_vec2 point) {
  for (int i = s->order.count - 1; i > 0; i--) {
    const ui_node *n = ui_at(s, ui_painted(s)[i]);
    if (n->decl.widget != UI_W_TOOLTIP && !n->invisible && (n->takes || n->decl.box.tip) &&
        ui_contains(n->rect, point) && ui_contains(n->clip, point)) {
      for (; n; n = up(s, n))
        if (n->decl.box.tip) return n->id;
      return 0;
    }
    if (is_modal(n)) return 0;
  }
  return 0;
}

uint64_t ui_through(const ui_surface *surface, spfx_vec2 point) {
  for (int i = surface->order.count - 1; i >= 0; i--) {
    const ui_node *n = ui_at(surface, ui_painted(surface)[i]);
    if (n->passthrough && n->decl.box.cursor && !n->invisible && ui_contains(n->rect, point) &&
        ui_contains(n->clip, point))
      return n->id;
  }
  return 0;
}

void ui_hover(spfx_ui *ui, ui_surface *surface) {
  uint64_t hot = 0, over = 0, under = 0;
  // Whoever works in the scene keeps its cursor until they let go, wherever that takes them.
  uint64_t through = surface->game_drag ? surface->through : 0;
  int bar = 0;
  if (surface->pointer_locked) {
    hot = under = surface->active;
  } else if (surface->pointer_inside && !surface->game_drag && !surface->bar_node && !surface->panning) {
    ui_hit hit = ui_hit_test(ui, surface, surface->pointer, false);
    if (hit.node)
      under = hit.node->id;
    else if (!hit.blocked)
      through = ui_through(surface, surface->pointer);
    bar = hit.bar;
    const ui_node *target = hit.bar ? NULL : ui_click_target(surface, hit.node);
    // While a box holds the pointer, no other one lights up.
    if (target && (!surface->active || surface->active == target->id)) hot = target->id;
    if (!surface->active && !surface->touch) over = tip_at(surface, surface->pointer);
  }
  surface->hot = hot;
  surface->under = under;
  surface->through = through;
  surface->under_bar = bar;
  if (surface->over == over) return;
  surface->over = over;
  surface->over_since_ns = ui->now_ns;
}

// ---- Who wants a key ----

static bool text_key(const ui_surface *s, const ui_node *focus, const spfx_ui_event *e) {
  switch (e->key) {
  case SPFX_UI_KEY_ENTER:
  case SPFX_UI_KEY_LEFT:
  case SPFX_UI_KEY_RIGHT:
  case SPFX_UI_KEY_HOME:
  case SPFX_UI_KEY_END:
  case SPFX_UI_KEY_BACKSPACE:
  case SPFX_UI_KEY_DELETE: return true;
  case SPFX_UI_KEY_ESCAPE: return s->editing == focus->id;
  default: break;
  }
  if (e->key >= SPFX_UI_KEY_LEFT || !e->key) return false;
  if (!(e->mods & (SPFX_UI_MOD_CTRL | SPFX_UI_MOD_SUPER | SPFX_UI_MOD_PRIMARY))) return true; // It types.
  if (e->mods & SPFX_UI_MOD_ALT) return false;
  // Undo is the field's own only during an edit; after that it's the program's.
  if ((e->mods & SPFX_UI_MOD_PRIMARY) && (e->key == 'z' || e->key == 'y')) return s->editing == focus->id;
  if (e->mods & SPFX_UI_MOD_PRIMARY) return e->key == 'a' || e->key == 'c' || e->key == 'v' || e->key == 'x';
  return e->mods & SPFX_UI_MOD_CTRL && (e->key == 'a' || e->key == 'e'); // Line ends on macOS.
}

// Whether the shortcut belongs to something behind the newest popup, not to the popup itself.
static bool behind_popup(const ui_surface *s, const ui_shortcut *k) {
  if (!s->popup_count) return false;
  const ui_node *scope = ui_node_by_id(s, k->scope);
  const ui_node *popup = ui_node_by_id(s, s->popups[s->popup_count - 1].id);
  return !scope || !popup || !ui_within(scope, popup);
}

// A disabled box that the focus may stand on still leads elsewhere and finds, but can't be chosen.
uint8_t ui_keys_of(const ui_node *focus) {
  if (!focus) return 0;
  if (focus->decl.reachable && !focus->invisible) return focus->decl.keys & (uint8_t)~UI_KEYS_ACTIVATE;
  return ui_inert(focus) ? 0 : focus->decl.keys;
}

static ui_use key_use(const ui_surface *s, const ui_node *focus, const spfx_ui_event *e) {
  uint8_t keys = ui_keys_of(focus), mods = e->mods & (uint8_t)~SPFX_UI_MOD_SHIFT;
  bool x = e->key == SPFX_UI_KEY_LEFT || e->key == SPFX_UI_KEY_RIGHT;
  bool y = e->key == SPFX_UI_KEY_UP || e->key == SPFX_UI_KEY_DOWN;
  bool pages = e->key == SPFX_UI_KEY_HOME || e->key == SPFX_UI_KEY_END || e->key == SPFX_UI_KEY_PAGE_UP ||
               e->key == SPFX_UI_KEY_PAGE_DOWN;
  if ((keys & UI_KEYS_TEXT) && text_key(s, focus, e)) return UI_USE_FOCUS;
  if ((keys & UI_KEYS_ROW) && !mods &&
      (y || (pages && !(keys & UI_KEYS_PAGES)) || e->key == SPFX_UI_KEY_ESCAPE))
    return UI_USE_FOCUS;
  if (focus && focus->decl.reachable && !mods && (e->key == SPFX_UI_KEY_ENTER || e->key == ' '))
    return UI_USE_BLOCKED;
  if ((keys & UI_KEYS_ACTIVATE) && !mods && (e->key == SPFX_UI_KEY_ENTER || e->key == ' '))
    return UI_USE_ACTIVATE;
  if (!(e->mods & SPFX_UI_MOD_ALT) &&
      ((x && (keys & UI_KEYS_X)) || (y && (keys & UI_KEYS_Y)) || (pages && (keys & UI_KEYS_PAGES))))
    return UI_USE_FOCUS;
  if ((keys & UI_KEYS_FIND) && !mods && e->key > ' ' && e->key < SPFX_UI_KEY_LEFT) return UI_USE_FOCUS;
  if (e->key == SPFX_UI_KEY_MENU && focus && ui_context_target(s, ui_at(s, focus->index)))
    return UI_USE_CONTEXT;
  // Plain keys stay in an open popup: Delete in a menu must not delete what lies behind it.
  const ui_shortcut *shortcut = ui_shortcut_for(s, e);
  bool function = e->key >= SPFX_UI_KEY_F1 && e->key <= SPFX_UI_KEY_F12;
  bool waits = shortcut && !mods && !function && behind_popup(s, shortcut);
  if (e->key == SPFX_UI_KEY_ESCAPE && !mods && s->popup_count && (!shortcut || waits)) return UI_USE_CLOSE;
  if (shortcut && !waits) return UI_USE_SHORTCUT;
  if (mods) return UI_USE_NONE;
  if (e->key == SPFX_UI_KEY_TAB && (focus || s->popup_count || s->desc.on_demand)) return UI_USE_STEP;
  if ((x || y) && (focus || s->popup_count)) return UI_USE_MOVE;
  if (pages)
    for (const ui_node *n = focus; n; n = up(s, n))
      if ((n->decl.box.flags & SPFX_UI_SCROLL_Y) && ui_scroll_max(n, UI_Y) > 0) return UI_USE_SCROLL;
  return waits ? UI_USE_BLOCKED : UI_USE_NONE;
}

static ui_use nav_use(const ui_surface *s, const ui_node *focus, spfx_ui_nav nav) {
  uint8_t keys = ui_keys_of(focus);
  switch (nav) {
  case SPFX_UI_NAV_LEFT:
  case SPFX_UI_NAV_RIGHT:
    if (keys & UI_KEYS_X || (focus && s->editing == focus->id)) return UI_USE_FOCUS;
    return focus || s->popup_count ? UI_USE_MOVE : UI_USE_NONE;
  case SPFX_UI_NAV_UP:
  case SPFX_UI_NAV_DOWN:
    if (keys & UI_KEYS_Y) return UI_USE_FOCUS;
    return focus || s->popup_count ? UI_USE_MOVE : UI_USE_NONE;
  case SPFX_UI_NAV_NEXT:
  case SPFX_UI_NAV_PREV: return focus || s->popup_count || s->desc.on_demand ? UI_USE_STEP : UI_USE_NONE;
  case SPFX_UI_NAV_ACCEPT:
    if (focus && focus->decl.reachable) return UI_USE_BLOCKED;
    return keys & UI_KEYS_ACTIVATE ? UI_USE_ACTIVATE : keys & UI_KEYS_TEXT ? UI_USE_FOCUS : UI_USE_NONE;
  case SPFX_UI_NAV_CANCEL:
    if ((focus && s->editing == focus->id) || (keys & UI_KEYS_ROW)) return UI_USE_FOCUS;
    return s->popup_count ? UI_USE_CLOSE : UI_USE_NONE;
  case SPFX_UI_NAV_MENU:
    return focus && ui_context_target(s, ui_at(s, focus->index)) ? UI_USE_CONTEXT : UI_USE_NONE;
  default: return UI_USE_NONE;
  }
}

static bool means_cancel(const spfx_ui_event *e) {
  return e->type == SPFX_UI_EVENT_NAV ? e->nav == SPFX_UI_NAV_CANCEL : e->key == SPFX_UI_KEY_ESCAPE;
}

static bool cancels(const ui_surface *s, const spfx_ui_event *e) {
  if (!means_cancel(e)) return false;
  const ui_node *edited = ui_node_by_id(s, s->editing);
  return edited && edited->decl.cancels && !ui_inert(edited);
}

ui_use ui_use_of(const ui_surface *surface, const spfx_ui_event *event) {
  if (surface->carrying && means_cancel(event)) return UI_USE_ABANDON;
  if (cancels(surface, event)) return UI_USE_CANCEL;
  const ui_node *focus = ui_node_by_id(surface, surface->focus);
  ui_use use = event->type == SPFX_UI_EVENT_NAV ? nav_use(surface, focus, (spfx_ui_nav)event->nav)
                                                : key_use(surface, focus, event);
  return use == UI_USE_NONE && ui_modal(surface) ? UI_USE_BLOCKED : use;
}

// ---- The queue ----

static bool full(const ui_surface *s) {
  return s->events.count - s->event_head >= UI_MAX_EVENTS;
}

static void enqueue(spfx_ui *ui, ui_surface *s, ui_event ev) {
  bool moves = ev.e.type == SPFX_UI_EVENT_POINTER_MOVE, wheel = ev.e.type == SPFX_UI_EVENT_SCROLL;
  if ((moves || wheel) && s->events.count > s->event_head) {
    ui_event *last = &s->events.items[s->events.count - 1];
    if (last->e.type == ev.e.type && last->e.mods == ev.e.mods) {
      ev.e.dx += last->e.dx;
      ev.e.dy += last->e.dy;
      *last = ev;
      return;
    }
    if (full(s)) return;
  }
  BAS_PUSH(ui->allocator, &s->events, ev);
}

static const char *copy_text(ui_surface *s, const char *text) {
  spfx_str str = {text ? text : "", text ? strnlen(text, UI_MAX_EVENT_TEXT + 64) : 0};
  if (str.len > UI_MAX_EVENT_TEXT) str.len = txt_fit_bytes(str, UI_MAX_EVENT_TEXT);
  return bas_arena_strdup(&s->event_text, str);
}

static float sane(float v) {
  return v >= -1e7f && v <= 1e7f ? v : v > 1e7f ? 1e7f : v < -1e7f ? -1e7f : 0; // The last is NaN.
}

static int held_key(const ui_surface *s, uint32_t key) {
  for (int i = 0; i < s->held_key_count; i++)
    if (s->held_keys[i] == key) return i;
  return -1;
}

static bool feed_key(spfx_ui *ui, ui_surface *s, ui_event ev) {
  int held = held_key(s, ev.e.key);
  if (ev.e.type == SPFX_UI_EVENT_KEY_UP) {
    if (held >= 0) s->held_keys[held] = s->held_keys[--s->held_key_count];
    return held >= 0;
  }
  // A key that the game got when it went down stays the game's while it repeats.
  if (ev.e.repeat && held < 0) return false;
  bool uses = ui_use_of(s, &ev.e) != UI_USE_NONE && !full(s);
  if (!ev.e.repeat) {
    if (held >= 0) s->held_keys[held] = s->held_keys[--s->held_key_count]; // Its release was lost.
    if (!uses || s->held_key_count == UI_HELD_KEYS) return false;
    s->held_keys[s->held_key_count++] = ev.e.key;
  }
  if (uses) enqueue(ui, s, ev);
  return true;
}

static bool feed_text(spfx_ui *ui, ui_surface *s, ui_event ev) {
  uint8_t keys = ui_keys_of(ui_node_by_id(s, s->focus));
  bool wanted = keys & (ev.e.type == SPFX_UI_EVENT_TEXT ? UI_KEYS_TEXT | UI_KEYS_FIND : UI_KEYS_TEXT);
  if (!wanted || full(s)) return ui_modal(s) != NULL;
  ev.e.text = copy_text(s, ev.e.text);
  enqueue(ui, s, ev);
  return true;
}

static bool feed(spfx_ui *ui, ui_surface *s, const spfx_ui_event *event) {
  ui_event ev = {.e = *event};
  spfx_ui_event *e = &ev.e;
  bool wheel = e->type == SPFX_UI_EVENT_SCROLL;
  e->x = sane(e->x) / s->scale;
  e->y = sane(e->y) / s->scale;
  e->dx = sane(e->dx) / (wheel ? 1 : s->scale);
  e->dy = sane(e->dy) / (wheel ? 1 : s->scale);
  if (e->key >= 'A' && e->key <= 'Z') e->key += 'a' - 'A';
  spfx_vec2 at = {e->x, e->y};
  uint8_t bit = (uint8_t)(e->button <= 2 ? 1u << e->button : 0); // Of the button that is really held.
#ifdef __APPLE__
  // Everywhere on this system, Ctrl and the primary button are a secondary press. Only the press needs
  // telling: a secondary press holds no box, so the moves and the release after it do nothing, whether or not
  // Ctrl is still down. They are taken like the press because `bit` is the primary button's either way.
  if (e->type == SPFX_UI_EVENT_POINTER_DOWN && e->button == 0 && (e->mods & SPFX_UI_MOD_CTRL) &&
      !(e->mods & SPFX_UI_MOD_SUPER))
    e->button = 1;
#endif
  switch (e->type) {
  case SPFX_UI_EVENT_POINTER_MOVE:
  case SPFX_UI_EVENT_SCROLL: {
    if (s->feed_down & ~s->feed_taken) {
      ev.taken = false; // The game is dragging something across the interface.
    } else if (s->feed_down || s->popup_count) {
      ui_hit hit = ui_hit_test(ui, s, at, false);
      ev.taken = s->feed_down || wheel || hit.node || hit.blocked;
    } else {
      ev.taken = ui_hit_test(ui, s, at, false).node != NULL;
    }
    enqueue(ui, s, ev);
    return ev.taken;
  }
  case SPFX_UI_EVENT_POINTER_DOWN: {
    if (!bit) return false;
    // A press outside an open popup closes it and does nothing else.
    ev.taken = s->popup_count || ui_hit_test(ui, s, at, e->button == 1).node;
    s->feed_down |= bit;
    s->feed_taken = (uint8_t)(ev.taken ? s->feed_taken | bit : s->feed_taken & ~bit);
    enqueue(ui, s, ev);
    return ev.taken;
  }
  case SPFX_UI_EVENT_POINTER_UP:
    if (!bit) return false;
    ev.taken = s->feed_taken & bit;
    s->feed_down &= (uint8_t)~bit;
    s->feed_taken &= (uint8_t)~bit;
    enqueue(ui, s, ev);
    return ev.taken;
  case SPFX_UI_EVENT_FOCUS_LOST:
    // The releases may never come. If they do, they still belong to whoever got the press.
    s->feed_down = 0;
    enqueue(ui, s, ev);
    return false;
  case SPFX_UI_EVENT_POINTER_LEAVE: enqueue(ui, s, ev); return false;
  case SPFX_UI_EVENT_KEY_DOWN:
  case SPFX_UI_EVENT_KEY_UP: return feed_key(ui, s, ev);
  case SPFX_UI_EVENT_TEXT:
  case SPFX_UI_EVENT_COMPOSITION:
  case SPFX_UI_EVENT_PASTE: return feed_text(ui, s, ev);
  case SPFX_UI_EVENT_NAV:
    if (full(s) || ui_use_of(s, e) == UI_USE_NONE) return false;
    enqueue(ui, s, ev);
    return true;
  default: return false;
  }
}

bool spfx_ui_feed(spfx_ui *ui, spfx_ui_surface surface, const spfx_ui_event *event) {
  ui_surface *s = ui_surface_of(ui, surface);
  if (!s || s->doomed || !event) return false;
  const ui_scheme *before = ui_scheme_use(ui, s); // Hit testing asks how thick its scrollbars are.
  bool taken = feed(ui, s, event);
  ui->scheme = before;
  return taken;
}

bool spfx_ui_perform(spfx_ui *ui, spfx_ui_surface surface, spfx_ui_id id, spfx_ui_action action,
                     const char *value) {
  ui_surface *s = ui_surface_of(ui, surface);
  ui_node *n = s && !s->doomed ? ui_node_by_id(s, id.id) : NULL;
  if (!n || ui_inert(n) || full(s)) return false;
  const ui_popup *modal = ui_modal(s);
  const ui_node *front = modal ? ui_node_by_id(s, modal->id) : NULL;
  if (front && n->order < front->order) return false; // Behind a dialog. Popups on top of it come later.
  bool can = false;
  switch (action) {
  case SPFX_UI_ACT_ACTIVATE:
    can = (n->decl.box.flags & SPFX_UI_CLICKABLE) || (n->decl.keys & UI_KEYS_ACTIVATE);
    break;
  case SPFX_UI_ACT_FOCUS: can = n->decl.box.flags & SPFX_UI_FOCUSABLE; break;
  case SPFX_UI_ACT_SHOW: can = true; break;
  case SPFX_UI_ACT_MENU: can = n->decl.context_menu; break;
  case SPFX_UI_ACT_SET_VALUE:
  case SPFX_UI_ACT_INCREMENT:
  case SPFX_UI_ACT_DECREMENT:
  case SPFX_UI_ACT_EXPAND:
  case SPFX_UI_ACT_COLLAPSE: can = n->decl.actions & (1u << action); break;
  }
  if (!can) return false;
  ui_event ev = {.target = id.id, .action = (uint8_t)action};
  if (action == SPFX_UI_ACT_SET_VALUE) ev.e.text = copy_text(s, value);
  enqueue(ui, s, ev);
  return true;
}
