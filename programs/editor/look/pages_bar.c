// The line under the scene. While editing: playing, what was tried, what is wrong, and the tools. While the
// game runs, the tools leave, because none of them does anything then (docs/design/pages.md).
#include "look/parts.h"

#include <math.h>

#define NUMBER_W     56.0f // The room of the size of a step, and of the zoom (parts.c).
#define WORD_W       80.0f // More than "problem" and "problems" take.
#define VALUES_W     60.0f // More than "values" takes.
#define COPY_IN_TEXT 8.0f  // More than "Playing a copy" takes, in heights of its text.

// What leaves a line that is too narrow, one after the other. "Playing a copy" is only there while the game
// runs, the four after it only while editing.
typedef enum leaves {
  LEAVES_COPY = 1, // The button says Stop, which says it too.
  LEAVES_ZOOM,
  LEAVES_STEP,    // The size of a step.
  LEAVES_HISTORY, // Undo and redo.
  LEAVES_SNAP,    // The magnet.
  LEAVES_WORD,    // The word behind the number of problems.
  LEAVES_VALUES   // "values", which leaves "2 tried".
} leaves;

// How much room it takes to have back what left at this level. 0 if it isn't there at all just now.
static float freed_by(look *l, int level) {
  float control = spfx_ui_points(l->ui, SPFX_UI_N_CONTROL_H), gap = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S);
  bool playing = l->play != SES_EDITING;
  switch (level) {
  case LEAVES_COPY: return playing ? COPY_IN_TEXT * spfx_ui_points(l->ui, SPFX_UI_N_TEXT_M) + gap : 0;
  case LEAVES_ZOOM:
  case LEAVES_STEP: return playing ? 0 : NUMBER_W + gap;
  case LEAVES_HISTORY: return playing ? 0 : 2 * (control + gap);
  case LEAVES_SNAP: return playing ? 0 : control + gap;
  case LEAVES_WORD: return l->trouble_count ? WORD_W : 0;
  default: return l->tried_count ? VALUES_W : 0;
  }
}

// Takes up what is left, and says by how little or much the line misses. Measured in the last build.
static void room(look *l) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "room",
                                     .width = SPFX_UI_GROW,
                                     .height = LOOK_TOKEN(CONTROL_H),
                                     .role = SPFX_UI_ROLE_HIDDEN});
  l->bar_room = spfx_ui_last_id(l->ui);
  spfx_rect space = spfx_ui_rect_of(l->ui, l->bar_room);
  l->bar_was = space.w;
  if (space.h <= 0) return; // Not laid out yet.
  int level = l->bar_level;
  if (space.w < 1 && level < LEAVES_VALUES)
    level++;
  else if (level > 0 && space.w >= freed_by(l, level) + 1)
    level--;
  if (level == l->bar_level) return;
  l->bar_level = level;
  spfx_ui_invalidate(l->ui, l->screen);
}

// What stands in the line may have become shorter since, and nothing else would look again.
bool look_bar_moved(const look *l) {
  return l->built_way == LOOK_PAGES && l->bar_room.id &&
         fabsf(spfx_ui_rect_of(l->ui, l->bar_room).w - l->bar_was) > 0.5f;
}

static void tried(look *l) {
  if (!l->tried_count) return;
  look_gap(l, 8);
  const char *all = l->tried_count == 1 ? "1 value tried" : look_text(l, "%zu values tried", l->tried_count);
  spfx_ui_label(l->ui, l->bar_level < LEAVES_VALUES ? all : look_text(l, "%zu tried", l->tried_count),
                &(spfx_ui_box){.id = "tried", .label = all, .style = SPFX_UI_STYLE_CHANGED});
  if (l->tried_count == 1 && look_pages_says(l, 0)) return; // Its sentence has both ways out: said once.
  if (spfx_ui_button(l->ui, l->tried_count > 1 ? "Keep all" : "Keep",
                     &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK}))
    look_ask(l, LOOK_DO_KEEP_ALL, 0);
  if (spfx_ui_button(l->ui, l->tried_count > 1 ? "Discard all" : "Discard",
                     &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK}))
    look_ask(l, LOOK_DO_DISCARD_ALL, 0);
}

static void problems(look *l) {
  if (!l->trouble_count) return;
  bool unseen = look_unseen(l); // Red only until it has been looked at.
  const char *all = l->trouble_count == 1 ? "1 problem" : look_text(l, "%zu problems", l->trouble_count);
  bool short_of_room = l->bar_level >= LEAVES_WORD;
  if (spfx_ui_button(l->ui, short_of_room ? look_text(l, "%zu", l->trouble_count) : all,
                     &(spfx_ui_box){.id = "problems",
                                    .label = all,
                                    .tip = look_tip(l, LOOK_DO_PROBLEM, "Show the next problem"),
                                    .icon = SPFX_UI_ICON_PROBLEM,
                                    .style = unseen ? l->classes[LOOK_ALARM_BUTTON] : SPFX_UI_STYLE_QUIET}))
    look_ask(l, LOOK_DO_PROBLEM, 0);
}

static void tools(look *l) {
  look_add_button(l);
  if (l->bar_level < LEAVES_HISTORY) look_history(l);
  if (l->bar_level < LEAVES_STEP) {
    look_snap(l, true); // The step is there always, dimmed while nothing snaps, so there is no hole.
    if (l->bar_level < LEAVES_ZOOM) look_zoom(l);
  } else if (l->bar_level < LEAVES_SNAP) {
    look_icon_button(l, SPFX_UI_ICON_SNAP, "Snap to steps", LOOK_DO_SNAP, ses_view_snap(l->ses) > 0);
  }
  look_scene_more(l);
}

void look_pages_bar(look *l) {
  bool playing = l->play != SES_EDITING;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "controls",
                                      .label = "Tools",
                                      .style = l->classes[LOOK_SIDE],
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_L),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(BAR_H),
                                      .flags = SPFX_UI_CLIP});
  look_transport(l, true, true);
  if (playing) {
    if (l->bar_level < LEAVES_COPY)
      spfx_ui_label(l->ui, "Playing a copy", &(spfx_ui_box){.id = "copy", .style = SPFX_UI_STYLE_MUTED});
    spfx_ui_label(l->ui, look_play_time(l),
                  &(spfx_ui_box){.id = "time", .style = SPFX_UI_STYLE_MUTED, .flags = SPFX_UI_TABULAR});
  }
  tried(l);
  room(l);
  problems(l);
  if (!playing) tools(l);
  spfx_ui_end(l->ui);
}
