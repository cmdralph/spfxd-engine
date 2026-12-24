// Which box has the keyboard: moving it, healing it, popups that borrow it, and shortcuts that depend on it.
#include "ui/internal.h"

static bool is_popup(const ui_node *n) {
  return n->decl.widget == UI_W_POPUP || n->decl.widget == UI_W_MENU;
}
static bool is_scope(const ui_node *n) {
  return (n->decl.box.flags & SPFX_UI_FOCUS_SCOPE) || is_popup(n);
}
static bool can_focus(const ui_node *n) {
  if (!(n->decl.box.flags & SPFX_UI_FOCUSABLE)) return false;
  if (n->decl.reachable) return !n->invisible;
  return !(n->decl.box.flags & SPFX_UI_DISABLED) && !ui_inert(n);
}

void ui_focus_set(ui_surface *surface, uint64_t id) {
  if (id) surface->reveal = id;
  if (surface->focus == id) return;
  surface->focus = id;
  surface->dirty = true;
}

// ---- Tab, arrows and pad ----

// The box within which the focus moves: the innermost scope around it, but never what lies behind a popup.
static ui_node *current_scope(const ui_surface *s, const ui_node *focus) {
  const ui_popup *top = s->popup_count ? &s->popups[s->popup_count - 1] : NULL;
  ui_node *popup = top ? ui_node_by_id(s, top->id) : NULL;
  if (!focus || (popup && !ui_within(focus, popup))) return popup ? popup : ui_at(s, s->root);
  for (uint32_t i = focus->parent; i; i = ui_at(s, i)->parent)
    if (is_scope(ui_at(s, i))) return ui_at(s, i);
  return ui_at(s, s->root);
}

static bool is_list(const ui_node *n) {
  return n->decl.widget == UI_W_LIST || n->decl.widget == UI_W_TREE;
}

bool ui_focus_step(ui_surface *surface, int step) {
  const ui_node *focus = ui_node_by_id(surface, surface->focus);
  const ui_node *scope = current_scope(surface, focus);
  if (focus && !ui_within(focus, scope)) focus = NULL;
  const ui_node *first = NULL, *last = NULL, *before = NULL, *after = NULL;
  for (uint32_t i = scope->order + 1; i < scope->end; i++) {
    const ui_node *n = ui_at(surface, surface->order.items[i]);
    if (can_focus(n) && !n->decl.no_tab) {
      if (!first) first = n;
      last = n;
      if (focus && n->order < focus->order) before = n;
      if (focus && n->order > focus->order && !after) after = n;
    }
    if (is_list(n)) i = n->end - 1; // A list is one stop, whatever its rows hold.
  }
  const ui_node *next = step > 0 ? (after ? after : first) : (before ? before : last);
  if (!next || next == focus) return false;
  ui_focus_set(surface, next->id);
  return true;
}

static float gap_between(float a0, float a1, float b0, float b1) {
  return b0 > a1 ? b0 - a1 : a0 > b1 ? a0 - b1 : 0;
}

static const ui_node *nearest(const ui_surface *s, const ui_node *scope, const ui_node *focus,
                              spfx_ui_nav direction) {
  spfx_rect f = focus->rect;
  bool x = direction == SPFX_UI_NAV_LEFT || direction == SPFX_UI_NAV_RIGHT;
  float sign = direction == SPFX_UI_NAV_LEFT || direction == SPFX_UI_NAV_UP ? -1.0f : 1.0f;
  const ui_node *best = NULL;
  float best_cost = 0, best_off = 0;
  for (uint32_t i = scope->order + 1; i < scope->end; i++) {
    const ui_node *n = ui_at(s, s->order.items[i]);
    spfx_rect r = n->rect;
    float ahead = x ? (r.x + r.w / 2) - (f.x + f.w / 2) : (r.y + r.h / 2) - (f.y + f.h / 2);
    if (can_focus(n) && !n->decl.no_tab && n != focus && ahead * sign > 0.5f && r.w > 0 && r.h > 0) {
      float along =
          x ? gap_between(f.x, f.x + f.w, r.x, r.x + r.w) : gap_between(f.y, f.y + f.h, r.y, r.y + r.h);
      float across =
          x ? gap_between(f.y, f.y + f.h, r.y, r.y + r.h) : gap_between(f.x, f.x + f.w, r.x, r.x + r.w);
      float cost = along + 2 * across;
      // Several boxes can lie straight ahead at the same distance. The one more in line wins.
      float off = x ? fabsf((r.y + r.h / 2) - (f.y + f.h / 2)) : fabsf(r.x - f.x);
      if (!best || cost < best_cost || (cost == best_cost && off < best_off)) {
        best = n;
        best_cost = cost;
        best_off = off;
      }
    }
    if (is_list(n) && !ui_within(focus, n)) i = n->end - 1;
  }
  return best;
}

bool ui_focus_move(ui_surface *surface, spfx_ui_nav direction) {
  const ui_node *focus = ui_node_by_id(surface, surface->focus);
  const ui_node *scope = current_scope(surface, focus);
  if (!focus || !ui_within(focus, scope)) return ui_focus_step(surface, 1);
  for (;;) {
    const ui_node *next = nearest(surface, scope, focus, direction);
    if (next) {
      ui_focus_set(surface, next->id);
      return true;
    }
    if (is_popup(scope) || !scope->parent) return false;
    scope = current_scope(surface, scope);
  }
}

// ---- Clicks ----

void ui_focus_click(ui_surface *surface, ui_node *hit) {
  if (hit && hit->disabled) hit = NULL;
  for (const ui_node *n = hit; n; n = n->parent ? ui_at(surface, n->parent) : NULL) {
    if (n->decl.no_click_focus) {
      if (surface->focus == n->id) return;
      break;
    }
    if (!can_focus(n)) continue;
    bool takes = is_list(n) || (n->decl.keys & UI_KEYS_TEXT);
    for (uint32_t i = n->parent; i && !takes; i = ui_at(surface, i)->parent)
      takes = is_scope(ui_at(surface, i));
    if (!takes) continue; // A button on a HUD leaves the keys to the game.
    if (surface->focus != n->id) {
      surface->focus = n->id; // It's where the pointer is, so there is nothing to scroll into view.
      surface->dirty = true;
    }
    return;
  }
  const ui_node *focus = ui_node_by_id(surface, surface->focus);
  if (focus && (focus->decl.keys & UI_KEYS_TEXT)) ui_focus_set(surface, 0); // Typing there is over.
}

// ---- After a build ----

static ui_node *first_in(const ui_surface *s, const ui_node *scope) {
  ui_node *unchoosable = NULL; // Taken only if nothing can be chosen.
  for (uint32_t i = scope->order + 1; i < scope->end; i++) {
    ui_node *n = ui_at(s, s->order.items[i]);
    if (!can_focus(n) || n->decl.no_tab) continue;
    if (!n->decl.reachable) return n;
    if (!unchoosable) unchoosable = n;
  }
  return unchoosable;
}

// Where the focus goes when its box is gone: into the nearest scope around it that is still there. Only for
// someone who steers by keys or pad, and not to the root of a game's screen, whose keys belong to the game.
static uint64_t refuge(const ui_surface *s, const ui_node *gone, uint64_t pass) {
  if (!gone || !s->focus_visible) return 0;
  for (uint32_t i = gone->parent; i; i = ui_at(s, i)->parent) {
    const ui_node *n = ui_at(s, i);
    bool scope = is_scope(n) || (i == s->root && s->desc.on_demand);
    if (!scope || n->pass != pass) continue;
    const ui_node *first = first_in(s, n);
    if (first) return first->id;
  }
  return 0;
}

void ui_focus_settle(ui_surface *surface, uint64_t pass) {
  ui_node *opened = NULL;
  for (int i = 0; i < surface->popup_count; i++) {
    ui_popup *p = &surface->popups[i];
    ui_node *n = ui_node_by_id(surface, p->id);
    bool built = n && n->pass == pass;
    if (!built && p->opened < pass) { // The program stopped building it.
      ui_popup_pop_to(surface, i);
      break;
    }
    if (built && !p->shown) {
      p->shown = true;
      opened = n;
    }
  }
  const ui_node *wants = NULL;
  for (int i = 0; i < surface->order.count && !wants; i++) {
    const ui_node *n = ui_at(surface, surface->order.items[i]);
    if (n->born == pass && (n->decl.box.flags & SPFX_UI_AUTOFOCUS) && can_focus(n) &&
        (!opened || ui_within(n, opened)))
      wants = n;
  }
  if (!wants && opened) {
    wants = first_in(surface, opened);
    if (!wants && (opened->decl.box.flags & SPFX_UI_MODAL)) ui_focus_set(surface, 0);
  }
  if (wants) ui_focus_set(surface, wants->id);
  if (!surface->focus) return;
  const ui_node *focus = ui_node_by_id(surface, surface->focus);
  if (!focus || focus->pass != pass) ui_focus_set(surface, refuge(surface, focus, pass));
}

// ---- Popups ----

bool ui_focus_within(const ui_surface *surface, const ui_node *node) {
  const ui_node *at = ui_node_by_id(surface, surface->focus);
  // Popups lie in a layer of their own, so from each the way goes on where it was opened.
  for (int i = surface->popup_count; at && i-- > 0 && !ui_within(at, node);) {
    const ui_node *popup = ui_node_by_id(surface, surface->popups[i].id);
    if (popup && ui_within(at, popup)) at = ui_node_by_id(surface, surface->popups[i].from);
  }
  return at && ui_within(at, node);
}

int ui_popup_index(const ui_surface *surface, uint64_t id) {
  for (int i = 0; id && i < surface->popup_count; i++)
    if (surface->popups[i].id == id) return i;
  return -1;
}

const ui_popup *ui_modal(const ui_surface *surface) {
  for (int i = surface->popup_count - 1; i >= 0; i--)
    if (surface->popups[i].modal) return &surface->popups[i];
  return NULL;
}

void ui_popup_push(spfx_ui *ui, ui_surface *surface, uint64_t id, bool modal) {
  if (!id) return;
  int open = ui_popup_index(surface, id);
  if (open >= 0) {
    ui_popup_pop_to(surface, open + 1);
    return;
  }
  if (surface->popup_count == UI_MAX_POPUPS) {
    bas_report(ui->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "ui.too-many-popups",
                           .hint = "Close popups before opening more."},
               "A popup wasn't opened, because 16 are already open on this surface.");
    return;
  }
  surface->popups[surface->popup_count++] =
      (ui_popup){.id = id,
                 .focus_before = surface->focus,
                 .from = ui->building == surface ? ui_at(surface, ui->stack[ui->depth])->id : 0,
                 .opened = ui->pass,
                 .modal = modal};
  surface->dirty = true;
}

void ui_popup_pop_to(ui_surface *surface, int count) {
  if (count < 0) count = 0;
  if (surface->popup_count <= count) return;
  ui_focus_set(surface, surface->popups[count].focus_before);
  surface->popup_count = count;
  surface->dirty = true;
}

// ---- Shortcuts ----

// PRIMARY stands for whichever real key the platform sends with it.
static bool same_mods(uint8_t wanted, uint8_t pressed) {
  if (!(wanted & SPFX_UI_MOD_PRIMARY)) return wanted == (pressed & ~SPFX_UI_MOD_PRIMARY);
  if (!(pressed & SPFX_UI_MOD_PRIMARY)) return false;
  int extra = (pressed & ~SPFX_UI_MOD_PRIMARY) ^ (wanted & ~SPFX_UI_MOD_PRIMARY);
  return extra == 0 || extra == SPFX_UI_MOD_CTRL || extra == SPFX_UI_MOD_SUPER;
}

const ui_shortcut *ui_shortcut_for(const ui_surface *surface, const spfx_ui_event *event) {
  const ui_node *focus = ui_node_by_id(surface, surface->focus);
  const ui_popup *modal = ui_modal(surface);
  const ui_node *front = modal ? ui_node_by_id(surface, modal->id) : NULL;
  const ui_shortcut *best = NULL;
  uint32_t best_order = 0;
  for (int i = 0; i < surface->shortcuts.count; i++) {
    const ui_shortcut *k = &surface->shortcuts.items[i];
    if (k->key != event->key || !same_mods(k->mods, event->mods)) continue;
    const ui_node *scope = ui_node_by_id(surface, k->scope);
    if (!scope || scope->disabled) continue;
    bool global = scope->index == surface->root;
    if (!global && !(focus && ui_within(focus, scope))) continue;
    if (front && !ui_within(scope, front) && scope->order < front->order) continue; // Behind a dialog.
    if (best && scope->order <= best_order) continue;
    best = k;
    best_order = scope->order;
  }
  return best;
}

bool spfx_ui_shortcut(spfx_ui *ui, uint8_t mods, uint32_t key) {
  ui_surface *s = ui->building;
  BAS_ASSERT(s, "Shortcuts can only be asked about inside a build function.");
  if (!s || ui->ignored || !key) return false;
  if (key >= 'A' && key <= 'Z') key += 'a' - 'A';
  ui_shortcut k = {.scope = ui_at(s, ui->stack[ui->depth])->id, .key = key, .mods = mods};
  BAS_PUSH(ui->allocator, &s->shortcuts, k);
  const ui_shortcut *hit = &s->hit_shortcut;
  if (hit->key != key || hit->mods != mods || hit->scope != k.scope) return false;
  s->hit_shortcut = (ui_shortcut){0};
  return true;
}

// ---- Asked for by the program ----

void spfx_ui_focus(spfx_ui *ui, spfx_ui_id id) {
  ui_surface *s = ui->building;
  if (id.id && !ui_find_node(ui, id.id, &s)) return;
  if (s) {
    ui_focus_set(s, id.id);
    return;
  }
  for (int i = 0; i < UI_MAX_SURFACES; i++)
    if (ui->surfaces[i]) ui_focus_set(ui->surfaces[i], 0);
}

void spfx_ui_reveal(spfx_ui *ui, spfx_ui_id id) {
  ui_surface *s;
  if (!ui_find_node(ui, id.id, &s)) return;
  s->reveal = id.id;
  s->dirty = true;
}

bool spfx_ui_is_editing(const spfx_ui *ui) {
  for (int i = 0; i < UI_MAX_SURFACES; i++)
    if (ui->surfaces[i] && ui->surfaces[i]->was_editing) return true;
  return false;
}
