// A list to choose one of many from, hanging from its button: things to add, components, scenes.
#include "look/parts.h"

#define PICK_W    260.0f
#define PICK_ROWS 14
#define FILTER_AT 13     // From so many lines on there is a filter.
#define HIDDEN    0.999f // Almost: a box that can't be seen at all would lose the pointer that drags out of it.

static size_t filtered(look *l, const look_pick *all, size_t count, size_t *out) {
  size_t kept = 0;
  for (size_t i = 0; i < count; i++)
    if (look_matches(all[i].label, l->pick_filter)) out[kept++] = i;
  return kept;
}

static void quiet_line(look *l, const char *id, const char *text) {
  spfx_ui_label(l->ui, text,
                &(spfx_ui_box){.id = id,
                               .style = l->classes[LOOK_SMALL],
                               .pad_x = LOOK_TOKEN(SPACE_S),
                               .pad_y = LOOK_TOKEN(SPACE_XS),
                               .width = SPFX_UI_GROW,
                               .flags = SPFX_UI_WRAP});
}

static void row(look *l, const look_pick *p, bool first) {
  // Enter takes the first match, so it looks as if the pointer were on it.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "line",
                                      .label = p->label,
                                      .tip = p->tip,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .style = first ? l->classes[LOOK_ROW_HOVERED] : 0,
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_GROW,
                                      .flags = SPFX_UI_PASSTHROUGH});
  if (p->picture.id)
    spfx_ui_image(l->ui, "", p->picture, (spfx_rect){0},
                  &(spfx_ui_box){.width = LOOK_TOKEN(MARK), .height = LOOK_TOKEN(MARK)});
  else
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                       .icon = (uint8_t)p->icon,
                                       .style = SPFX_UI_STYLE_MUTED,
                                       .width = LOOK_TOKEN(MARK),
                                       .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_label(l->ui, p->label, &(spfx_ui_box){.id = "name", .width = SPFX_UI_GROW});
  if (p->note) spfx_ui_label(l->ui, p->note, &(spfx_ui_box){.id = "note", .style = l->classes[LOOK_SMALL]});
  if (p->checked)
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "now", .label = "Open now", .icon = SPFX_UI_ICON_CHECK});
  spfx_ui_end(l->ui);
}

static int64_t rows(look *l, const look_pick_desc *d, const look_pick *all, const size_t *shown,
                    size_t count) {
  float high = spfx_ui_points(l->ui, SPFX_UI_N_ROW_H) * (float)(count < PICK_ROWS ? count : PICK_ROWS);
  int64_t at, chosen = -1;
  spfx_ui_list_begin(l->ui, d->name,
                     &(spfx_ui_list_desc){.count = (int64_t)count,
                                          .box = {.width = SPFX_UI_GROW, .height = SPFX_UI_PT(high)}});
  while (spfx_ui_list_next(l->ui, &at)) {
    spfx_ui_signal s = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui));
    size_t line = shown[at];
    if (s.dragging && d->carry)
      *d->carry = (look_carry){.on = true, .line = line, .held = s.held};
    else if (s.activated)
      chosen = (int64_t)line;
    row(l, &all[line], !at && l->pick_filter[0]);
  }
  spfx_ui_list_end(l->ui);
  return chosen;
}

static void last(look *l, look_do what) {
  const char *words = look_words(l, what);
  const char *why = NULL, *keys = look_chord(l, what);
  bool can = look_can(l, what, &why);
  spfx_ui_begin(
      l->ui, &(spfx_ui_box){.id = look_action_of(what)->id,
                            .label = words,
                            .tip = why,
                            .role = SPFX_UI_ROLE_BUTTON,
                            .style = SPFX_UI_STYLE_MENU_ITEM,
                            .layout = SPFX_UI_ROW,
                            .align = SPFX_UI_CENTER,
                            .pad_x = LOOK_TOKEN(SPACE_S),
                            .width = SPFX_UI_GROW,
                            .height = LOOK_TOKEN(ROW_H),
                            .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE | (can ? 0 : SPFX_UI_DISABLED)});
  spfx_ui_label(l->ui, words, &(spfx_ui_box){.id = "words", .width = SPFX_UI_GROW});
  if (keys) spfx_ui_label(l->ui, keys, &(spfx_ui_box){.id = "keys", .style = SPFX_UI_STYLE_MUTED});
  spfx_ui_end(l->ui);
  if (!spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) return;
  look_ask(l, what, 0);
  spfx_ui_popup_close(l->ui);
}

bool look_list_opens(look *l, look_list list) {
  if (l->list != list) return false;
  spfx_ui_id button = spfx_ui_last_id(l->ui);
  spfx_rect at = spfx_ui_rect_of(l->ui, button), was = l->list_at;
  l->list_at = at;
  if (at.w > 0 && at.x == was.x && at.y == was.y) {
    l->list = LOOK_NO_LIST;
    l->list_at = (spfx_rect){0};
    return true;
  }
  spfx_ui_reveal(l->ui, button);
  spfx_ui_invalidate(l->ui, l->screen);
  return false;
}

int64_t look_pick_list(look *l, const look_pick_desc *d) {
  if (d->open) {
    spfx_ui_popup_open(l->ui, d->name);
    l->pick_filter[0] = 0;
  }
  if (!spfx_ui_popup_begin(l->ui, d->name,
                           &(spfx_ui_box){.width = SPFX_UI_PT(PICK_W), .fade = d->hidden ? HIDDEN : 0}))
    return -1;
  look_pick *all = NULL;
  size_t count = d->lines(l, &all), *shown = look_keep(l, (count + 1) * sizeof(*shown));
  int64_t chosen = -1;
  bool take_first = false;
  if (d->above) quiet_line(l, "above", d->above);
  if (count >= FILTER_AT) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "find",
                                        .pad_x = LOOK_TOKEN(SPACE_XS),
                                        .pad_y = LOOK_TOKEN(SPACE_XS),
                                        .width = SPFX_UI_GROW});
    uint32_t did =
        spfx_ui_field(l->ui, "Filter", l->pick_filter, sizeof(l->pick_filter),
                      &(spfx_ui_field_desc){.box = {.width = SPFX_UI_GROW, .flags = SPFX_UI_AUTOFOCUS},
                                            .placeholder = "Filter by name"});
    take_first = did & SPFX_UI_EDIT_ENTERED;
    spfx_ui_end(l->ui);
  }
  size_t kept = filtered(l, all, count, shown);
  if (kept)
    chosen = rows(l, d, all, shown, kept);
  else
    quiet_line(l, "none", count ? "Nothing is called that." : d->empty);
  if (take_first && kept) chosen = (int64_t)shown[0];
  if (d->below) quiet_line(l, "below", d->below);
  if (d->last[0]) spfx_ui_separator(l->ui);
  for (size_t i = 0; i < LOOK_COUNT(d->last) && d->last[i]; i++) last(l, d->last[i]);
  bool let_go = d->carry && d->carry->on && !d->carry->held;
  if (chosen >= 0 || let_go) spfx_ui_popup_close(l->ui);
  spfx_ui_popup_end(l->ui);
  return chosen;
}
