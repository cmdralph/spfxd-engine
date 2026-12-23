// The line under the scene: playing, what was tried, what is wrong, and the tools.
#include "look/parts.h"

#define ROOMY 780.0f // From this width on, every control of the bar fits with its words.
#define TIGHT 560.0f // Below this, only what can't be done anywhere else stays.

void look_pages_bar(look *l, float width) {
  bool playing = l->play != SES_EDITING, roomy = width >= ROOMY, tight = width < TIGHT;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "controls",
                                      .label = "Tools",
                                      .style = l->classes[LOOK_SIDE],
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_L),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(BAR_H)});
  look_transport(l, true, true);
  if (playing)
    spfx_ui_label(l->ui, "Playing a copy", &(spfx_ui_box){.id = "copy", .style = SPFX_UI_STYLE_MUTED});
  if (l->tried_count && !(tight && playing)) {
    look_gap(l, 8);
    spfx_ui_label(l->ui,
                  l->tried_count == 1 ? "1 value tried" : look_text(l, "%zu values tried", l->tried_count),
                  &(spfx_ui_box){.id = "tried", .style = SPFX_UI_STYLE_CHANGED});
    if (spfx_ui_button(l->ui, l->tried_count > 1 ? "Keep all" : "Keep",
                       &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK}))
      look_ask(l, LOOK_DO_KEEP_ALL, 0);
    if (spfx_ui_button(l->ui, l->tried_count > 1 ? "Discard all" : "Discard",
                       &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK}))
      look_ask(l, LOOK_DO_DISCARD_ALL, 0);
  }
  look_space(l);
  if (l->trouble_count &&
      spfx_ui_button(l->ui,
                     look_text(l,
                               !roomy                  ? "%zu"
                               : l->trouble_count == 1 ? "%zu problem"
                                                       : "%zu problems",
                               l->trouble_count),
                     &(spfx_ui_box){.id = "problems",
                                    .label = look_text(l, "%zu problems", l->trouble_count),
                                    .tip = look_tip(l, LOOK_DO_PROBLEM, "Show the next problem"),
                                    .icon = SPFX_UI_ICON_PROBLEM,
                                    .style = SPFX_UI_STYLE_QUIET}))
    look_ask(l, LOOK_DO_PROBLEM, 0);
  if (!playing) { // None of them does anything while the game runs.
    look_add_button(l);
    if (!tight) look_history(l);
    if (!tight) look_snap(l, false);
    if (roomy) look_zoom(l);
    look_scene_more(l);
  }
  spfx_ui_end(l->ui);
}
