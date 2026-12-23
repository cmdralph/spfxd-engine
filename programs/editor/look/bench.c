// Workbench: everything has one place and nothing ever moves. Its idea is the table on the right, which shows
// the running value beside the saved one (docs/design/bench.md). This file has the top bar, the outline and
// how the window is shared out; the table is in bench_table.c and the strip in strip.c.
#include "look/parts.h"

#define OUTLINE_LEAST    180.0f
#define OUTLINE_MOST     400.0f
#define PROPERTIES_LEAST 280.0f
#define PROPERTIES_MOST  520.0f
#define SCENE_LEAST      320.0f // What a person dragged wins only as long as the scene keeps this.
#define STRIP_LEAST      100.0f
#define STRIP_AS_IT_IS   180.0f
#define NAME_MOST        200.0f
#define BAR_APART        16.0f // What the two ends of the top bar keep from Play in its middle.
#define STEP_W           56.0f
#define WIDEST_WORD      "Playing a copy 1:00:00"

typedef struct panels {
  float outline, properties;
} panels;

// The widths a window of this width comes with.
static panels as_it_comes(float window) {
  if (window < 1280) return (panels){180, 280};
  if (window < 1440) return (panels){200, 312};
  return (panels){232, 344};
}

static float between(float value, float least, float most) {
  return fminf(fmaxf(value, least), fmaxf(most, least));
}

// What a person dragged, or else what the window comes with, cut down so that the scene keeps its least.
static panels widths_for(const look *l, float window) {
  panels out = as_it_comes(window);
  if (l->side[LOOK_BENCH][0] > 0) out.outline = l->side[LOOK_BENCH][0];
  if (l->side[LOOK_BENCH][1] > 0) out.properties = l->side[LOOK_BENCH][1];
  out.outline = between(out.outline, OUTLINE_LEAST, OUTLINE_MOST);
  out.properties = between(out.properties, PROPERTIES_LEAST, PROPERTIES_MOST);
  float dividers = 2 * spfx_ui_points(l->ui, SPFX_UI_N_BORDER_W);
  float over = out.outline + out.properties + dividers + SCENE_LEAST - window;
  float spare = (out.outline - OUTLINE_LEAST) + (out.properties - PROPERTIES_LEAST);
  if (over <= 0 || spare <= 0) return out;
  float part = fminf(over / spare, 1);
  out.outline = floorf(out.outline - (out.outline - OUTLINE_LEAST) * part);
  out.properties = floorf(out.properties - (out.properties - PROPERTIES_LEAST) * part);
  return out;
}

// A divider that keeps what a person drags it to, and forgets it on a double click.
static void divider(look *l, const char *name, spfx_ui_align panel, float *kept, float now, float least,
                    float most) {
  float before = *kept;
  look_divider(l, name, panel, kept, now, least, fmaxf(most, least));
  if (*kept != before) spfx_ui_invalidate(l->ui, l->screen); // What was built before it has the old size.
}

// ---- Top ----

// "Unsaved", or "Playing a copy 0:12": the words and the time in boxes of their own, so that the words are
// found as in the other arrangements. The gap between them is as wide as a space.
static void state_word(look *l) {
  bool playing = l->play != SES_EDITING;
  if (!playing && !ses_unsaved(l->ses)) return;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "state", .layout = SPFX_UI_ROW, .gap = LOOK_TOKEN(SPACE_XS)});
  spfx_ui_label(l->ui, playing ? "Playing a copy" : "Unsaved",
                &(spfx_ui_box){.id = "word", .style = l->classes[LOOK_SMALL]});
  if (playing)
    spfx_ui_label(l->ui, look_play_time(l),
                  &(spfx_ui_box){.id = "time", .style = l->classes[LOOK_SMALL], .flags = SPFX_UI_TABULAR});
  spfx_ui_end(l->ui);
}

// Which of the two things that may leave the top bar still fit beside Play, which stays in the middle. It is
// reckoned from the widest words there can be, never from the ones there are, so that nothing flickers. The
// widths are those of the build before.
static bool fits(const look *l, float window, float side) {
  float pad = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_M);
  return pad + side + BAR_APART <= window / 2 - l->bar_transport / 2;
}

static void top(look *l, float window) {
  bool word = fits(l, window, l->bar_left), step = fits(l, window, l->bar_right);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "top",
                                      .label = "Tools",
                                      .layout = SPFX_UI_STACK,
                                      .style = l->classes[LOOK_SIDE],
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(BAR_H),
                                      .pad_x = LOOK_TOKEN(SPACE_M)});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "scene name",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .anchor = SPFX_UI_LEFT});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                     .icon = SPFX_UI_ICON_SCENE,
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_id kind = spfx_ui_last_id(l->ui);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "which", .layout = SPFX_UI_ROW, .align = SPFX_UI_CENTER});
  look_scene_name(l, NAME_MOST);
  spfx_ui_end(l->ui);
  spfx_ui_id which = spfx_ui_last_id(l->ui);
  if (word) state_word(l);
  spfx_ui_end(l->ui);
  // Never seen: it is only there to be measured.
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "widest",
                                     .text = WIDEST_WORD,
                                     .style = l->classes[LOOK_SMALL],
                                     .role = SPFX_UI_ROLE_HIDDEN,
                                     .flags = SPFX_UI_TABULAR | SPFX_UI_PASSTHROUGH,
                                     .fade = 1});
  spfx_ui_id widest = spfx_ui_last_id(l->ui);

  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "middle", .layout = SPFX_UI_ROW, .anchor = SPFX_UI_MIDDLE});
  look_transport(l, true, true);
  spfx_ui_end(l->ui);
  spfx_ui_id middle = spfx_ui_last_id(l->ui);

  float gap = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_XS);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "view",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = SPFX_UI_PT(gap),
                                      .anchor = SPFX_UI_RIGHT});
  look_history(l);
  float apart = fmaxf(8 - 2 * gap, 0); // With the gaps on both sides, 8 between two groups.
  look_gap(l, apart);
  look_icon_button(l, SPFX_UI_ICON_GRID, NULL, LOOK_DO_GRID, l->grid);
  if (step)
    look_snap(l, true);
  else
    look_icon_button(l, SPFX_UI_ICON_SNAP, "Snap to steps", LOOK_DO_SNAP, ses_view_snap(l->ses) > 0);
  look_gap(l, apart);
  bool deep = ses_view_get_mode(l->ses) == SES_VIEW_3D;
  if (spfx_ui_button(
          l->ui, deep ? "3D" : "2D",
          &(spfx_ui_box){.id = "mode",
                         .tip = look_tip(l, LOOK_DO_MODE, deep ? "Look at it flat" : "Look at it in depth"),
                         .style = SPFX_UI_STYLE_QUIET,
                         .flags = look_can(l, LOOK_DO_MODE, NULL) ? 0 : SPFX_UI_DISABLED}))
    look_ask(l, LOOK_DO_MODE, 0);
  look_zoom(l);
  look_gap(l, apart);
  look_scene_more(l);
  spfx_ui_end(l->ui);
  spfx_ui_id view = spfx_ui_last_id(l->ui);
  spfx_ui_end(l->ui);

  spfx_rect first = spfx_ui_rect_of(l->ui, kind), last = spfx_ui_rect_of(l->ui, which);
  float transport = spfx_ui_rect_of(l->ui, middle).w;
  float left =
      last.x + last.w - first.x + spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S) + spfx_ui_rect_of(l->ui, widest).w;
  float right = spfx_ui_rect_of(l->ui, view).w + (l->bar_no_step ? STEP_W + gap : 0);
  l->bar_no_step = !step;
  if (transport == l->bar_transport && left == l->bar_left && right == l->bar_right) return;
  l->bar_transport = transport;
  l->bar_left = left;
  l->bar_right = right;
  spfx_ui_invalidate(l->ui, l->screen);
}

// ---- Left ----

static void outline(look *l, float width) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "left",
                                      .label = "Outline",
                                      .style = l->classes[LOOK_SIDE],
                                      .width = SPFX_UI_PT(width),
                                      .height = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "tools",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .pad_x = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(BAR_H)});
  look_filter(l);
  look_add_button(l);
  spfx_ui_end(l->ui);
  spfx_ui_separator(l->ui);
  look_outline(l, &(spfx_ui_box){.width = SPFX_UI_GROW,
                                 .height = SPFX_UI_GROW,
                                 .pad_x = LOOK_TOKEN(SPACE_XS),
                                 .pad_y = LOOK_TOKEN(SPACE_XS)});
  spfx_ui_end(l->ui);
}

// ---- All of it ----

void look_bench(look *l) {
  spfx_window_info info = spfx_get_window(l->app);
  float window = (float)info.width / l->zoom, height = (float)info.height / l->zoom;
  panels wide = widths_for(l, window);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "bench", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  top(l, window);
  spfx_ui_separator(l->ui);
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = "body", .layout = SPFX_UI_ROW, .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  outline(l, wide.outline);
  float dividers = 2 * spfx_ui_points(l->ui, SPFX_UI_N_BORDER_W);
  divider(l, "Width of the outline", SPFX_UI_START, &l->side[LOOK_BENCH][0], wide.outline, OUTLINE_LEAST,
          fminf(OUTLINE_MOST, window - wide.properties - SCENE_LEAST - dividers));
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  divider(l, "Width of the properties", SPFX_UI_END, &l->side[LOOK_BENCH][1], wide.properties,
          PROPERTIES_LEAST, fminf(PROPERTIES_MOST, window - wide.outline - SCENE_LEAST - dividers));
  look_bench_table(l, wide.properties);
  spfx_ui_end(l->ui);

  float most = fmaxf(floorf(height / 2), STRIP_LEAST);
  float open = between(l->strip > 0 ? l->strip : STRIP_AS_IT_IS, STRIP_LEAST, most);
  if (l->strip_open)
    divider(l, "Height of the problems", SPFX_UI_END, &l->strip, open, STRIP_LEAST, most);
  else
    spfx_ui_separator(l->ui);
  look_strip(l, open);
  spfx_ui_end(l->ui);
}
