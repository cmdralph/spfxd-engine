// Adding a component to what is chosen, and finding it afterwards.
#include "look/parts.h"

#include <stdio.h>

static ses_component *addable(look *l, size_t *count) {
  size_t room = ses_addable(l->ses, NULL, 0);
  ses_component *all = look_keep(l, (room + 1) * sizeof(*all));
  *count = ses_addable(l->ses, all, room);
  if (*count > room) *count = room;
  return all;
}

static spfx_ui_icon icon_of(const ses_component *c) {
  static const struct {
    const char *name;
    ses_kind kind;
  } own[] = {{"sprite", SES_KIND_SPRITE},
             {"mesh", SES_KIND_MESH},
             {"light", SES_KIND_LIGHT},
             {"camera", SES_KIND_CAMERA},
             {"environment", SES_KIND_ENVIRONMENT}};
  for (size_t i = 0; i < LOOK_COUNT(own); i++)
    if (!strcmp(c->name, own[i].name)) return look_kind_icon(own[i].kind);
  const char *dot = strstr(c->label, ".sheet");
  return dot ? SPFX_UI_ICON_SHEET : SPFX_UI_ICON_SCRIPT;
}

static size_t lines(look *l, look_pick **out) {
  size_t count;
  const ses_component *all = addable(l, &count);
  look_pick *line = look_keep(l, (count + 1) * sizeof(*line));
  for (size_t i = 0; i < count; i++)
    line[i] = (look_pick){.label = all[i].label, .tip = all[i].doc, .icon = icon_of(&all[i])};
  *out = line;
  return count;
}

void look_add_part(look *l, uint16_t style) {
  const char *why = NULL;
  bool can = look_can(l, LOOK_DO_ADD_PART, &why);
  if (spfx_ui_button(l->ui, "Add a component",
                     &(spfx_ui_box){.id = "add part",
                                    .icon = style == SPFX_UI_STYLE_LINK ? 0 : SPFX_UI_ICON_PLUS,
                                    .style = style,
                                    .tip = look_tip(l, LOOK_DO_ADD_PART, "Add a component"),
                                    .flags = can ? 0 : SPFX_UI_DISABLED}))
    look_ask(l, LOOK_DO_ADD_PART, 0);
  bool open = look_list_opens(l, LOOK_LIST_PART);
  int64_t chosen = look_pick_list(
      l, &(look_pick_desc){
             .name = "components to add", .open = open, .lines = lines, .empty = "There is no other."});
  if (chosen < 0) return;
  size_t count;
  const ses_component *all = addable(l, &count);
  if ((size_t)chosen < count) snprintf(l->new_part, sizeof(l->new_part), "%s", all[chosen].name);
}

void look_part_act(look *l) {
  if (!l->new_part[0]) return;
  size_t had = 0;
  for (size_t i = 0; i < l->section_count && had < LOOK_COUNT(l->had_parts); i++)
    l->had_parts[had++] = l->sections[i].type;
  l->had_part_count = had;
  l->looks_for_part = ses_add_component(l->ses, l->new_part);
  if (!l->looks_for_part) look_say(l, "It couldn't be added. The problems say why.");
  l->new_part[0] = 0;
}

void look_part_find(look *l) {
  if (!l->looks_for_part) return;
  l->looks_for_part = false;
  for (size_t i = 0; i < l->section_count; i++) {
    bool had = false;
    for (size_t k = 0; k < l->had_part_count; k++) had |= l->had_parts[k] == l->sections[i].type;
    if (had) continue;
    look_open_section(l, l->sections[i].type, true);
    l->sections[i].open = true;
    l->reveals_part = l->sections[i].type;
  }
}

void look_part_seen(look *l, spfx_type type) {
  if (!type || l->reveals_part != type) return;
  spfx_ui_reveal(l->ui, spfx_ui_last_id(l->ui));
  l->reveals_part = 0;
}
