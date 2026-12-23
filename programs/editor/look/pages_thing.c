// What a page says about its thing: where it lies, its name, what it is and what it does.
#include "look/parts.h"

#define NAME_H      42.0f // The name's own height, so that nothing moves when it becomes a field.
#define MOST_AROUND 6     // Things around it that are named.

static const char *what_it_is(look *l) {
  size_t things = l->node_count - 1;
  if (!l->chosen_count && !things) return look_text(l, "An empty scene of %s.", ses_project_name(l->ses));
  if (!l->chosen_count)
    return look_text(l, "A scene of %s with %s in it.", ses_project_name(l->ses),
                     things == 1 ? "one thing" : look_text(l, "%zu things", things));
  if (l->chosen_count > 1) return "What they share. A change reaches all of them.";
  const char *kind = look_kind_word(l, l->chosen_row.kind), *text = NULL;
  for (size_t i = 0; i < l->section_count; i++)
    if (l->sections[i].script)
      text = text ? look_text(l, "%s and %s", text, l->sections[i].name)
                  : look_text(l, "%s with the script %s", kind, l->sections[i].name);
  return look_text(l, "%s.", text ? text : kind);
}

static void section(look *l, const look_section *s) {
  size_t shown = 0;
  for (size_t p = s->first; p < s->first + s->count; p++) shown += look_shown(l, s, &l->props[p]);
  if (!shown) return;
  look_prose_part(l, "section", s->type);
  bool place = !strncmp(l->props[s->first].p.key, "transform.", 10);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "name",
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_GROW});
  look_prose_heading(l, place       ? (l->chosen_count > 1 ? "Where they are" : "Where it is")
                        : s->script ? look_text(l, "What %s does", s->name)
                                    : s->name);
  look_space(l);
  look_section_ways(l, s);
  spfx_ui_end(l->ui);
  for (size_t p = s->first; p < s->first + s->count; p++)
    if (look_shown(l, s, &l->props[p])) look_prose_prop(l, &l->props[p]);
  spfx_ui_end(l->ui);
  look_part_seen(l, s->type);
}

// The things in the selected one, as links.
static void inside(look *l) {
  const look_node *n = l->chosen_count == 1 ? look_node_of(l, look_node_id(l->chosen)) : NULL;
  if (!n || !n->count) return;
  look_prose_part(l, "inside", 0);
  look_prose_heading(l, "What is in it");
  look_prose_begin(l, "parts", "What is in it");
  for (uint32_t i = 0; i < n->count; i++) {
    const ses_row *row = &l->nodes[n->first + i].row;
    if (spfx_ui_button(
            l->ui, row->name,
            &(spfx_ui_box){.id = "part", .key = l->nodes[n->first + i].id, .style = SPFX_UI_STYLE_LINK})) {
      l->wanted = row->item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
    }
    look_prose_word(l, i + 1 < n->count ? "," : ".", 1, true);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// The scene, and from there on down to what the page is about: always a way back.
static void where_it_lies(look *l) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "where", .layout = SPFX_UI_STACK, .width = SPFX_UI_GROW});
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = "line",
                               .label = "Where it lies",
                               .role = SPFX_UI_ROLE_GROUP,
                               .layout = SPFX_UI_ROW,
                               .align = SPFX_UI_CENTER,
                               .gap = LOOK_TOKEN(SPACE_XS),
                               .offset = {-8, 0}}); // So that the first word begins where the text does.
  look_scene_name(l, 200);
  look_unsaved_dot(l);
  const look_node *n = l->chosen_count == 1 ? look_node_of(l, look_node_id(l->chosen)) : NULL;
  const look_node *around[MOST_AROUND];
  int count = 0;
  for (uint32_t i = n ? n->parent : 0; i && count < MOST_AROUND; i = l->nodes[i].parent)
    around[count++] = &l->nodes[i];
  while (count-- > 0) {
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "in",
                                       .icon = SPFX_UI_ICON_CHEVRON_RIGHT,
                                       .style = SPFX_UI_STYLE_MUTED,
                                       .role = SPFX_UI_ROLE_HIDDEN});
    if (spfx_ui_button(
            l->ui, around[count]->row.name,
            &(spfx_ui_box){.id = "part", .key = around[count]->id, .style = SPFX_UI_STYLE_QUIET})) {
      l->wanted = around[count]->row.item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
    }
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

void look_pages_head(look *l) {
  look_prose_part(l, "top", 0);
  where_it_lies(l);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "title",
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW,
                                      .height = {.kind = SPFX_UI_SIZE_FIT, .min = NAME_H}});
  look_name(l, l->classes[LOOK_NAME], true);
  look_off_word(l);
  if (l->chosen_count) look_thing_more(l);
  spfx_ui_end(l->ui);
  spfx_ui_label(
      l->ui, what_it_is(l),
      &(spfx_ui_box){
          .id = "what", .style = SPFX_UI_STYLE_MUTED, .width = SPFX_UI_GROW, .flags = SPFX_UI_WRAP});
  spfx_ui_end(l->ui);
}

void look_pages_thing(look *l) {
  for (size_t i = 0; i < l->section_count; i++) section(l, &l->sections[i]);
  inside(l);
  if (l->chosen_count && l->play == SES_EDITING) look_add_part(l, SPFX_UI_STYLE_LINK);
  if (l->prop_count) {
    if (spfx_ui_button(l->ui, l->all_open ? "Hide everything else" : "Everything else",
                       &(spfx_ui_box){.id = "all", .style = SPFX_UI_STYLE_LINK}))
      l->all_open = !l->all_open;
    if (l->all_open) look_form(l, false);
  }
}
