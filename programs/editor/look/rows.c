// Properties as a form: one line for each value, one section for each component.
#include "look/parts.h"

void look_set_mark(look *l, size_t prop) {
  const look_prop *p = &l->props[prop];
  bool can = p->set && l->play == SES_EDITING;
  spfx_ui_box box = {
      .id = "mark", .width = SPFX_UI_PT(14), .height = SPFX_UI_PT(18), .style = l->classes[LOOK_DOT]};
  if (!can) {
    box.role = SPFX_UI_ROLE_HIDDEN;
    spfx_ui_leaf(l->ui, &box);
    return;
  }
  box.icon = SPFX_UI_ICON_DOT;
  box.label = look_text(l, "Reset %s", p->p.label);
  box.tip = "Set by hand. Click to go back to the default";
  box.flags = SPFX_UI_CLICKABLE;
  box.cursor = SPFX_UI_CURSOR_HAND;
  spfx_ui_leaf(l->ui, &box);
  if (spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) look_ask(l, LOOK_DO_RESET, prop);
}

static void was_line(look *l, const look_prop *p) {
  const look_tried *c = &l->tried[p->change];
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "was",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .justify = SPFX_UI_END,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  spfx_ui_label(l->ui, look_text(l, "was %s", c->before),
                &(spfx_ui_box){.id = "before", .style = l->classes[LOOK_SMALL]});
  look_gap(l, 4);
  if (spfx_ui_button(
          l->ui, "Discard",
          &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET, .text_size = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_S)}))
    look_ask(l, LOOK_DO_DISCARD, p->change);
  if (spfx_ui_button(l->ui, "Keep",
                     &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET,
                                    .text_size = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_S),
                                    .tip = c->cannot_keep ? c->cannot_keep : "Write it into the scene",
                                    .flags = c->cannot_keep ? SPFX_UI_DISABLED : 0}))
    look_ask(l, LOOK_DO_KEEP, p->change);
  spfx_ui_end(l->ui);
}

void look_form_row(look *l, size_t prop) {
  const look_prop *p = &l->props[prop];
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = p->p.key, .label = p->p.label, .width = SPFX_UI_GROW, .role = SPFX_UI_ROLE_GROUP});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "line",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  look_set_mark(l, prop);
  spfx_ui_label(l->ui, p->p.label,
                &(spfx_ui_box){.id = "label",
                               .width = LOOK_TOKEN(LABEL_W),
                               .style = p->tuned ? SPFX_UI_STYLE_CHANGED : SPFX_UI_STYLE_MUTED,
                               .tip = p->p.doc});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "value",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_GROW});
  look_value(l, p, LOOK_IN_FIELD);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  // The line under it waits until the hand has let go, so that nothing moves under it.
  if (p->tuned && l->held != p->id) was_line(l, p);
  spfx_ui_end(l->ui);
}

static void more(look *l, const look_section *s) {
  if (!s->folded) return;
  const char *text = s->open ? "Fewer" : look_text(l, "%zu more", s->folded);
  if (spfx_ui_button(l->ui, text,
                     &(spfx_ui_box){.id = "more",
                                    .label = look_text(l, "%s, %s", s->name, text),
                                    .icon = s->open ? SPFX_UI_ICON_CHEVRON_DOWN : SPFX_UI_ICON_CHEVRON_RIGHT,
                                    .tip = "Values that nobody changed yet",
                                    .style = SPFX_UI_STYLE_QUIET}))
    look_open_section(l, s->type, !s->open);
}

void look_form(look *l, bool few) {
  for (size_t i = 0; i < l->section_count; i++) {
    const look_section *s = &l->sections[i];
    if (few && s->folded == s->count) continue;
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "section",
                                        .key = s->type,
                                        .label = s->name,
                                        .role = SPFX_UI_ROLE_GROUP,
                                        .gap = SPFX_UI_PT(2),
                                        .width = SPFX_UI_GROW});
    // The first one needs no name: a position is a position.
    if (i)
      spfx_ui_label(l->ui, s->name,
                    &(spfx_ui_box){.id = "name",
                                   .style = l->classes[LOOK_STRONG],
                                   .role = SPFX_UI_ROLE_HEADING,
                                   .height = LOOK_TOKEN(ROW_H),
                                   .pad_x = SPFX_UI_PT(14)});
    for (size_t p = s->first; p < s->first + s->count; p++)
      if (few ? look_shown(l, s, &l->props[p]) : true) look_form_row(l, p);
    if (few) more(l, s);
    spfx_ui_end(l->ui);
  }
}
