// What a page says about its thing: where it lies, its name and what it is, what it does, what is in it and
// what can be done with it (docs/design/pages.md).
#include "look/parts.h"

#define NAME_H      42.0f // The name's own height, so that nothing moves when it becomes a field.
#define MOST_AROUND 6     // Things around it that are named.
#define MOST_PARTS  24    // Parts that are named before "and 12 more".
#define OPEN_H      28.0f // The row of a heading.
#define GROUP_H     18.0f // The name over a group of "Everything else": one line of its text.
#define MARK_DOWN   5.0f  // From the top of a sentence to the mark in the margin.
#define MARK_GAP    11.0f // Between the mark's room and the text, which leaves 14 between the dot and it.
// What shows only while the pointer or the keyboard is in its part. Not quite gone, so that the keyboard can
// still get to it and nothing moves when it comes.
#define UNSEEN 0.999f

static const look_node *only(const look *l) {
  return l->chosen_count == 1 ? look_node_of(l, look_node_id(l->chosen)) : NULL;
}

// ---- Where it lies ----

// The scene, and from there on down to what a thing's page is about: always a way back.
static void where_it_lies(look *l) {
  float small = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_S);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "where", .layout = SPFX_UI_STACK, .width = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "line",
                                      .label = "Where it lies",
                                      .height = LOOK_TOKEN(CONTROL_H),
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS)});
  // The scene's page is called by the scene's name already, so the line is empty there and only keeps its
  // height. The list of scenes, which "and 3 more" further down opens, hangs from it.
  if (l->chosen_count) {
    const char *scene = ses_scene_name(l->ses);
    if (spfx_ui_button(l->ui, scene[0] ? scene : "No scene",
                       &(spfx_ui_box){.id = "scenes",
                                      .label = look_text(l, "The scene %s", scene),
                                      .tip = "The page of the scene",
                                      .style = SPFX_UI_STYLE_LINK,
                                      .text_size = small,
                                      .width = {.kind = SPFX_UI_SIZE_FIT, .max = 200}}))
      l->to_scene = true;
    look_scene_list(l); // It hangs from the link when the shortcut asks for it.
    look_unsaved_dot(l);
  } else {
    // A list hangs from a box that has a size.
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "empty",
                                       .width = LOOK_TOKEN(CONTROL_H),
                                       .height = LOOK_TOKEN(CONTROL_H),
                                       .role = SPFX_UI_ROLE_HIDDEN});
    look_scene_list(l);
  }
  const look_node *n = only(l);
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
            l->ui, look_short(l, around[count]->row.name),
            &(spfx_ui_box){
                .id = "part", .key = around[count]->id, .style = SPFX_UI_STYLE_LINK, .text_size = small})) {
      l->wanted = around[count]->row.item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
    }
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// ---- What it is ----

static const char *a_kind(const look *l) {
  const look_node *n = only(l);
  switch (l->chosen_row.kind) {
  case SES_KIND_SPRITE: return "A sprite";
  case SES_KIND_MESH: return "A model";
  case SES_KIND_LIGHT: return "A light";
  case SES_KIND_CAMERA: return "A camera";
  case SES_KIND_ENVIRONMENT: return "The surroundings";
  default: return n && n->count ? "A group" : "An empty thing";
  }
}

static const char *what_it_is(look *l) {
  size_t things = l->node_count - 1;
  // What a change means just now matters more than what the thing is, which hasn't changed.
  if (l->chosen_count && l->play != SES_EDITING) return "The game is running. What you change is only tried.";
  if (!l->chosen_count && !things) return look_text(l, "An empty scene of %s.", ses_project_name(l->ses));
  if (!l->chosen_count)
    return look_text(l, "A scene of %s with %s in it.", ses_project_name(l->ses),
                     things == 1 ? "one thing" : look_text(l, "%zu things", things));
  if (l->chosen_count > 1) return "What they share. A change reaches all of them.";
  size_t scripts = 0, seen = 0;
  for (size_t i = 0; i < l->section_count; i++) scripts += l->sections[i].script;
  const char *names = "";
  for (size_t i = 0; i < l->section_count; i++) {
    if (!l->sections[i].script) continue;
    const char *between = !seen ? "" : seen + 1 == scripts ? " and " : ", ";
    names = look_text(l, "%s%s%s", names, between, l->sections[i].name);
    seen++;
  }
  if (!scripts) return look_text(l, "%s.", a_kind(l));
  return look_text(l, "%s with the %s %s.", a_kind(l), scripts > 1 ? "scripts" : "script", names);
}

// What it is, and if the game doesn't have it, why and the way out.
static void what_line(look *l) {
  look_para p = {.count = 0};
  look_para_muted(&p, what_it_is(l));
  const look_node *n = only(l), *above = n && !l->chosen_row.off ? look_off_above(l, n) : NULL;
  const char *way_out = NULL;
  if (n && l->chosen_row.off) {
    look_para_muted(&p, "It is off, so the game doesn't have it.");
    way_out = "Switch it on";
  } else if (above) {
    const char *name = look_short(l, above->row.name);
    look_para_muted(&p, look_text(l, "It is off because %s is off, so the game doesn't have it.", name));
    way_out = look_text(l, "Switch %s on", name);
  }
  if (way_out && look_can(l, LOOK_DO_SWITCH, NULL)) {
    look_para_link(&p, way_out, LOOK_DO_SWITCH);
    look_para_mark(&p, ".");
  }
  if (!look_para_show(l, "what", &p)) return;
  l->wanted = above ? above->row.item : l->chosen;
  look_ask(l, LOOK_DO_SWITCH, 1); // The one in `wanted`, which needn't be chosen.
}

void look_pages_head(look *l, bool narrow) {
  look_prose_part(l, "top", 0);
  // Under a narrow window's scene there is no height to keep an empty line in.
  bool bare = narrow && !l->chosen_count;
  if (!bare) where_it_lies(l);
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = "title",
                               .role = SPFX_UI_ROLE_GROUP,
                               .layout = SPFX_UI_ROW,
                               .align = SPFX_UI_START, // A long name has the "..." beside its first line.
                               .gap = LOOK_TOKEN(SPACE_S),
                               .width = SPFX_UI_GROW,
                               .height = {.kind = SPFX_UI_SIZE_FIT, .min = NAME_H}});
  look_name(l, l->classes[LOOK_NAME], true);
  if (l->chosen_count > 1) look_off_word(l); // Of one thing the sentence below says it.
  if (l->chosen_count) {                     // The name fills the line, so this stands at the column's end.
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "more",
                                        .layout = SPFX_UI_ROW,
                                        .align = SPFX_UI_CENTER,
                                        .height = SPFX_UI_PT(NAME_H)});
    look_thing_more(l);
    spfx_ui_end(l->ui);
  }
  spfx_ui_end(l->ui);
  if (bare) look_scene_list(l);
  what_line(l);
  spfx_ui_end(l->ui);
}

// ---- What it does, and how it looks ----

static bool starts(const look *l, const look_section *s, const char *with) {
  return !strncmp(l->props[s->first].p.key, with, strlen(with));
}

static bool is_place(const look *l, const look_section *s) {
  return starts(l, s, "transform.");
}

static bool is_rest(const look *l, uint64_t id) {
  for (size_t i = 0; i < l->rest_count; i++)
    if (l->rest[i] == id) return true;
  return false;
}

// Whether a value is said in a sentence, and not listed under "Everything else".
static bool said(const look *l, const look_section *s, size_t prop) {
  return look_shown(l, s, &l->props[prop]) && !is_rest(l, l->props[prop].id);
}

static size_t said_count(const look *l, const look_section *s) {
  size_t count = 0;
  for (size_t p = s->first; p < s->first + s->count; p++) count += said(l, s, p);
  return count;
}

static const char *heading_of(look *l, const look_section *s, size_t scripts) {
  bool several = l->chosen_count > 1;
  if (is_place(l, s)) return several ? "Where each of them is" : "Where it is";
  if (s->script && scripts > 1) return look_text(l, "What %s does", s->name);
  if (s->script) return several ? "What each of them does" : "What it does";
  if (starts(l, s, "sprite.") || starts(l, s, "mesh."))
    return several ? "How each of them looks" : "How it looks";
  return s->name;
}

// The "..." of a component, at the end of the column.
static void part_ways(look *l, const look_section *s, bool near) {
  look_space(l);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "ways", .layout = SPFX_UI_ROW, .fade = near ? 0 : UNSEEN});
  look_part_more(l, (size_t)(s - l->sections));
  spfx_ui_end(l->ui);
}

static void heading_row(look *l, const look_section *s, size_t scripts, bool near) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "name",
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(OPEN_H)});
  look_prose_heading(l, heading_of(l, s, scripts));
  size_t at = (size_t)(s - l->sections);
  spfx_id file = s->script ? look_script_file(l, at) : (spfx_id){0};
  if (file.value) {
    const char *name = look_text(l, "Open %s", look_file_name(l, file));
    if (spfx_ui_button(l->ui, "Open",
                       &(spfx_ui_box){.id = "open file",
                                      .label = name,
                                      .tip = look_tip(l, LOOK_DO_OPEN_FILE, name),
                                      .style = SPFX_UI_STYLE_LINK,
                                      .text_size = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_M)}))
      look_ask(l, LOOK_DO_OPEN_FILE, at);
  }
  if (!is_place(l, s)) part_ways(l, s, near); // Everything has a place.
  spfx_ui_end(l->ui);
}

// Begins a part that knows whether the pointer or the keyboard is in it.
static bool part_begin(look *l, const char *id, uint64_t key, const char *label, spfx_ui_size gap) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = id,
                                      .key = key,
                                      .label = label,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .width = SPFX_UI_GROW,
                                      .gap = gap,
                                      // The page's own ground, which pointing at it doesn't change.
                                      .style = l->classes[LOOK_SIDE],
                                      .flags = SPFX_UI_CLICKABLE}); // Or the pointer isn't noticed in it.
  spfx_ui_signal s = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui));
  return s.hovered || s.focus_within;
}

// A sentence, with the mark of a value that was set by hand in the page's margin.
static void marked(look *l, size_t prop, bool near) {
  const look_prop *p = &l->props[prop];
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = "said", .key = p->id, .layout = SPFX_UI_STACK, .width = SPFX_UI_GROW});
  look_prose_prop(l, p);
  if (p->set && l->play == SES_EDITING) {
    // It reaches to the text, so that the pointer doesn't leave the part on its way to the mark.
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "margin",
                                        .role = SPFX_UI_ROLE_GROUP,
                                        .layout = SPFX_UI_ROW,
                                        .style = l->classes[LOOK_SIDE],
                                        .flags = SPFX_UI_CLICKABLE,
                                        .width = SPFX_UI_PT(LOOK_MARK_W + MARK_GAP),
                                        .offset = {-LOOK_MARK_W - MARK_GAP, MARK_DOWN},
                                        .fade = near ? 0 : UNSEEN});
    look_set_mark(l, prop);
    spfx_ui_end(l->ui);
  }
  spfx_ui_end(l->ui);
}

static void section(look *l, const look_section *s, size_t scripts) {
  // A script is named even with no field, because it is what the thing does.
  if (!said_count(l, s) && !s->script) return;
  bool near = part_begin(l, "section", s->type, s->name, LOOK_TOKEN(SPACE_S));
  look_prose_above(l);
  heading_row(l, s, scripts, near);
  // Closer to each other than to the heading, so that what belongs together stands together.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "lines", .width = SPFX_UI_GROW, .gap = LOOK_TOKEN(SPACE_XS)});
  for (size_t p = s->first; p < s->first + s->count; p++)
    if (said(l, s, p)) marked(l, p, near);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  look_part_seen(l, s->type);
}

// ---- What is in it ----

static void inside(look *l) {
  const look_node *n = only(l);
  if (!n || !n->count) return;
  uint32_t shown = l->all_parts == n->id || n->count <= MOST_PARTS ? n->count : MOST_PARTS;
  look_prose_part(l, "inside", 0);
  look_prose_above(l);
  look_prose_heading(l, "What is in it");
  look_prose_begin(l, "parts", "What is in it");
  for (uint32_t i = 0; i < shown; i++) {
    const look_node *child = &l->nodes[n->first + i];
    if (look_prose_name(l, child->id, child->row.name)) {
      l->wanted = child->row.item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
    }
    look_prose_word(l, i + 1 < n->count ? "," : ".", 1, true);
  }
  if (shown < n->count) {
    look_prose(l, "and");
    if (look_prose_link(l, "more", 0, look_text(l, "%u more", n->count - shown), NULL)) l->all_parts = n->id;
    look_prose_word(l, ".", 1, true);
  }
  if (look_can(l, LOOK_DO_ADD_INSIDE, NULL) &&
      look_prose_link(l, "add inside", 0, "Add something",
                      look_tip(l, LOOK_DO_ADD_INSIDE, look_words(l, LOOK_DO_ADD_INSIDE))))
    look_ask(l, LOOK_DO_ADD_INSIDE, 0);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// ---- Everything else ----

// Whether a value is listed there. What was listed once stays, also when it has been set since.
static bool listed(const look *l, const look_section *s, size_t prop) {
  return !look_shown(l, s, &l->props[prop]) || is_rest(l, l->props[prop].id);
}

static size_t listed_count(const look *l) {
  size_t count = 0;
  for (size_t i = 0; i < l->section_count; i++) {
    const look_section *s = &l->sections[i];
    for (size_t p = s->first; p < s->first + s->count; p++) count += listed(l, s, p);
  }
  return count;
}

// The name over a component's values, as large as their labels and in the text's ink, which tells them apart.
static void group_name(look *l, const look_section *s, bool near) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "name",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .pad_x = SPFX_UI_PT(LOOK_MARK_W),
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(GROUP_H)});
  spfx_ui_label(l->ui, s->name, &(spfx_ui_box){.id = "title"});
  // A component without a sentence has its "..." here, or it couldn't be taken off.
  if (!said_count(l, s) && !s->script) part_ways(l, s, near);
  spfx_ui_end(l->ui);
}

static void rest_of(look *l, const look_section *s) {
  bool began = false;
  for (size_t p = s->first; p < s->first + s->count; p++) {
    if (!listed(l, s, p)) continue;
    if (!began) {
      began = true;
      bool near = part_begin(l, "rest", s->type, s->name, LOOK_TOKEN(SPACE_XS));
      if (!is_place(l, s)) group_name(l, s, near);
      spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "rows", .width = SPFX_UI_GROW, .gap = LOOK_TOKEN(SPACE_S)});
    }
    if (!is_rest(l, l->props[p].id) && l->rest_count < LOOK_COUNT(l->rest))
      l->rest[l->rest_count++] = l->props[p].id;
    look_form_row(l, p);
  }
  if (!began) return;
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// How far "Everything else" is open, from 0 to 1. Asked before the sentences, which leave out what is listed.
static float opening(look *l) {
  uint64_t about = look_chosen_key(l);
  float open = spfx_ui_animate(l->ui, l->rest_box, 0, l->all_open ? 1.0f : 0.0f, SPFX_UI_D_MOVE);
  if (l->rest_for != about || (!l->all_open && open <= 0)) l->rest_count = 0;
  l->rest_for = about;
  return open;
}

// Opens in 160 ms by moving what is below it.
static void everything_else(look *l, float open) {
  if (!l->chosen_count) return;
  bool shows = l->all_open || open > 0;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "else", .width = SPFX_UI_GROW});
  if (listed_count(l) &&
      spfx_ui_button(
          l->ui, l->all_open ? "Hide everything else" : "Everything else",
          &(spfx_ui_box){.id = "all", .style = SPFX_UI_STYLE_LINK, .text_size = look_prose_size(l)})) {
    l->all_open = !l->all_open;
    spfx_ui_invalidate(l->ui, l->screen);
  }
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = "opening",
                               .layout = SPFX_UI_STACK,
                               .width = SPFX_UI_GROW,
                               .height = open < 1 ? SPFX_UI_PT(open * l->rest_height) : (spfx_ui_size){0},
                               // While it opens or closes. A box that only clips would squeeze what is in it,
                               // and there would be nothing to measure and nothing to see until the end.
                               .flags = open < 1 ? SPFX_UI_SCROLL_Y : 0});
  l->rest_box = spfx_ui_last_id(l->ui);
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = "values",
                               .width = SPFX_UI_GROW,
                               .gap = LOOK_TOKEN(SPACE_L), // Above a group's name.
                               // Clear of the link above; part of what opens, so nothing jumps.
                               .pad_y = shows ? LOOK_TOKEN(SPACE_S) : (spfx_ui_size){0},
                               .offset = {-LOOK_MARK_W, 0}}); // Their labels begin where the text does.
  if (shows)
    for (size_t i = 0; i < l->section_count; i++) rest_of(l, &l->sections[i]);
  spfx_ui_end(l->ui);
  float height = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui)).h;
  if (shows && height != l->rest_height) {
    l->rest_height = height;
    spfx_ui_invalidate(l->ui, l->screen);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// ---- What you can do with it ----

static const char *name_of(look *l, ses_item item) {
  ses_row row;
  return ses_row_of(l->ses, item, &row) ? look_short(l, row.name) : NULL;
}

// "It can be ...", only what is true right now.
static void sentence_of(look *l, look_para *p, const char *begins, look_verb *verbs, size_t count,
                        bool comma) {
  count = look_prose_can(l, verbs, count);
  if (!count) return;
  look_para_words(p, begins);
  look_para_list(l, p, verbs, count, false, comma);
  look_para_mark(p, ".");
}

static void changes(look *l, look_para *p) {
  bool several = l->chosen_count > 1, parts = false;
  look_verb be[] = {
      {NULL, "renamed", NULL, LOOK_DO_RENAME},
      {NULL, "duplicated", NULL, LOOK_DO_DUPLICATE},
      {NULL, "copied", NULL, LOOK_DO_COPY},
      {NULL, "cut", NULL, LOOK_DO_CUT},
      {NULL, l->family.count && l->family.off ? "switched on" : "switched off", NULL, LOOK_DO_SWITCH},
      {NULL, "deleted", NULL, LOOK_DO_DELETE}};
  sentence_of(l, p, several ? "They can be" : "It can be", be, LOOK_COUNT(be), false);
  for (size_t i = 0; i < l->section_count; i++) parts |= !is_place(l, &l->sections[i]);
  look_verb have[] = {{NULL, parts ? "another component" : "a component", NULL, LOOK_DO_ADD_PART},
                      {NULL, "something inside it", NULL, LOOK_DO_ADD_INSIDE}};
  sentence_of(l, p, several ? "They could also have" : "It could also have", have, LOOK_COUNT(have), true);
  // The names of where it would go, and of what it would come out of.
  ses_item into, after;
  const char *why = NULL, *in = NULL, *out = NULL;
  if (look_order(l, LOOK_DO_INTO, &into, &after, &why)) in = name_of(l, into);
  if (l->family.count && !l->family.apart && l->family.parent)
    out = look_short(l, l->nodes[l->family.parent].row.name);
  look_verb go[] = {{NULL, "up", NULL, LOOK_DO_UP},
                    {NULL, "down", NULL, LOOK_DO_DOWN},
                    {NULL, in ? look_text(l, "into %s", in) : "in", NULL, LOOK_DO_INTO},
                    {NULL, out ? look_text(l, "out of %s", out) : "out", NULL, LOOK_DO_OUT}};
  sentence_of(l, p, several ? "In the list they can go" : "In the list it can go", go, LOOK_COUNT(go), false);
}

static void what_can_be_done(look *l) {
  if (!l->chosen_count) return;
  look_para p = {.count = 0};
  if (l->play != SES_EDITING)
    look_para_stop_first(&p);
  else
    changes(l, &p);
  if (!p.count) return;
  look_prose_part(l, "actions", 0);
  look_prose_above(l);
  look_prose_heading(l, l->chosen_count > 1 ? "What you can do with them" : "What you can do with it");
  look_do pressed = look_para_show(l, "paragraph", &p);
  if (pressed) look_ask(l, pressed, 0);
  spfx_ui_end(l->ui);
}

bool look_pages_says(const look *l, size_t change) {
  if (!l->chosen_count) return false;
  for (size_t i = 0; i < l->section_count; i++) {
    const look_section *s = &l->sections[i];
    for (size_t p = s->first; p < s->first + s->count; p++)
      if (l->props[p].tuned && l->props[p].change == change) return said(l, s, p) || l->all_open;
  }
  return false;
}

void look_pages_thing(look *l) {
  size_t scripts = 0;
  for (size_t i = 0; i < l->section_count; i++) scripts += l->sections[i].script;
  float open = opening(l);
  for (size_t i = 0; i < l->section_count; i++) section(l, &l->sections[i], scripts);
  inside(l);
  everything_else(l, open);
  what_can_be_done(l);
}
