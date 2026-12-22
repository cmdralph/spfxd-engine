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
  bool pointer = !s->focus_visible && s->pointer_inside && s->signal_id && !s->routed.e.type &&
                 !s->routed.action &&
                 ((s->released == s->signal_id && s->signal.activated) || s->signal.context);
  if (pointer) {
    ui_popup_show(ui, id, UI_PLACE_POINT, 0, (spfx_rect){s->pointer.x, s->pointer.y, 0, 0});
    return;
  }
  const ui_node *last = ui_node_by_id(s, ui->last);
  ui_popup_show(ui, id, UI_PLACE_BELOW, ui->last, last ? last->rect : (spfx_rect){0});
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
  float wide = BAS_MAX(s->size.x - UI_SCREEN_MARGIN, 1.0f);
  float high = BAS_MAX(s->size.y - UI_SCREEN_MARGIN, 1.0f);
  if (!(box.width.max > 0) || box.width.max > wide) box.width.max = wide;
  if (!(box.height.max > 0) || box.height.max > high) box.height.max = high;
  ui_node *n = ui_open(ui, &box, widget, name);
  if (!n->id) {
    ui_close(ui);
    return false;
  }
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

static void tip_box(spfx_ui *ui, const ui_node *about) {
  spfx_ui_box box = {
      .text = about->decl.box.tip,
      .text_size = spfx_ui_points(ui, SPFX_UI_N_TEXT_S),
      .flags = SPFX_UI_WRAP | SPFX_UI_PASSTHROUGH,
      .width = {.kind = SPFX_UI_SIZE_FIT, .max = UI_TIP_W},
      .pad_x = UI_TOKEN_SIZE(UI_S),
      .pad_y = UI_TOKEN_SIZE(UI_XS),
  };
  ui_node *n = ui_open(ui, &box, UI_W_TOOLTIP, "tip");
  if (n->id) {
    spfx_rect r = about->rect;
    n->decl.place = UI_PLACE_BELOW; // Above it when there's no room.
    n->decl.anchor = (spfx_rect){r.x, r.y - UI_TIP_GAP, r.w, r.h + 2 * UI_TIP_GAP};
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
  // The pointer's box comes first; without one, the box the keyboard is on.
  uint64_t target = s->over ? s->over : focus;
  uint64_t since = s->over ? s->over_since_ns : t->focus_ns;
  if (s->active) {
    t->dismissed = t->about;
  } else {
    if (target != t->dismissed) t->dismissed = 0;
    t->about = target;
  }

  const ui_node *about = s->active || !target || target == t->dismissed ? NULL : ui_node_by_id(s, target);
  bool wanted = about && about->pass == ui->pass && about->decl.box.tip && about->decl.box.tip[0];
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
