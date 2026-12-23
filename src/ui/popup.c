// Popups and tooltips: boxes that lie over everything else. The core keeps the stack of open ones, places
// them inside the surface, closes them and gives the focus back; here is what opens and builds them.
#include "ui/widgets.h"

void ui_popup_show(spfx_ui *ui, uint64_t id, ui_place place, uint64_t beside, spfx_rect anchor) {
  ui_surface *s = ui->building;
  if (!s || !id) return;
  ui_popup_push(ui, s, id, false);
  int at = ui_popup_index(s, id);
  if (at < 0) return; // Too many are open, which has been said.
  ui_popup *p = &s->popups[at];
  p->place = (uint8_t)place;
  p->beside = beside;
  p->anchor = anchor;
}

void spfx_ui_popup_open(spfx_ui *ui, const char *name) {
  if (!ui->building || ui->ignored) return;
  ui_surface *s = ui->building;
  uint64_t id = ui_popup_id(ui, name);
  // This build was told of a click or a secondary click, not of a key: the popup goes where the pointer is.
  bool clicked = !s->focus_visible && s->released == s->signal_id && s->signal.activated;
  bool pointer = s->pointer_inside && s->signal_id && !s->routed.e.type && !s->routed.action &&
                 (clicked || (s->signal.context && s->signal.at_pointer));
  if (pointer) {
    ui_popup_show(ui, id, UI_PLACE_POINT, 0, (spfx_rect){s->pointer.x, s->pointer.y, 0, 0});
    return;
  }
  const ui_node *last = ui_node_by_id(s, ui->last);
  ui_popup_show(ui, id, UI_PLACE_APART, ui->last, last ? last->rect : (spfx_rect){0});
}

// The layer's padding, on top of the safe area, is what everything floating keeps from the window's edges.
static void keep_off_edges(ui_surface *s, const ui_node *floating) {
  ui_node *layer = ui_at(s, floating->parent);
  layer->decl.box.pad_x = layer->decl.box.pad_y = UI_TOKEN_SIZE(UI_XS);
}

float ui_popup_room(const spfx_ui *ui, const ui_surface *s, int axis) {
  spfx_rect safe = s->desc.safe_area; // Pixels; zero means all of it.
  float room = axis == UI_X ? s->size.x : s->size.y;
  if (safe.w > 0 && safe.h > 0) room = (axis == UI_X ? safe.w : safe.h) / s->scale;
  return BAS_MAX(room - 2 * spfx_ui_points(ui, UI_XS), 1.0f);
}

bool ui_popup_box(spfx_ui *ui, const char *name, const spfx_ui_box *given, ui_widget widget) {
  if (!ui->building || ui->ignored) return false;
  ui_surface *s = ui->building;
  uint64_t id = ui_popup_id(ui, name);
  int at = ui_popup_index(s, id);
  if (at < 0) return false;
  spfx_ui_box box = ui_box_or_empty(given);
  box.flags |= SPFX_UI_SCROLL_Y;
  if (box.pad_x.kind != SPFX_UI_SIZE_PT && box.pad_x.kind != SPFX_UI_SIZE_TOKEN)
    box.pad_x = UI_TOKEN_SIZE(UI_XS);
  if (box.pad_y.kind != SPFX_UI_SIZE_PT && box.pad_y.kind != SPFX_UI_SIZE_TOKEN)
    box.pad_y = UI_TOKEN_SIZE(UI_XS);
  float wide = ui_popup_room(ui, s, UI_X), high = ui_popup_room(ui, s, UI_Y);
  if (!(box.width.max > 0) || box.width.max > wide) box.width.max = wide;
  if (!(box.height.max > 0) || box.height.max > high) box.height.max = high;
  ui_node *n = ui_open(ui, &box, widget, name);
  if (!n->id) {
    ui_close(ui);
    return false;
  }
  keep_off_edges(s, n);
  ui_popup *p = &s->popups[at];
  p->modal = box.flags & SPFX_UI_MODAL;
  n->decl.place = p->modal ? (uint8_t)UI_PLACE_CENTER : p->place;
  n->decl.beside = p->beside;
  n->decl.anchor = p->anchor;
  return true;
}

bool spfx_ui_popup_begin(spfx_ui *ui, const char *name, const spfx_ui_box *box) {
  return ui_popup_box(ui, name, box, UI_W_POPUP);
}

void spfx_ui_popup_end(spfx_ui *ui) {
  ui_close(ui);
}

void spfx_ui_popup_close(spfx_ui *ui) {
  ui_surface *s = ui->building;
  if (!s || !s->popup_count) return;
  int at = s->popup_count - 1;
  // Inside a popup's content it means that one, with whatever it opened.
  for (int d = ui->depth; d > 0; d--) {
    const ui_node *n = ui_at(s, ui->stack[d]);
    int open = n->decl.widget == UI_W_POPUP || n->decl.widget == UI_W_MENU ? ui_popup_index(s, n->id) : -1;
    if (open < 0) continue;
    at = open;
    break;
  }
  ui_popup_pop_to(s, at);
}

// ---- Tooltips ----

// Kept on the surface's root box.
typedef struct ui_tip {
  uint64_t about;     // The box pointed at or focused.
  uint64_t dismissed; // It was pressed, so its tip stays away until another box is pointed at.
  uint64_t focus;     // With when the keyboard reached it.
  uint64_t focus_ns;
  uint64_t hidden_ns; // When the last tooltip went.
  bool shown, has_hidden;
} ui_tip;

static void tip_drop(spfx_ui *ui, void *state) {
  BAS_DELETE(ui->allocator, (ui_tip *)state);
}

// A tooltip keeps further from the window's edges than other popups do.
static void tip_placed(spfx_ui *ui, ui_surface *s, ui_node *n) {
  const ui_node *layer = ui_at(s, n->parent);                          // Its padding is the safe area.
  float margin = spfx_ui_points(ui, UI_S) - spfx_ui_points(ui, UI_XS); // The padding has the rest.
  float from[2], to[2];
  for (int axis = 0; axis < 2; axis++) {
    from[axis] = (float)layer->pad[axis][0] + margin;
    to[axis] = (float)(layer->size[axis] - layer->pad[axis][1]) - margin;
  }
  spfx_rect r = n->rect, a = n->decl.anchor;
  // Pushed up off the bottom it would lie on its own box, so it goes above that instead. One beside its box
  // only moves up.
  if (n->decl.place != UI_PLACE_BESIDE && r.y + r.h > to[UI_Y] && a.y - r.h >= from[UI_Y]) r.y = a.y - r.h;
  r.x = BAS_MAX(BAS_MIN(r.x, to[UI_X] - r.w), from[UI_X]);
  r.y = BAS_MAX(BAS_MIN(r.y, to[UI_Y] - r.h), from[UI_Y]);
  n->rect.x = floorf(r.x * s->scale) / s->scale;
  n->rect.y = floorf(r.y * s->scale) / s->scale;
}

static void tip_box(spfx_ui *ui, const ui_node *about) {
  // An item of an open menu has others below it, so its tip stands beside the menu.
  bool item =
      about->decl.widget == UI_W_MENU_ITEM && ui_at(ui->building, about->parent)->decl.widget == UI_W_MENU;
  float more = spfx_ui_points(ui, UI_S) - spfx_ui_points(ui, UI_XS);
  float room = ui_popup_room(ui, ui->building, UI_X) - 2 * more;
  spfx_ui_box box = {
      .id = "tip",
      .label = about->decl.box.tip,
      .text = about->decl.box.tip,
      .text_size = spfx_ui_points(ui, SPFX_UI_N_TEXT_S),
      .flags = SPFX_UI_WRAP | SPFX_UI_PASSTHROUGH,
      .width = {.kind = SPFX_UI_SIZE_FIT, .max = BAS_MAX(BAS_MIN(room, UI_TIP_W), 1.0f)},
      .pad_x = UI_TOKEN_SIZE(UI_S),
      .pad_y = UI_TOKEN_SIZE(UI_XS),
  };
  ui_node *n = ui_open(ui, &box, UI_W_TOOLTIP, about->decl.box.tip);
  if (n->id) {
    keep_off_edges(ui->building, n);
    spfx_rect r = about->rect;
    float out = UI_TIP_GAP + spfx_ui_points(ui, UI_XS);      // Past the menu's padding.
    n->decl.place = item ? UI_PLACE_BESIDE : UI_PLACE_BELOW; // The other side when there's no room.
    n->decl.anchor = item ? (spfx_rect){r.x - out, r.y, r.w + 2 * out, r.h}
                          : (spfx_rect){r.x, r.y - UI_TIP_GAP, r.w, r.h + 2 * UI_TIP_GAP};
    n->decl.placed = tip_placed;
  }
  ui_close(ui);
}

void ui_tooltip(spfx_ui *ui) {
  ui_surface *s = ui->building;
  if (!s) return;
  ui_tip *t = ui_widget_state(ui, ui_at(s, s->root), sizeof(*t), tip_drop);
  uint64_t focus = s->focus_visible ? s->focus : 0;
  if (focus != t->focus) {
    t->focus = focus;
    t->focus_ns = ui->now_ns;
  }
  // The pointer's box comes first; without one, the box the keyboard is on. In a menu, keys that took over
  // come first too: the pointer merely lies there.
  const ui_node *walked = focus && !s->pointer_led ? ui_node_by_id(s, focus) : NULL;
  bool pointed = s->over && !(walked && walked->decl.widget == UI_W_MENU_ITEM);
  uint64_t target = pointed ? s->over : focus;
  uint64_t since = pointed ? s->over_since_ns : t->focus_ns;
  if (s->active) {
    t->dismissed = t->about;
  } else {
    if (target != t->dismissed) t->dismissed = 0;
    t->about = target;
  }

  const ui_node *about = s->active || !target || target == t->dismissed ? NULL : ui_node_by_id(s, target);
  bool wanted = about && about->pass == ui->pass && about->decl.box.tip && about->decl.box.tip[0];
  // Not while the menu or submenu that the item opened shows: the tip would lie over it.
  if (wanted && about->decl.widget == UI_W_MENU_ITEM && (about->decl.state & UI_IS_EXPANDED)) wanted = false;
  // Nor to say again what can be read in full. The last layout gave the text a limit if it didn't fit.
  if (wanted && about->decl.box.text && !about->text_limit &&
      !strcmp(about->decl.box.tip, about->decl.box.text))
    wanted = false;
  bool show = false;
  if (wanted) {
    bool warm = t->shown || (t->has_hidden && ui->now_ns - t->hidden_ns <= UI_TIP_WARM_NS);
    uint64_t due = since + (warm ? 0 : ui_duration_ns(ui, SPFX_UI_D_TIP_DELAY));
    show = ui->now_ns >= due;
    if (!show) ui_wake_at(ui, due);
  }
  if (t->shown && !show) {
    t->hidden_ns = ui->now_ns;
    t->has_hidden = true;
  }
  t->shown = show;
  if (show) tip_box(ui, about);
}
