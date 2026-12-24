// The components all three arrangements are made of: buttons, the play control, a problem, a tried value.
#include "look/parts.h"

void look_space(look *l) {
  spfx_ui_spacer(l->ui);
}

void look_gap(look *l, float points) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "gap",
                                     .width = SPFX_UI_PT(points),
                                     .height = SPFX_UI_PT(points),
                                     .role = SPFX_UI_ROLE_HIDDEN});
}

bool look_icon_button(look *l, spfx_ui_icon icon, const char *name, look_do what, bool on) {
  if (!name) name = look_words(l, what);
  bool pressed =
      spfx_ui_button(l->ui, NULL,
                     &(spfx_ui_box){.id = look_action_of(what)->id,
                                    .label = name,
                                    .tip = look_tip(l, what, name),
                                    .icon = (uint8_t)icon,
                                    .style = on ? l->classes[LOOK_ROW_CHOSEN] : SPFX_UI_STYLE_QUIET,
                                    .width = LOOK_TOKEN(CONTROL_H),
                                    .justify = SPFX_UI_CENTER,
                                    .text_align = SPFX_UI_CENTER,
                                    .pad_x = SPFX_UI_PT(1),
                                    .flags = look_can(l, what, NULL) ? 0 : SPFX_UI_DISABLED});
  if (pressed) look_ask(l, what, 0);
  return pressed;
}

void look_transport(look *l, bool all, bool words) {
  bool editing = l->play == SES_EDITING;
  const char *name = look_words(l, LOOK_DO_PLAY);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "transport",
                                      .label = "Play controls",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS)});
  if (spfx_ui_button(l->ui, words ? name : NULL,
                     &(spfx_ui_box){.id = "play",
                                    .label = name,
                                    .tip = look_tip(l, LOOK_DO_PLAY,
                                                    editing ? "Play a copy of the scene"
                                                            : "Stop and go back to editing"),
                                    .icon = editing ? SPFX_UI_ICON_PLAY : SPFX_UI_ICON_STOP,
                                    .style = editing ? SPFX_UI_STYLE_PRIMARY : l->classes[LOOK_STOP],
                                    .text_align = SPFX_UI_CENTER,
                                    .width = SPFX_UI_PT(words ? 76 : 40)}))
    look_ask(l, LOOK_DO_PLAY, 0);
  if (all || !editing) {
    bool paused = l->play == SES_PAUSED;
    look_icon_button(l, paused ? SPFX_UI_ICON_PLAY : SPFX_UI_ICON_PAUSE, NULL, LOOK_DO_PAUSE, paused);
    look_icon_button(l, SPFX_UI_ICON_STEP, NULL, LOOK_DO_STEP, false);
  }
  spfx_ui_end(l->ui);
}

void look_history(look *l) {
  look_icon_button(l, SPFX_UI_ICON_UNDO, NULL, LOOK_DO_UNDO, false);
  look_icon_button(l, SPFX_UI_ICON_REDO, NULL, LOOK_DO_REDO, false);
}

// The size of a step and the zoom have a place of their own, as wide as their longest number, so that nothing
// beside them moves. In it, the number is as wide as it is, or its unit would stand far from it.
static void number_begin(look *l, const char *id) {
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = id, .layout = SPFX_UI_ROW, .align = SPFX_UI_CENTER, .width = SPFX_UI_PT(56)});
}

void look_snap_switch(look *l) {
  float now = ses_view_snap(l->ses);
  if (now > 0) l->snap_step = now;
  ses_view_set_snap(l->ses, now > 0 ? 0 : l->snap_step);
}

float look_snap_size(const look *l) {
  float now = ses_view_snap(l->ses);
  return now > 0 ? now : l->snap_step;
}

void look_snap_by(look *l, float size) {
  l->snap_step = size;
  ses_view_set_snap(l->ses, size);
}

static void snap_step(look *l) {
  bool on = ses_view_snap(l->ses) > 0, editing = l->play == SES_EDITING;
  double step = (double)look_snap_size(l);
  number_begin(l, "step");
  uint32_t did = spfx_ui_number(
      l->ui, "Size of a step", &step,
      &(spfx_ui_number_desc){.box = {.tip = "How large a step is. Drag, or type a number",
                                     .style = l->classes[LOOK_CELL],
                                     .width = {.kind = SPFX_UI_SIZE_FIT, .min = 8, .max = 56},
                                     .flags = SPFX_UI_TABULAR | (on && editing ? 0 : SPFX_UI_DISABLED)},
                             .min = 0.01,
                             .max = 100,
                             .step = 0.05,
                             .unit = "m"});
  spfx_ui_end(l->ui);
  if (!on || !(did & (SPFX_UI_EDIT_CHANGED | SPFX_UI_EDIT_CANCELLED))) return;
  look_snap_by(l, (float)step);
}

void look_snap(look *l, bool always) {
  bool on = ses_view_snap(l->ses) > 0;
  // One that comes and goes stands in front, so that the button stays under the hand that pressed it.
  if (on && !always) snap_step(l);
  look_icon_button(l, SPFX_UI_ICON_SNAP, "Snap to steps", LOOK_DO_SNAP, on);
  if (always) snap_step(l);
}

void look_zoom(look *l) {
  bool editing = l->play == SES_EDITING;
  double percent = round((double)ses_view_zoom(l->ses) * 100);
  number_begin(l, "zoom");
  uint32_t phases = spfx_ui_number(
      l->ui, "Zoom", &percent,
      &(spfx_ui_number_desc){.box = {.tip = "Zoom. Drag, or type a number",
                                     .style = l->classes[LOOK_CELL],
                                     .width = {.kind = SPFX_UI_SIZE_FIT, .min = 8, .max = 56},
                                     .flags = SPFX_UI_TABULAR | (editing ? 0 : SPFX_UI_DISABLED)},
                             .min = 5,
                             .max = 6400,
                             .step = 1,
                             .unit = "%"});
  spfx_ui_end(l->ui);
  if (phases & (SPFX_UI_EDIT_CHANGED | SPFX_UI_EDIT_CANCELLED))
    ses_view_set_zoom(l->ses, (float)percent / 100);
}

void look_divider(look *l, const char *name, spfx_ui_align panel, float *kept, float now, float min,
                  float max) {
  float size = now;
  spfx_ui_splitter(l->ui, name, panel, &size, min, max);
  if (size != now) *kept = size;
  if (spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).double_clicked) *kept = 0;
}

const char *look_play_time(look *l) {
  // The step of a paused game is a sixtieth, so there it says more.
  long long tenths = (long long)(ses_play_time(l->ses) * 10 + 1e-6);
  long long seconds = tenths / 10, minutes = seconds / 60, hours = minutes / 60;
  const char *text = hours ? look_text(l, "%lld:%02lld:%02lld", hours, minutes % 60, seconds % 60)
                           : look_text(l, "%lld:%02lld", minutes, seconds % 60);
  return l->play == SES_PAUSED ? look_text(l, "%s.%lld", text, tenths % 10) : text;
}

void look_start_with(look *l) {
  if (l->node_count < 2 && look_can(l, LOOK_DO_ADD, NULL) &&
      spfx_ui_button(l->ui, "Add something", &(spfx_ui_box){.id = "add first", .style = SPFX_UI_STYLE_LINK}))
    look_ask(l, LOOK_DO_ADD, 0);
  ses_item player = ses_player(l->ses);
  ses_row row;
  if (!look_node_id(player) || !ses_row_of(l->ses, player, &row)) return;
  // A button never shortens its words, except where they may wrap and only one line has room. So a long name
  // ends with "…" at the edge of the panel.
  if (!spfx_ui_button(l->ui, look_text(l, "Start with %s", row.name),
                      &(spfx_ui_box){.id = "start",
                                     .style = SPFX_UI_STYLE_LINK,
                                     .flags = SPFX_UI_WRAP,
                                     .height = SPFX_UI_PT(spfx_ui_points(l->ui, SPFX_UI_N_CONTROL_H))}))
    return;
  l->wanted = player;
  look_ask(l, LOOK_DO_CHOOSE, 0);
}

static void draw_fade(spfx_ui_draw *draw, spfx_rect r, bool up) {
  spfx_color full = spfx_ui_draw_color(draw, SPFX_UI_C_SURFACE_1), none = full;
  none.a = 0;
  spfx_ui_draw_gradient(draw, r, up ? full : none, up ? none : full, true);
}

static void draw_goes_on(spfx_ui_draw *draw, spfx_rect r, void *user) {
  (void)user;
  draw_fade(draw, r, false);
}

static void draw_goes_back(spfx_ui_draw *draw, spfx_rect r, void *user) {
  (void)user;
  draw_fade(draw, r, true);
}

static void fade(look *l, bool up) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = up ? "goes back" : "goes on",
                                     .role = SPFX_UI_ROLE_HIDDEN,
                                     .flags = SPFX_UI_PASSTHROUGH,
                                     .anchor = up ? SPFX_UI_TOP : SPFX_UI_BOTTOM,
                                     .width = SPFX_UI_GROW,
                                     .height = SPFX_UI_PT(40),
                                     .draw = up ? draw_goes_back : draw_goes_on});
}

void look_goes_on(look *l) {
  fade(l, false);
}

void look_goes_back(look *l) {
  fade(l, true);
}

// ---- A value that is only tried ----

const char *look_keep_tip(look *l, const look_prop *p) {
  if (p->cannot_keep) return p->cannot_keep;
  bool several = p->live ? p->mixed : p->differ;
  return several                ? "Keep the tried values"
         : l->way == LOOK_BENCH ? look_text(l, "Keep %s", l->tried[p->change].now)
                                : "Write it into the scene";
}

const char *look_discard_tip(look *l, const look_prop *p, bool beside) {
  if (p->differ) return p->live ? "Back to what each of them had" : "Forget the tried values";
  if (beside) return NULL;
  return p->live ? look_text(l, "Back to %s", p->other)
                 : look_text(l, "Forget the tried value: %s", p->other);
}

#define WHOSE_LEAST 152.0f // Up to this the numbers of all lines stand below each other.

void look_change(look *l, size_t index) {
  const look_tried *c = &l->tried[index];
  const char *whose = look_text(l, "%s of %s", c->label, c->thing);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "change",
                                      .key = index + 1,
                                      .label = c->label,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW});
  // The three numbers of a place go to a line of their own under a name that leaves them no room. So a name
  // is cut only where it has a whole line, and never because of the numbers, nor they because of it.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "what",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_GROW,
                                      .flags = SPFX_UI_WRAP}); // A gap would also part the two lines.
  // Two coins have the same values. Only of the one thing that is chosen the card's head says whose they are.
  bool known = (c->row && l->chosen_count == 1) || !c->thing[0];
  spfx_ui_begin(l->ui, &(spfx_ui_box){.layout = SPFX_UI_ROW, .width = {.min = WHOSE_LEAST}});
  spfx_ui_label(l->ui, known ? c->label : whose, &(spfx_ui_box){.id = "whose", .tip = whose});
  look_gap(l, spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S));
  spfx_ui_end(l->ui);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "numbers",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS)});
  spfx_ui_label(
      l->ui, c->before,
      &(spfx_ui_box){
          .id = "before", .tip = c->before, .style = SPFX_UI_STYLE_MUTED, .flags = SPFX_UI_TABULAR});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "to",
                                     .icon = SPFX_UI_ICON_CHEVRON_RIGHT,
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_label(
      l->ui, c->now,
      &(spfx_ui_box){.id = "now", .tip = c->now, .style = SPFX_UI_STYLE_CHANGED, .flags = SPFX_UI_TABULAR});
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  if (spfx_ui_button(l->ui, "Discard", &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET}))
    look_ask(l, LOOK_DO_DISCARD, index);
  if (spfx_ui_button(l->ui, "Keep",
                     &(spfx_ui_box){.tip = c->cannot_keep ? c->cannot_keep : "Write it into the scene",
                                    .flags = c->cannot_keep ? SPFX_UI_DISABLED : 0}))
    look_ask(l, LOOK_DO_KEEP, index);
  spfx_ui_end(l->ui);
}

// ---- A problem ----

void look_problem(look *l, size_t index, bool where) {
  const ses_problem *p = &l->problems[index];
  // On a page it is read like everything around it, also like the shorter lines about the other problems.
  float size = l->way == LOOK_PAGES ? look_prose_size(l) : 0;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "problem",
                                      .key = p->key,
                                      .label = p->what,
                                      .layout = SPFX_UI_ROW,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "sign",
                                     .icon = SPFX_UI_ICON_PROBLEM,
                                     .style = l->classes[LOOK_ALARM],
                                     .role = SPFX_UI_ROLE_HIDDEN,
                                     .height = {.kind = SPFX_UI_SIZE_FIT, .min = size * LOOK_PAGE_LINE}});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "words", .width = SPFX_UI_GROW, .gap = LOOK_TOKEN(SPACE_XS)});
  spfx_ui_label(
      l->ui, p->count > 1 ? look_text(l, "%s (× %d)", p->what, p->count) : p->what,
      &(spfx_ui_box){.id = "what", .text_size = size, .width = SPFX_UI_GROW, .flags = SPFX_UI_WRAP});
  if (p->hint)
    spfx_ui_label(l->ui, p->hint,
                  &(spfx_ui_box){.id = "hint",
                                 .style = SPFX_UI_STYLE_MUTED,
                                 .text_size = size,
                                 .width = SPFX_UI_GROW,
                                 .flags = SPFX_UI_WRAP});
  bool named = p->where && p->where[0]; // What is missing altogether is nowhere to go to.
  bool goes = where && named && p->goes;
  const look_node *thing = look_node_of(l, look_node_id(p->item));
  const char *name =
      goes ? look_text(l, thing ? "Show %s" : "Open %s", thing ? thing->row.name : p->where) : "";
  if (goes || p->fix) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "ways",
                                        .layout = SPFX_UI_ROW,
                                        .align = SPFX_UI_CENTER,
                                        .gap = LOOK_TOKEN(SPACE_S),
                                        .pad_y = p->fix ? LOOK_TOKEN(SPACE_XS) : SPFX_UI_PT(0),
                                        .width = SPFX_UI_GROW});
    if (p->fix && spfx_ui_button(l->ui, p->fix, &(spfx_ui_box){.id = "fix"})) look_ask(l, LOOK_DO_FIX, index);
    // Alone, it is one more line of the words above it: it begins where they do and is as high.
    spfx_ui_box go = {.id = "go", .style = p->fix ? SPFX_UI_STYLE_QUIET : SPFX_UI_STYLE_LINK};
    if (!p->fix) {
      go.height = SPFX_UI_PT(size > 0 ? 21 : 18);
      go.text_size = size;
    }
    if (goes && spfx_ui_button(l->ui, name, &go)) look_ask(l, LOOK_DO_GO, index);
    spfx_ui_end(l->ui);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}
