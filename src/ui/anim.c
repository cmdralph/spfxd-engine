// Time: eased values, the built-in fades and when a surface wants to be built again.
#include "ui/internal.h"

void ui_wake_at(spfx_ui *ui, uint64_t time_ns) {
  if (ui->building) ui->building->wake_ns = BAS_MIN(ui->building->wake_ns, time_ns);
}

uint64_t ui_duration_ns(const spfx_ui *ui, spfx_ui_duration duration) {
  if ((unsigned)duration >= SPFX_UI_D_COUNT) return 0;
  return (uint64_t)ui->scheme->theme.duration_ms[ui->scheme->prefs.reduced_motion][duration] * 1000000u;
}

// Quick at first and soft at the end.
static float curve(float t) {
  float rest = 1 - t;
  return 1 - rest * rest * rest;
}

static float animation_value(const ui_animation *a, uint64_t now) {
  uint64_t gone = now > a->start_ns ? now - a->start_ns : 0;
  if (gone >= a->length_ns) return a->to;
  return a->from + (a->to - a->from) * curve((float)((double)gone / (double)a->length_ns));
}

float spfx_ui_animate(spfx_ui *ui, spfx_ui_id id, uint32_t channel, float target, spfx_ui_duration duration) {
  if (!isfinite(target)) target = 0;
  ui_surface *surface;
  ui_node *node = ui_find_node(ui, id.id, &surface);
  if (!node) return target;
  ui_animation *a = node->animations;
  while (a && a->channel != channel) a = a->next;
  if (!a) { // Starts where it's going, so a screen doesn't move when it first appears.
    a = BAS_NEW(ui->allocator, ui_animation);
    *a = (ui_animation){.next = node->animations, .channel = channel, .from = target, .to = target};
    node->animations = a;
  }
  // The clock is the same for every pass of an update, so repeating the call changes nothing.
  float value = animation_value(a, ui->now_ns);
  if (target != a->to) {
    a->from = value;
    a->to = target;
    a->start_ns = ui->now_ns;
    const ui_scheme *before = ui_scheme_use(ui, surface);
    a->length_ns = ui_duration_ns(ui, duration);
    ui->scheme = before;
    value = animation_value(a, ui->now_ns);
  }
  if (value != a->to) surface->wake_ns = 0;
  return value;
}

static bool fade_to(float *value, float target, float step) {
  if (*value < target)
    *value = BAS_MIN(*value + step, target);
  else if (*value > target)
    *value = BAS_MAX(*value - step, target);
  return *value != target;
}

#define BAR_LINGER_NS 1000000000ull // A scrollbar stays this long after the last movement.

static bool fade_bars(const spfx_ui *ui, ui_surface *surface, ui_node *n, const ui_node *under, float step) {
  if (n->scroll[UI_X] != n->scroll_seen[UI_X] || n->scroll[UI_Y] != n->scroll_seen[UI_Y]) {
    memcpy(n->scroll_seen, n->scroll, sizeof(n->scroll));
    n->scrolled_ns = ui->now_ns;
  }
  bool held = surface->bar_node == n->id, over = held || (under && ui_within(under, n));
  bool recent = n->scrolled_ns && ui->now_ns - n->scrolled_ns < BAR_LINGER_NS;
  if (recent && !over) surface->wake_ns = BAS_MIN(surface->wake_ns, n->scrolled_ns + BAR_LINGER_NS);
  bool moving = fade_to(&n->bar_t, over || recent, step);
  for (int axis = 0; axis < 2; axis++) {
    bool on = held ? surface->bar_axis == axis : under == n && surface->under_bar == axis + 1;
    moving |= fade_to(&n->bar_hot_t[axis], on, step);
  }
  return moving;
}

void ui_fade(spfx_ui *ui, ui_surface *surface) {
  // The first step after a rest covers no time, or the fade would be over before it was seen.
  double gone =
      surface->fading && ui->now_ns > surface->fade_ns ? (double)(ui->now_ns - surface->fade_ns) : 0;
  double length = (double)ui_duration_ns(ui, SPFX_UI_D_HOVER);
  float step = length > 0 ? (float)BAS_MIN(gone / length, 1.0) : 1;
  double shown_length = (double)ui_duration_ns(ui, SPFX_UI_D_FADE);
  float shown = shown_length > 0 ? (float)BAS_MIN(gone / shown_length, 1.0) : 1;
  const ui_node *under = ui_node_by_id(surface, surface->under);
  // A pointer that only rests there chose nothing, and what the keys chose has to be the only thing that
  // looks chosen. What it holds down stays pressed.
  const ui_node *pointed = surface->pointer_led ? under : NULL;
  bool moving = false;
  for (int i = 0; i < surface->order.count; i++) {
    ui_node *n = ui_at(surface, surface->order.items[i]);
    if (n->shown_t < 1) moving |= fade_to(&n->shown_t, 1, shown);
    if (n->decl.box.flags & (SPFX_UI_SCROLL_X | SPFX_UI_SCROLL_Y))
      moving |= fade_bars(ui, surface, n, pointed, shown);
    bool over = under && ui_hovered(surface, n), hot = over && pointed,
         held = over && n->id == surface->active;
    if (!hot && n->hover_t == 0 && n->press_t == 0) continue;
    moving |= fade_to(&n->hover_t, hot, step);
    moving |= fade_to(&n->press_t, held, step);
  }
  surface->fading = moving;
  surface->fade_ns = ui->now_ns;
  if (moving) surface->wake_ns = 0;
}
