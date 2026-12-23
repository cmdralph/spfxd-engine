// Properties as a form: one line for each value, one section for each component.
#include "look/parts.h"

#define VALUE_MOST 280.0f // The widest a value gets on a page.

void look_set_mark(look *l, size_t prop) {
  const look_prop *p = &l->props[prop];
  bool can = p->set && l->play == SES_EDITING;
  spfx_ui_box box = {.id = "mark",
                     .width = SPFX_UI_PT(LOOK_MARK_W),
                     .height = SPFX_UI_PT(18),
                     .style = l->classes[LOOK_DOT]};
  if (!can) {
    box.role = SPFX_UI_ROLE_HIDDEN;
    spfx_ui_leaf(l->ui, &box);
    return;
  }
  box.icon = SPFX_UI_ICON_DOT;
  box.label = look_text(l, "Reset %s", p->p.label);
  box.tip = look_tip(l, LOOK_DO_RESET, "Set by hand. Click to go back to the default");
  box.flags = SPFX_UI_CLICKABLE;
  box.cursor = SPFX_UI_CURSOR_HAND;
  spfx_ui_leaf(l->ui, &box);
  if (spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) look_ask(l, LOOK_DO_RESET, prop);
}

// Under the line it belongs to, on the same two edges: the other value under the name, the ways out under the
// field.
static void was_line(look *l, size_t prop) {
  const look_prop *p = &l->props[prop];
  float small = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_S);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "was",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  look_gap(l, 14);
  spfx_ui_label(
      l->ui, look_text(l, "%s %s", p->live ? "Was" : "Tried", p->other),
      &(spfx_ui_box){.id = "before",
                     .style = p->live ? l->classes[LOOK_SMALL] : SPFX_UI_STYLE_CHANGED,
                     // Its buttons begin where the values do, unless three numbers need more.
                     .width = {.kind = SPFX_UI_SIZE_FIT, .min = spfx_ui_points(l->ui, SPFX_UI_N_LABEL_W)},
                     .text_size = small});
  if (spfx_ui_button(l->ui, "Keep",
                     &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET,
                                    .text_size = small,
                                    .tip = look_keep_tip(l, p),
                                    .flags = p->cannot_keep ? SPFX_UI_DISABLED : 0}))
    look_ask_row(l, LOOK_DO_KEEP, prop);
  if (spfx_ui_button(l->ui, "Discard",
                     &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET,
                                    .text_size = small,
                                    .tip = look_discard_tip(l, p, true)}))
    look_ask_row(l, LOOK_DO_DISCARD, prop);
  spfx_ui_end(l->ui);
}

void look_form_row(look *l, size_t prop) {
  const look_prop *p = &l->props[prop];
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = p->p.key, .label = p->p.label, .width = SPFX_UI_GROW, .role = SPFX_UI_ROLE_GROUP});
  look_value_ways(l, p);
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
                                      .width = {.kind = SPFX_UI_SIZE_GROW,
                                                // A page is as wide as its sentences. No value needs that.
                                                .max = l->way == LOOK_PAGES ? VALUE_MOST : 0}});
  look_value(l, p, LOOK_IN_FIELD);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  // It waits until the hand has let go, so that nothing moves under it.
  if (p->tuned && l->held != p->id) was_line(l, prop);
  spfx_ui_end(l->ui);
}

static bool is_place(const look *l, const look_section *s) {
  return !strncmp(l->props[s->first].p.key, "transform.", 10);
}

void look_section_ways(look *l, const look_section *s) {
  if (is_place(l, s)) return; // Everything has one.
  size_t at = (size_t)(s - l->sections);
  if (s->script) {
    spfx_id file = look_script_file(l, at);
    const char *name = look_text(l, "Open %s", look_file_name(l, file));
    if (file.value && spfx_ui_button(l->ui, NULL,
                                     &(spfx_ui_box){.id = "open file",
                                                    .label = name,
                                                    .tip = look_tip(l, LOOK_DO_OPEN_FILE, name),
                                                    .icon = SPFX_UI_ICON_OUTSIDE,
                                                    .style = SPFX_UI_STYLE_QUIET,
                                                    .width = LOOK_TOKEN(CONTROL_H),
                                                    .justify = SPFX_UI_CENTER,
                                                    .text_align = SPFX_UI_CENTER,
                                                    .pad_x = SPFX_UI_PT(1)}))
      look_ask(l, LOOK_DO_OPEN_FILE, at);
  }
  look_part_more(l, at);
}

void look_section_name(look *l, const look_section *s) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "name",
                                      .label = s->name,
                                      .style = l->way == LOOK_BENCH ? l->classes[LOOK_BAND] : 0,
                                      .role = SPFX_UI_ROLE_HEADING,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  // With the gap behind it, where the labels begin.
  look_gap(l, LOOK_MARK_W - spfx_ui_points(l->ui, SPFX_UI_N_SPACE_XS));
  const char *name = s->name;
  if (s->script) { // It often has the thing's own name, so it says what it is.
    name = look_text(l, "%s script", s->name);
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "script",
                                       .icon = SPFX_UI_ICON_SCRIPT,
                                       .style = SPFX_UI_STYLE_MUTED,
                                       .role = SPFX_UI_ROLE_HIDDEN});
  }
  spfx_ui_label(l->ui, name, &(spfx_ui_box){.id = "title", .style = l->classes[LOOK_STRONG]});
  look_space(l);
  look_section_ways(l, s);
  if (l->way == LOOK_BENCH) look_gap(l, 8); // Below the "..." of the thing itself.
  spfx_ui_end(l->ui);
}

// A component that waits until it is asked for: its name, and how much of it was set by hand.
static void closed_name(look *l, const look_section *s) {
  size_t set = 0;
  for (size_t p = s->first; p < s->first + s->count; p++) set += l->props[p].set;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "name",
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "open",
                                      .label = s->name,
                                      .role = SPFX_UI_ROLE_BUTTON,
                                      .style = l->classes[LOOK_ROW],
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H),
                                      .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "chevron",
                                     .icon = s->open ? SPFX_UI_ICON_CHEVRON_DOWN : SPFX_UI_ICON_CHEVRON_RIGHT,
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_label(l->ui, s->name, &(spfx_ui_box){.width = SPFX_UI_GROW});
  if (set && !s->open)
    spfx_ui_label(l->ui, look_text(l, "%zu set", set),
                  &(spfx_ui_box){.id = "set", .style = l->classes[LOOK_SMALL], .pad_x = LOOK_TOKEN(SPACE_S)});
  spfx_ui_end(l->ui);
  if (spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) look_open_section(l, s->type, !s->open);
  if (s->open) look_section_ways(l, s);
  spfx_ui_end(l->ui);
}

static bool is_main(const look *l, const look_section *s) {
  if (is_place(l, s) || s->script) return true;
  // Without a script, what makes the thing what it is: the model of a model, the picture of a picture.
  const look_section *first = NULL;
  for (size_t i = 0; i < l->section_count; i++) {
    if (l->sections[i].script) return false;
    if (!first && !is_place(l, &l->sections[i])) first = &l->sections[i];
  }
  return s == first && s->folded < s->count;
}

static bool shows(const look *l, const look_section *s, size_t prop, bool few) {
  return !few || (is_main(l, s) ? look_shown(l, s, &l->props[prop]) : s->open);
}

bool look_form_shows_tried(const look *l, bool few, size_t change) {
  for (size_t i = 0; i < l->section_count; i++) {
    const look_section *s = &l->sections[i];
    for (size_t p = s->first; p < s->first + s->count; p++)
      if (l->tried[change].row && l->props[p].id == l->tried[change].row) return shows(l, s, p, few);
  }
  return false;
}

static void find_cut(look *l) {
  spfx_rect row = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui));
  float middle = row.y + spfx_ui_points(l->ui, SPFX_UI_N_ROW_H) / 2 - l->cut.top;
  if (row.h > 0 && middle <= l->cut.most) l->cut.at = fmaxf(l->cut.at, middle);
}

void look_form(look *l, bool few, look_form_part part) {
  bool first = true;
  for (size_t i = 0; i < l->section_count; i++) {
    const look_section *s = &l->sections[i];
    bool main = is_main(l, s);
    if (part && main != (part == LOOK_FORM_MAIN)) continue;
    if (few && is_place(l, s) && s->folded == s->count) continue; // It means nothing here.
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "section",
                                        .key = s->type,
                                        .label = s->name,
                                        .role = SPFX_UI_ROLE_GROUP,
                                        .gap = SPFX_UI_PT(2),
                                        .width = SPFX_UI_GROW});
    if (first && part != LOOK_FORM_REST)
      l->cut = (look_cut){.top = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui)).y, .most = l->cut.most};
    first = false;
    if (few && !main)
      closed_name(l, s);
    else if (!is_place(l, s) || i) // On top a position is a position. Below other values it needs a name.
      look_section_name(l, s);
    for (size_t p = s->first; p < s->first + s->count; p++)
      if (shows(l, s, p, few)) {
        look_form_row(l, p);
        find_cut(l);
      }
    spfx_ui_end(l->ui);
    look_part_seen(l, s->type);
  }
}
