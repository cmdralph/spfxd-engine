// Workbench: everything has one place and nothing ever moves. Its idea is the table on the right, which shows
// the running value beside the saved one (docs/design/bench.md).
#include "look/parts.h"

#include <stdio.h>

#define BAR_ROOM 10.0f // For the scroll bar, which would cover the check marks.
#define KEEP_W   22.0f // The check mark beside a saved value.

// ---- Top ----

static void top(look *l) {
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
  look_scene_name(l, 200);
  spfx_ui_label(l->ui,
                l->play != SES_EDITING ? "Playing a copy"
                : ses_unsaved(l->ses)  ? "Unsaved"
                                       : "",
                &(spfx_ui_box){.id = "state", .style = l->classes[LOOK_SMALL]});
  spfx_ui_end(l->ui);

  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "middle", .layout = SPFX_UI_ROW, .anchor = SPFX_UI_MIDDLE});
  look_transport(l, true, true);
  spfx_ui_end(l->ui);

  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "view",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .anchor = SPFX_UI_RIGHT});
  look_history(l);
  look_gap(l, 8);
  look_icon_button(l, SPFX_UI_ICON_GRID, NULL, LOOK_DO_GRID, l->grid);
  look_snap(l, true);
  bool deep = ses_view_get_mode(l->ses) == SES_VIEW_3D;
  if (spfx_ui_button(
          l->ui, deep ? "3D" : "2D",
          &(spfx_ui_box){.id = "mode",
                         .tip = look_tip(l, LOOK_DO_MODE, deep ? "Look at it flat" : "Look at it in depth"),
                         .style = SPFX_UI_STYLE_QUIET,
                         .flags = look_can(l, LOOK_DO_MODE, NULL) ? 0 : SPFX_UI_DISABLED}))
    look_ask(l, LOOK_DO_MODE, 0);
  look_zoom(l);
  look_scene_more(l);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// ---- Left ----

static void outline(look *l) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "left",
                                      .label = "Outline",
                                      .style = l->classes[LOOK_SIDE],
                                      .width = SPFX_UI_PT(l->side[LOOK_BENCH][0]),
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

// ---- Right: the table ----

typedef struct columns {
  float label, other;
} columns;

static columns columns_of(const look *l) {
  float width = l->side[LOOK_BENCH][1];
  return (columns){floorf(width * 0.32f), floorf(width * 0.27f)};
}

static void line(look *l) {
  spfx_ui_separator(l->ui);
}

static void other_cell(look *l, const look_prop *p, float width) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "other",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_PT(width),
                                      .height = SPFX_UI_GROW});
  if (p->tuned) {
    const look_tried *c = &l->tried[p->change];
    const char *word, *other = look_other(l, p, &word);
    if (spfx_ui_button(
            l->ui, other,
            &(spfx_ui_box){.id = "back",
                           .label = look_text(l, "Go back to %s", c->before),
                           .tip = p->live ? "Go back to the saved value" : "Forget the tried value",
                           .style = l->classes[p->live ? LOOK_CELL : LOOK_CELL_CHANGED],
                           .pad_x = LOOK_TOKEN(SPACE_S),
                           // No wider than its words, which a button has in its middle.
                           .width = {.kind = SPFX_UI_SIZE_FIT, .max = width - KEEP_W - BAR_ROOM}}))
      look_ask(l, LOOK_DO_DISCARD, p->change);
    look_space(l);
    if (spfx_ui_button(
            l->ui, NULL,
            &(spfx_ui_box){.id = "keep",
                           .label = look_text(l, "Keep %s", c->now),
                           .tip = c->cannot_keep ? c->cannot_keep : look_text(l, "Keep %s", c->now),
                           .icon = SPFX_UI_ICON_CHECK,
                           .style = SPFX_UI_STYLE_QUIET,
                           .pad_x = SPFX_UI_PT(2),
                           .width = SPFX_UI_PT(KEEP_W),
                           .text_align = SPFX_UI_CENTER,
                           .flags = c->cannot_keep ? SPFX_UI_DISABLED : 0}))
      look_ask(l, LOOK_DO_KEEP, p->change);
    look_gap(l, BAR_ROOM);
  }
  spfx_ui_end(l->ui);
}

static void table_row(look *l, size_t prop, columns c) {
  const look_prop *p = &l->props[prop];
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = p->p.key,
                                      .label = p->p.label,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .style = p->tuned ? l->classes[LOOK_CHANGED] : 0,
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  look_set_mark(l, prop);
  spfx_ui_label(l->ui, p->p.label,
                &(spfx_ui_box){.id = "label",
                               .width = SPFX_UI_PT(c.label - 14),
                               .style = p->set ? 0 : SPFX_UI_STYLE_MUTED,
                               .tip = p->p.doc});
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = "now", .layout = SPFX_UI_ROW, .align = SPFX_UI_CENTER, .width = SPFX_UI_GROW});
  look_value(l, p, LOOK_IN_CELL);
  spfx_ui_end(l->ui);
  // While nothing is tried, the name of a file that is gone may use the empty column: it is what to look for.
  if (l->tried_count || l->play != SES_EDITING || !look_file_gone(l, p)) other_cell(l, p, c.other);
  spfx_ui_end(l->ui);
  line(l);
}

static void head(look *l, columns c) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "head",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_M),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(BAR_H)});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                     .icon = look_title_icon(l),
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  if (l->chosen_count)
    look_name(l, l->classes[LOOK_STRONG], false);
  else
    spfx_ui_label(l->ui, l->title,
                  &(spfx_ui_box){.id = "name", .style = l->classes[LOOK_STRONG], .width = SPFX_UI_GROW});
  look_off_word(l);
  if (l->tried_count) {
    if (spfx_ui_button(l->ui, "Discard all", &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET}))
      look_ask(l, LOOK_DO_DISCARD_ALL, 0);
    if (spfx_ui_button(l->ui, look_text(l, "Keep %zu", l->tried_count), &(spfx_ui_box){.id = "keep all"}))
      look_ask(l, LOOK_DO_KEEP_ALL, 0);
  }
  if (l->chosen_count) look_thing_more(l);
  spfx_ui_end(l->ui);
  line(l);
  bool playing = l->play != SES_EDITING;
  if (!l->chosen_count) return; // No values, so no columns.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "columns",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  spfx_ui_leaf(l->ui,
               &(spfx_ui_box){.id = "label", .width = SPFX_UI_PT(c.label), .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_label(
      l->ui, playing ? "Now" : "Saved",
      &(spfx_ui_box){
          .id = "now", .style = l->classes[LOOK_SMALL], .pad_x = LOOK_TOKEN(SPACE_S), .width = SPFX_UI_GROW});
  spfx_ui_label(l->ui,
                playing          ? "Saved"
                : l->tried_count ? "Tried"
                                 : "",
                &(spfx_ui_box){.id = "other",
                               .style = l->classes[LOOK_SMALL],
                               .pad_x = LOOK_TOKEN(SPACE_S),
                               .width = SPFX_UI_PT(c.other)});
  spfx_ui_end(l->ui);
  line(l);
}

static void properties(look *l) {
  columns c = columns_of(l);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "right",
                                      .label = "Properties",
                                      .style = l->classes[LOOK_SIDE],
                                      .width = SPFX_UI_PT(l->side[LOOK_BENCH][1]),
                                      .height = SPFX_UI_GROW});
  head(l, c);
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){
                    .id = "table", .flags = SPFX_UI_SCROLL_Y, .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  if (!l->chosen_count) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "nothing",
                                        .width = SPFX_UI_GROW,
                                        .gap = LOOK_TOKEN(SPACE_S),
                                        .pad_x = SPFX_UI_PT(14),
                                        .pad_y = LOOK_TOKEN(SPACE_M)});
    size_t things = l->node_count - 1;
    if (things)
      spfx_ui_label(l->ui, things == 1 ? "1 thing" : look_text(l, "%zu things", things),
                    &(spfx_ui_box){.id = "things", .style = SPFX_UI_STYLE_MUTED});
    spfx_ui_label(
        l->ui,
        things ? "Choose something in the scene or in the outline to see its values."
               : "Nothing is in this scene yet.",
        &(spfx_ui_box){
            .id = "how", .style = SPFX_UI_STYLE_MUTED, .flags = SPFX_UI_WRAP, .width = SPFX_UI_GROW});
    look_start_with(l);
    if (!things && l->play == SES_EDITING &&
        spfx_ui_button(l->ui, "Add something", &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK}))
      look_ask(l, LOOK_DO_ADD, 0);
    spfx_ui_end(l->ui);
  }
  for (size_t i = 0; i < l->section_count; i++) {
    const look_section *s = &l->sections[i];
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "section",
                                        .key = s->type,
                                        .label = s->name,
                                        .role = SPFX_UI_ROLE_GROUP,
                                        .width = SPFX_UI_GROW});
    look_section_name(l, s);
    line(l);
    for (size_t p = s->first; p < s->first + s->count; p++) table_row(l, p, c);
    spfx_ui_end(l->ui);
    look_part_seen(l, s->type);
  }
  if (l->chosen_count && l->play == SES_EDITING) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "more parts",
                                        .layout = SPFX_UI_ROW,
                                        .align = SPFX_UI_CENTER,
                                        .width = SPFX_UI_GROW,
                                        .height = LOOK_TOKEN(ROW_H)});
    look_add_part(l, SPFX_UI_STYLE_QUIET);
    spfx_ui_end(l->ui);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// ---- Bottom ----

static void strip(look *l) {
  const ses_problem *latest = NULL;
  for (size_t i = 0; i < l->problem_count; i++)
    if (l->problems[i].severity != SPFX_NOTE) latest = &l->problems[i];
  if (l->strip_open)
    spfx_ui_splitter(l->ui, "Height of the problems", SPFX_UI_END, &l->strip, 100, 480);
  else
    line(l);
  spfx_ui_begin(
      l->ui, &(spfx_ui_box){
                 .id = "strip", .label = "Problems", .style = l->classes[LOOK_SIDE], .width = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "latest",
                                      .label = l->strip_open ? "Close the problems" : "Open the problems",
                                      .role = SPFX_UI_ROLE_BUTTON,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_M),
                                      .style = l->classes[LOOK_ROW],
                                      .cursor = SPFX_UI_CURSOR_HAND,
                                      .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE,
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(26)});
  bool unseen = latest && latest->key != l->seen_problem;
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "sign",
                                     .icon = latest ? SPFX_UI_ICON_PROBLEM : SPFX_UI_ICON_CHECK,
                                     .style = unseen ? l->classes[LOOK_ALARM] : SPFX_UI_STYLE_MUTED});
  const char *said = l->strip_open ? "Problems and printed lines" : latest ? latest->what : "No problems";
  spfx_ui_label(
      l->ui, said,
      &(spfx_ui_box){.id = "what",
                     .style = unseen && !l->strip_open ? l->classes[LOOK_ALARM] : SPFX_UI_STYLE_MUTED,
                     .width = SPFX_UI_GROW});
  for (size_t i = 0; latest && i < l->problem_count; i++)
    if (&l->problems[i] == latest && latest->fix && l->play == SES_EDITING && !l->strip_open &&
        spfx_ui_button(l->ui, latest->fix, &(spfx_ui_box){.id = "fix"}))
      look_ask(l, LOOK_DO_FIX, i);
  if (l->trouble_count > 1)
    spfx_ui_label(l->ui, look_text(l, "%zu problems", l->trouble_count),
                  &(spfx_ui_box){.id = "count", .style = l->classes[LOOK_SMALL]});
  spfx_ui_leaf(l->ui,
               &(spfx_ui_box){.id = "open",
                              .icon = l->strip_open ? SPFX_UI_ICON_CHEVRON_DOWN : SPFX_UI_ICON_CHEVRON_RIGHT,
                              .style = SPFX_UI_STYLE_MUTED});
  spfx_ui_end(l->ui);
  if (spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) {
    l->strip_open = !l->strip_open;
    if (latest) l->seen_problem = latest->key;
  }
  if (l->strip_open) {
    line(l);
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "all",
                                        .flags = SPFX_UI_SCROLL_Y,
                                        .width = SPFX_UI_GROW,
                                        .height = SPFX_UI_PT(l->strip),
                                        .pad_x = LOOK_TOKEN(SPACE_M),
                                        .pad_y = LOOK_TOKEN(SPACE_S),
                                        .gap = LOOK_TOKEN(SPACE_M)});
    if (!l->problem_count)
      spfx_ui_label(l->ui, "What goes wrong, and what scripts print, is listed here.",
                    &(spfx_ui_box){.style = SPFX_UI_STYLE_MUTED});
    for (size_t i = l->problem_count; i-- > 0;) {
      if (l->problems[i].severity == SPFX_NOTE)
        spfx_ui_label(
            l->ui, l->problems[i].what,
            &(spfx_ui_box){.key = l->problems[i].key, .style = SPFX_UI_STYLE_MUTED, .width = SPFX_UI_GROW});
      else
        look_problem(l, i, true);
    }
    spfx_ui_end(l->ui);
  }
  spfx_ui_end(l->ui);
}

void look_bench(look *l) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "bench", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  top(l);
  line(l);
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = "body", .layout = SPFX_UI_ROW, .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  outline(l);
  spfx_ui_splitter(l->ui, "Width of the outline", SPFX_UI_START, &l->side[LOOK_BENCH][0], 180, 400);
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  spfx_ui_splitter(l->ui, "Width of the properties", SPFX_UI_END, &l->side[LOOK_BENCH][1], 280, 520);
  properties(l);
  spfx_ui_end(l->ui);
  strip(l);
  spfx_ui_end(l->ui);
}
