// The pill, and what stands above it: tried values that the card doesn't show, and a problem of no thing.
#include "look/canvas.h"

#define HALF       268.0f // Both halves are as wide, so that Play stands in the middle.
#define HALF_TIGHT 152.0f
#define HALF_PLAY  156.0f // Behind Stop there are two more buttons,
#define PLAY_MORE  60.0f  // which the other half makes up for.
#define BAR_WIDE   440.0f
#define FOLDED     3 // From so many tried values on, the bar shows their number and has all of them.

static void half_begin(look *l, const char *id, float width) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = id,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_PT(width)});
}

static void before_play(look *l) {
  if (l->play != SES_EDITING) {
    look_gap(l, 4);
    spfx_ui_label(l->ui, "Playing a copy", &(spfx_ui_box){.id = "copy", .style = SPFX_UI_STYLE_MUTED});
    spfx_ui_label(l->ui, look_play_time(l),
                  &(spfx_ui_box){.id = "time", .style = SPFX_UI_STYLE_MUTED, .flags = SPFX_UI_TABULAR});
    return;
  }
  // A pinned outline is there without a button.
  if (l->sides.left <= 0) look_icon_button(l, SPFX_UI_ICON_OUTLINE, NULL, LOOK_DO_LIST, l->outline_open);
  if (!l->sides.tight) {
    look_scene_name(l, 104);
    look_unsaved_dot(l);
  }
  look_space(l);
  look_add_button(l);
  look_history(l);
  look_gap(l, 4); // As much as there is on its other side.
}

static void problem_count(look *l) {
  if (!l->trouble_count) return;
  const char *format = l->trouble_count == 1 ? "%zu problem" : "%zu problems";
  if (spfx_ui_button(
          l->ui, look_text(l, "%zu", l->trouble_count),
          &(spfx_ui_box){.id = "problems",
                         .label = look_text(l, format, l->trouble_count),
                         .tip = look_tip(l, LOOK_DO_PROBLEM, "Show the next problem"),
                         .icon = SPFX_UI_ICON_PROBLEM,
                         .style = look_unseen(l) ? l->classes[LOOK_ALARM_BUTTON] : SPFX_UI_STYLE_QUIET}))
    look_ask(l, LOOK_DO_PROBLEM, 0);
}

static void after_play(look *l) {
  look_gap(l, 4);
  problem_count(l);
  look_space(l);
  if (l->play != SES_EDITING) return;
  if (!l->sides.tight) look_snap(l, false);
  look_icon_button(l, SPFX_UI_ICON_GRID, NULL, LOOK_DO_GRID, l->grid);
  if (!l->sides.tight) look_zoom(l);
  look_scene_more(l);
  if (l->sides.tight) look_scene_list(l); // Its own button isn't there, so it hangs from the menu it is in.
}

void canvas_pill(look *l) {
  bool editing = l->play == SES_EDITING;
  float half = !editing ? HALF_PLAY : l->sides.tight ? HALF_TIGHT : HALF;
  float up = l->low > 0 ? l->low + CANVAS_GAP : CANVAS_MARGIN; // On the sheet, if there is one.
  spfx_ui_box box = canvas_bar(l, "pill", "Tools", 0, up);
  box.layout = SPFX_UI_ROW;
  box.align = SPFX_UI_CENTER;
  box.pad_x = LOOK_TOKEN(SPACE_S);
  box.height = SPFX_UI_PT(CANVAS_PILL_H);
  spfx_ui_begin(l->ui, &box);
  half_begin(l, "before", half);
  before_play(l);
  spfx_ui_end(l->ui);
  look_transport(l, false, true);
  half_begin(l, "after", editing ? half : half - PLAY_MORE);
  after_play(l);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  look_cover(l);
  l->low = up + CANVAS_PILL_H;
}

// ---- Above it ----

// A bar stands on everything that is below it. bar_end adds it to that.
static void bar_begin(look *l, const char *id, const char *label, spfx_ui_size pad_y) {
  spfx_ui_box box = canvas_bar(l, id, label, BAR_WIDE, l->low + CANVAS_GAP);
  box.pad_x = LOOK_TOKEN(SPACE_M);
  box.pad_y = pad_y;
  box.gap = LOOK_TOKEN(SPACE_S); // More than between the two lines that a long name and its numbers may take.
  spfx_ui_begin(l->ui, &box);
}

static void bar_end(look *l) {
  spfx_ui_end(l->ui);
  look_cover(l);
  l->low += CANVAS_GAP + spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui)).h;
}

static void all_of_them(look *l) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "all",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  if (spfx_ui_button(
          l->ui, look_text(l, "%zu values tried", l->tried_count),
          &(spfx_ui_box){.id = "open",
                         .icon = l->changes_open ? SPFX_UI_ICON_CHEVRON_DOWN : SPFX_UI_ICON_CHEVRON_RIGHT,
                         .style = SPFX_UI_STYLE_QUIET}))
    l->changes_open = !l->changes_open;
  look_space(l);
  if (spfx_ui_button(l->ui, "Discard all", &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET}))
    look_ask(l, LOOK_DO_DISCARD_ALL, 0);
  if (spfx_ui_button(l->ui, "Keep all", NULL)) look_ask(l, LOOK_DO_KEEP_ALL, 0);
  spfx_ui_end(l->ui);
}

// What the card shows is kept or discarded there, beside its value. The bar has the rest: other things'
// values, and all of them when nothing is chosen. Where there are many it has every one, wherever it shows,
// so that "Keep all" is always in the same place and beside the number it means.
void canvas_changes(look *l) {
  bool many = l->tried_count >= FOLDED, card = canvas_card_shows(l);
  size_t *shown = look_keep(l, (l->tried_count + 1) * sizeof(*shown)), count = 0;
  for (size_t i = 0; i < l->tried_count; i++)
    if (many || !card || !look_form_shows_tried(l, !l->all_open, i)) shown[count++] = i;
  if (!count) return;
  bar_begin(l, "changes", "Tried while playing", LOOK_TOKEN(SPACE_XS));
  if (many) all_of_them(l);
  if (!many || l->changes_open)
    for (size_t i = 0; i < count; i++) look_change(l, shown[i]);
  bar_end(l);
}

// A script that can't be read, for example. What is wrong with a thing stands on its card.
void canvas_trouble(look *l) {
  if (l->chosen_count) l->trouble_open = false;
  size_t at = 0;
  while (at < l->problem_count && l->problems[at].key != l->seen_problem) at++;
  if (!l->trouble_open || at == l->problem_count) return;
  bar_begin(l, "trouble", "What is wrong", LOOK_TOKEN(SPACE_M));
  look_problem(l, at, true);
  bar_end(l);
}
