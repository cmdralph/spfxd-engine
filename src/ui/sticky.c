// Headings that stay at the top of what scrolls (SPFX_UI_STICKY): where the layout puts one, the order that
// draws it over what passes under it, and how much of the view it hides from what is scrolled to.
#include "ui/internal.h"

void ui_stick(const ui_surface *s, ui_node *n) {
  n->sticks = 0;
  if (!(n->decl.box.flags & SPFX_UI_STICKY) || !n->parent) return;
  uint32_t i = n->parent;
  while (i && !(ui_at(s, i)->decl.box.flags & SPFX_UI_SCROLL_Y)) i = ui_at(s, i)->parent;
  if (!i) return;
  n->sticks = i;
  const ui_node *view = ui_at(s, i), *section = ui_at(s, n->parent);
  double top = view->pos[UI_Y];
  // A child of the scrolling box itself has no end to be pushed out by: the box's own content never ends.
  if (section != view) {
    double end = section->pos[UI_Y] + section->size[UI_Y] - section->pad[UI_Y][1];
    top = BAS_MIN(top, end - n->size[UI_Y]);
  }
  if (top > n->pos[UI_Y]) n->pos[UI_Y] = top;
}

static void paint(spfx_ui *ui, ui_surface *s, uint32_t index);

// Appends the boxes waiting from `from` that stick to `scroller`, and keeps those of a box further out.
static void paint_waiting(spfx_ui *ui, ui_surface *s, uint32_t scroller, int from) {
  int kept = from;
  for (int k = from; k < s->waiting.count; k++) { // Which may make more wait.
    uint32_t waits = s->waiting.items[k];
    if (ui_at(s, waits)->sticks == scroller)
      paint(ui, s, waits);
    else
      s->waiting.items[kept++] = waits;
  }
  s->waiting.count = kept;
}

// Appends a box and what it holds. A sticky one waits until the rest of its scrolling box has been appended.
static void paint(spfx_ui *ui, ui_surface *s, uint32_t index) {
  s->painted.items[s->painted.count++] = index;
  int from = s->waiting.count;
  for (uint32_t i = ui_at(s, index)->first_child; i; i = ui_at(s, i)->next) {
    if (ui_at(s, i)->sticks) {
      BAS_PUSH(ui->allocator, &s->waiting, i);
      continue;
    }
    paint(ui, s, i);
  }
  paint_waiting(ui, s, index, from);
}

void ui_paint_order(spfx_ui *ui, ui_surface *s) {
  s->painted.count = s->waiting.count = 0;
  bool any = false;
  for (int i = 0; i < s->order.count && !any; i++) any = ui_at(s, s->order.items[i])->sticks != 0;
  if (!any) return; // The order of the tree does.
  BAS_RESERVE(ui->allocator, &s->painted, s->order.count);
  paint(ui, s, s->root);
}

double ui_sticky_cover(const ui_surface *s, const ui_node *node, uint32_t scroller) {
  double most = 0;
  for (const ui_node *n = node; n->parent && n->index != scroller; n = ui_at(s, n->parent)) {
    if (n->sticks == scroller) return 0; // It is in a heading itself.
    for (uint32_t i = ui_at(s, n->parent)->first_child; i && i != n->index; i = ui_at(s, i)->next) {
      const ui_node *before = ui_at(s, i);
      if (before->sticks == scroller) most = BAS_MAX(most, before->size[UI_Y]);
    }
  }
  return most;
}
