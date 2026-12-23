// Pages: beside the scene stands a page that says in sentences what the selected thing is and does. A word on
// a quiet fill can be changed (docs/design/pages.md).
#include "look/parts.h"

#include <ctype.h>

#define PAGE_SHARE  0.44f
#define TEXT_W      620.0f
#define EDGE        40.0f
#define COLUMN_W    210.0f  // Of the index, at least.
#define NARROW      1000.0f // Below this the page is under the scene.
#define SHORT_INDEX 106.0f  // Three rows: what is chosen, and what the fade lies on.
#define STEP        20.0f   // Of the index, for each level.
#define FADE_ROWS   2       // What the fade at the lower edge of the index may lie on.

// ---- Sentences ----

static void word(look *l, const char *from, size_t length, bool glued) {
  spfx_ui_label(l->ui, look_text(l, "%.*s", (int)length, from),
                &(spfx_ui_box){.id = "word", .role = SPFX_UI_ROLE_HIDDEN, .flags = glued ? SPFX_UI_GLUE : 0});
}

static void words_to(look *l, const char *from, const char *to) {
  while (from < to) {
    while (from < to && *from == ' ') from++;
    const char *end = from;
    while (end < to && *end != ' ') end++;
    if (end > from) word(l, from, (size_t)(end - from), ispunct((unsigned char)*from) != 0);
    from = end;
  }
}

static void words(look *l, const char *text) {
  words_to(l, text, text + strlen(text));
}

static void sentence_begin(look *l, const char *id, const char *label) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = id,
                                      .label = label,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_START,
                                      .gap = SPFX_UI_PT(5),
                                      .width = SPFX_UI_GROW,
                                      .flags = SPFX_UI_WRAP});
}

// What a tried value was, and both ways out, behind the sentence it belongs to: the eye is there already.
static void tried(look *l, const look_prop *p) {
  if (!p->tuned || l->held == p->id) return;
  const look_tried *c = &l->tried[p->change];
  const char *what, *other = look_other(l, p, &what);
  words(l, p->live ? "It was" : "You tried");
  spfx_ui_label(l->ui, look_text(l, "%s.", other),
                &(spfx_ui_box){.id = "other", .style = p->live ? 0 : SPFX_UI_STYLE_CHANGED});
  look_gap(l, 2);
  if (spfx_ui_button(l->ui, "Keep",
                     &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK,
                                    .tip = c->cannot_keep ? c->cannot_keep : "Write it into the scene",
                                    .flags = c->cannot_keep ? SPFX_UI_DISABLED : 0}))
    look_ask(l, LOOK_DO_KEEP, p->change);
  look_gap(l, 2);
  if (spfx_ui_button(l->ui, "Discard", &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK}))
    look_ask(l, LOOK_DO_DISCARD, p->change);
}

// `says` holds {} where the value goes.
static void sentence(look *l, const look_prop *p, const char *says) {
  const char *hole = strstr(says, "{}");
  if (!hole) hole = says + strlen(says);
  sentence_begin(l, p->p.key, p->p.label);
  words_to(l, says, hole);
  look_value(l, p, LOOK_IN_SENTENCE);
  if (*hole) words(l, hole + 2);
  // A box to tick ends no sentence.
  if (p->p.info->kind != SPFX_KIND_BOOL || (*hole && hole[2])) word(l, ".", 1, true);
  tried(l, p);
  spfx_ui_end(l->ui);
}

static const char *says_of(const look *l, const look_prop *p) {
  static const struct {
    const char *key, *one, *several;
  } own[] = {{"transform.position", "Stands at {}", "Stand at {}"},
             {"transform.rotation", "Is turned by {}", "Are turned by {}"},
             {"transform.scale", "Is {} times its own size", "Are {} times their own size"}};
  for (size_t i = 0; i < LOOK_COUNT(own); i++)
    if (!strcmp(p->p.key, own[i].key)) return l->chosen_count > 1 ? own[i].several : own[i].one;
  return p->p.says;
}

static void line(look *l, const look_prop *p) {
  const char *says = says_of(l, p);
  if (says) {
    sentence(l, p, says);
    return;
  }
  sentence_begin(l, p->p.key, p->p.label);
  spfx_ui_label(
      l->ui, p->p.label,
      &(spfx_ui_box){
          .id = "label", .width = LOOK_TOKEN(LABEL_W), .style = SPFX_UI_STYLE_MUTED, .tip = p->p.doc});
  look_value(l, p, LOOK_IN_SENTENCE);
  tried(l, p);
  spfx_ui_end(l->ui);
}

// ---- The page ----

static void heading(look *l, const char *text) {
  spfx_ui_label(l->ui, text,
                &(spfx_ui_box){.id = "heading",
                               .role = SPFX_UI_ROLE_HEADING,
                               .style = l->classes[LOOK_STRONG],
                               .text_size = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_L)});
}

static void part_begin(look *l, const char *id, uint64_t key) {
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = id, .key = key, .width = SPFX_UI_GROW, .gap = LOOK_TOKEN(SPACE_S)});
}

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

static bool about_page(const look *l, const ses_problem *p) {
  if (p->severity == SPFX_NOTE) return false;
  return !l->chosen_count || (p->item.id.value && p->item.id.value == l->chosen.id.value);
}

static void troubles(look *l) {
  for (size_t i = 0; i < l->problem_count; i++) {
    if (!about_page(l, &l->problems[i])) continue;
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "trouble",
                                        .key = l->problems[i].key,
                                        .style = l->classes[LOOK_TROUBLE],
                                        .width = SPFX_UI_GROW,
                                        .pad_x = LOOK_TOKEN(SPACE_M),
                                        .pad_y = LOOK_TOKEN(SPACE_M)});
    look_problem(l, i, !l->chosen_count);
    spfx_ui_end(l->ui);
  }
}

static void section(look *l, const look_section *s) {
  size_t shown = 0;
  for (size_t p = s->first; p < s->first + s->count; p++) shown += look_shown(l, s, &l->props[p]);
  if (!shown) return;
  part_begin(l, "section", s->type);
  bool place = !strncmp(l->props[s->first].p.key, "transform.", 10);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "name",
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_GROW});
  heading(l, place       ? (l->chosen_count > 1 ? "Where they are" : "Where it is")
             : s->script ? look_text(l, "What %s does", s->name)
                         : s->name);
  look_space(l);
  look_section_ways(l, s);
  spfx_ui_end(l->ui);
  for (size_t p = s->first; p < s->first + s->count; p++)
    if (look_shown(l, s, &l->props[p])) line(l, &l->props[p]);
  spfx_ui_end(l->ui);
  look_part_seen(l, s->type);
}

// The things in the selected one, as links.
static void inside(look *l) {
  const look_node *n = l->chosen_count == 1 ? look_node_of(l, look_node_id(l->chosen)) : NULL;
  if (!n || !n->count) return;
  part_begin(l, "inside", 0);
  heading(l, "What is in it");
  sentence_begin(l, "parts", "What is in it");
  for (uint32_t i = 0; i < n->count; i++) {
    const ses_row *row = &l->nodes[n->first + i].row;
    if (spfx_ui_button(
            l->ui, row->name,
            &(spfx_ui_box){.id = "part", .key = l->nodes[n->first + i].id, .style = SPFX_UI_STYLE_LINK})) {
      l->wanted = row->item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
    }
    word(l, i + 1 < n->count ? "," : ".", 1, true);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

#define MOST_LIVELY 6

// What has a script or an event sheet, because that is where a game happens.
static void lively(look *l) {
  size_t count = l->scripted_count, shown = 0;
  if (!count) return;
  part_begin(l, "lively", 0);
  heading(l, "What has a script");
  sentence_begin(l, "parts", "What has a script");
  while (shown < count && (shown < MOST_LIVELY || l->all_lively)) {
    const look_node *n = &l->nodes[l->scripted[shown]];
    if (spfx_ui_button(l->ui, n->row.name,
                       &(spfx_ui_box){.id = "part", .key = n->id, .style = SPFX_UI_STYLE_LINK})) {
      l->wanted = n->row.item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
    }
    word(l, ++shown < count ? "," : ".", 1, true);
  }
  if (count > shown) {
    word(l, "and", 3, false);
    if (spfx_ui_button(l->ui, look_text(l, "%zu more", count - shown),
                       &(spfx_ui_box){.id = "more", .style = SPFX_UI_STYLE_LINK}))
      l->all_lively = true;
    word(l, ".", 1, true);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

static void key_line(look *l, look_do what, const char *does) {
  const char *keys = look_chord(l, what);
  if (!keys) return;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "key",
                                      .key = (uint64_t)what,
                                      .label = does,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .width = SPFX_UI_GROW});
  spfx_ui_label(l->ui, keys, &(spfx_ui_box){.id = "keys", .width = SPFX_UI_PT(64)});
  spfx_ui_label(l->ui, does,
                &(spfx_ui_box){.id = "does", .style = SPFX_UI_STYLE_MUTED, .width = SPFX_UI_GROW});
  spfx_ui_end(l->ui);
}

#define NAME_H      42.0f // The name's own height, so that nothing moves when it becomes a field.
#define MOST_AROUND 6     // Things around it that are named.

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

static void page(look *l, bool below) {
  uint64_t about = look_node_id(l->chosen) + l->chosen_count + 1; // Another thing's page starts at its top.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "page",
                                      .key = about,
                                      .label = l->title,
                                      .style = l->classes[LOOK_SIDE],
                                      .width = below ? SPFX_UI_GROW : SPFX_UI_PT(l->side[LOOK_PAGES][1]),
                                      .height = SPFX_UI_GROW,
                                      .pad_x = SPFX_UI_PT(EDGE),
                                      .pad_y = SPFX_UI_PT(EDGE - 8),
                                      .flags = SPFX_UI_SCROLL_Y});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "text",
                                      .width = {.kind = SPFX_UI_SIZE_GROW, .value = 1, .max = TEXT_W},
                                      .gap = LOOK_TOKEN(SPACE_XL)});
  part_begin(l, "top", 0);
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
  troubles(l);
  if (!l->chosen_count) {
    part_begin(l, "nothing", 0);
    if (l->node_count > 1)
      spfx_ui_label(l->ui, "Choose something in the scene, or in the list below it, to read about it here.",
                    &(spfx_ui_box){.id = "how", .width = SPFX_UI_GROW, .flags = SPFX_UI_WRAP});
    look_start_with(l);
    spfx_ui_end(l->ui);
    lively(l);
    part_begin(l, "keys", 0);
    heading(l, "Good to know");
    key_line(l, LOOK_DO_PLAY, "plays the scene, and stops it");
    key_line(l, LOOK_DO_FRAME, "brings what is chosen into view");
    key_line(l, LOOK_DO_UNDO, "takes the last change back");
    spfx_ui_end(l->ui);
  }
  for (size_t i = 0; i < l->section_count; i++) section(l, &l->sections[i]);
  inside(l);
  if (l->chosen_count && l->play == SES_EDITING) look_add_part(l, SPFX_UI_STYLE_LINK);
  if (l->prop_count) {
    if (spfx_ui_button(l->ui, l->all_open ? "Hide everything else" : "Everything else",
                       &(spfx_ui_box){.id = "all", .style = SPFX_UI_STYLE_LINK}))
      l->all_open = !l->all_open;
    if (l->all_open) look_form(l, false, LOOK_FORM_ALL);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// ---- Under the scene ----

#define ROOMY 780.0f // From this width on, every control of the bar fits with its words.
#define TIGHT 560.0f // Below this, only what can't be done anywhere else stays.

static void controls(look *l, float width) {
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

#define MANY 6

// Twelve pieces of ground are one thing to a reader. Whoever wants a piece finds it on the page of the whole.
static bool is_heap(const look *l, const look_node *n) {
  if (n->count <= MANY) return false;
  for (uint32_t i = 0; i < n->count; i++) {
    const look_node *child = &l->nodes[n->first + i];
    if (child->count || child->row.scripted || child->row.problems || ses_selected(l->ses, child->row.item))
      return false;
  }
  return true;
}

static void collect(look *l, const look_node *n, int depth) {
  for (uint32_t i = 0; i < n->shown; i++) {
    const look_node *child = look_child(l, n, i);
    bool found = l->filter[0], folded = !found && is_heap(l, child);
    // What was looked for stands alone, without what it lies in.
    if (!found || look_matches(child->row.name, l->filter))
      l->entries[l->entry_count++] =
          (look_entry){.node = (uint32_t)(child - l->nodes), .depth = found ? 0 : depth, .folded = folded};
    if (!folded) collect(l, child, depth + 1);
  }
}

// Only when the outline, the filter or what is chosen changed: there may be thousands.
static void read_entries(look *l) {
  uint64_t now = (l->matched * 31 + look_node_id(l->chosen)) * 31 + l->chosen_count + 1;
  if (now == l->entries_for) return;
  l->entries_for = now;
  if (l->entry_room < l->node_count) {
    l->entry_room = l->node_room;
    l->entries = look_grow(l->entries, l->entry_room, sizeof(*l->entries));
  }
  l->entry_count = 0;
  collect(l, l->nodes, 0);
  uint64_t chosen = l->chosen_count ? look_node_id(l->chosen) : 0;
  l->entry_chosen = l->entry_count;
  for (size_t i = 0; chosen && i < l->entry_count; i++)
    if (l->nodes[l->entries[i].node].id == chosen) l->entry_chosen = i;
}

static bool index_entry(look *l, const look_entry *e, uint64_t lit, float width) {
  const look_node *node = &l->nodes[e->node];
  const ses_row *row = &node->row;
  bool chosen = ses_selected(l->ses, row->item);
  look_class style = chosen ? LOOK_ROW_CHOSEN : lit == node->id ? LOOK_ROW_HOVERED : LOOK_ROW;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "thing",
                                      .key = node->id,
                                      .label = row->name,
                                      .role = SPFX_UI_ROLE_LIST_ITEM,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_S),
                                      .style = l->classes[style],
                                      .width = SPFX_UI_PT(width),
                                      .height = SPFX_UI_GROW,
                                      .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE});
  if (e->depth)
    look_gap(l, STEP * (float)e->depth - spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S)); // And the row's.
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                     .icon = (uint8_t)look_kind_icon(row->kind),
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  if (look_renames(l, node->id))
    look_name_field(l, &(spfx_ui_box){.width = SPFX_UI_GROW});
  else
    spfx_ui_label(l->ui, row->name,
                  &(spfx_ui_box){.id = "name",
                                 .width = SPFX_UI_GROW,
                                 .tip = strlen(row->name) > 18 ? row->name : NULL,
                                 .style = row->active ? 0 : SPFX_UI_STYLE_MUTED});
  if (row->off) look_off_eye(l, node, 20);
  if (e->folded)
    spfx_ui_label(l->ui, look_text(l, "%u parts", node->count),
                  &(spfx_ui_box){.id = "parts", .style = l->classes[LOOK_SMALL]});
  if (row->problems)
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "problem",
                                       .icon = SPFX_UI_ICON_PROBLEM,
                                       .label = "Has a problem",
                                       .style = l->classes[LOOK_ALARM]});
  spfx_ui_end(l->ui);
  spfx_ui_id id = spfx_ui_last_id(l->ui);
  spfx_ui_signal s = spfx_ui_get_signal(l->ui, id);
  if (s.activated) {
    l->wanted = row->item;
    look_place_stop(l);
    look_ask(l, LOOK_DO_CHOOSE, 0);
  }
  if (s.context && !chosen) { // A menu is about what is chosen.
    ses_select_item(l->ses, row->item, SES_SELECT_ONLY);
    spfx_ui_invalidate(l->ui, l->screen);
  }
  if (s.focused) l->listed = true;
  if (look_thing_menu(l, id)) l->listed = true; // So a name is changed here.
  return s.hovered;
}

static void things(look *l, float width, float height) {
  read_entries(l);
  const look_entry *all = l->entries;
  size_t count = l->entry_count;
  size_t columns = (size_t)fmaxf(1, floorf((width - 32) / COLUMN_W)), rows = (count + columns - 1) / columns;
  // Between the columns, and at both ends that of the list and that of its rows.
  float space = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S);
  float each = floorf((width - space * (float)(columns + 3)) / (float)columns);
  uint64_t lit = look_lit(l);
  ses_item under = {0};
  int64_t row;
  int64_t top = 0; // The first row that is wholly in view.
  if (l->finding) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "find",
                                        .style = l->classes[LOOK_SIDE],
                                        .pad_x = LOOK_TOKEN(SPACE_L),
                                        .pad_y = LOOK_TOKEN(SPACE_XS),
                                        .width = SPFX_UI_GROW});
    look_filter(l);
    spfx_ui_end(l->ui);
  }
  spfx_ui_id last = {0}, *ids = look_keep(l, (rows + 1) * sizeof(*ids));
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "index",
                                      .style = l->classes[LOOK_SIDE],
                                      .layout = SPFX_UI_STACK,
                                      // Around the list and not in it, where cut rows would show.
                                      .pad_y = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(height)});
  look_list_empty(l);
  spfx_ui_list_begin(l->ui, "Everything in the scene",
                     &(spfx_ui_list_desc){.count = (int64_t)rows,
                                          .box = {.style = l->classes[LOOK_SIDE],
                                                  .width = SPFX_UI_GROW,
                                                  .height = SPFX_UI_GROW,
                                                  .pad_x = LOOK_TOKEN(SPACE_S)}});
  while (spfx_ui_list_next(l->ui, &row)) {
    // The rows are only there to hold the columns, so the keyboard goes on to the first thing in one.
    bool forward = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).focused;
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "row",
                                        .layout = SPFX_UI_ROW,
                                        .gap = LOOK_TOKEN(SPACE_S),
                                        .width = SPFX_UI_GROW,
                                        .height = SPFX_UI_GROW});
    for (size_t c = 0; c < columns; c++) { // Read down, then across, as an index is.
      size_t at = (size_t)row + c * rows;
      if (at >= count)
        spfx_ui_leaf(l->ui,
                     &(spfx_ui_box){.id = "none", .width = SPFX_UI_PT(each), .role = SPFX_UI_ROLE_HIDDEN});
      else if (index_entry(l, &all[at], lit, each))
        under = l->nodes[all[at].node].row.item;
      if (forward && !c) spfx_ui_focus(l->ui, spfx_ui_last_id(l->ui));
    }
    spfx_ui_end(l->ui);
    ids[row] = spfx_ui_last_id(l->ui);
    if (row + 1 == (int64_t)rows) last = ids[row];
  }
  spfx_ui_list_end(l->ui);
  // What was chosen in the scene is found in the index without looking for it.
  spfx_ui_id list = spfx_ui_last_id(l->ui);
  l->outline = list;
  spfx_rect box = spfx_ui_rect_of(l->ui, list), end = spfx_ui_rect_of(l->ui, last);
  while (top < (int64_t)rows && (!ids[top].id || spfx_ui_rect_of(l->ui, ids[top]).y < box.y)) top++;
  uint64_t shows = 0;
  size_t i = l->entry_chosen;
  if (i < count) {
    shows = look_node_id(l->chosen);
    int64_t at = (int64_t)(i % rows),
            below = at + FADE_ROWS < (int64_t)rows ? at + FADE_ROWS : (int64_t)rows - 1;
    size_t place = (i * 31 + rows) * 31 + columns; // It moves when others come and go.
    // Whoever has scrolled to something else isn't pulled back by a game that makes things all the time.
    if (shows != l->index_shows || (place != l->index_place && l->index_seen)) {
      l->index_settles = 2;
      l->index_seen = true;
      // One that is further down comes up as far as the fade reaches, or it would look switched off there.
      spfx_ui_list_reveal(l->ui, list, at < top ? at : below);
    } else if (place == l->index_place && !l->index_settles) {
      spfx_rect r = spfx_ui_rect_of(l->ui, ids[at]);
      l->index_seen = ids[at].id && r.y >= box.y - 1 && r.y + r.h <= box.y + box.h + 1;
    }
    l->index_place = place;
  }
  l->index_shows = shows;
  // The list scrolls with the next frame, and only the one after it can tell where the end is.
  if (l->index_settles) {
    l->index_settles--;
    spfx_ui_invalidate(l->ui, l->screen);
  }
  // Without this a list whose rows end exactly at the edge looks complete.
  if (!last.id || end.y + end.h > box.y + box.h + 1) look_goes_on(l);
  spfx_ui_end(l->ui);
  uint64_t now = look_node_id(under);
  if (now || l->lit_by_list) ses_set_hovered(l->ses, under);
  l->lit_by_list = now != 0;
}

// A narrow window: the page goes under the scene, and the index becomes a short list between them.
static void one_below_the_other(look *l, float wide, float high) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "pages", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_PT(floorf(high * 0.4f))});
  controls(l, wide);
  things(l, wide, SHORT_INDEX);
  spfx_ui_separator(l->ui);
  page(l, true);
  spfx_ui_end(l->ui);
}

void look_pages(look *l) {
  spfx_window_info window = spfx_get_window(l->app);
  float wide = (float)window.width / l->zoom, *side = l->side[LOOK_PAGES];
  if (wide < NARROW) {
    one_below_the_other(l, wide, (float)window.height / l->zoom);
    return;
  }
  if (side[1] <= 0) side[1] = floorf(fminf(wide * PAGE_SHARE, TEXT_W + 2 * EDGE));
  if (side[0] <= 0) side[0] = 226; // Seven rows, so that none is cut in two at the top.
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = "pages", .layout = SPFX_UI_ROW, .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "left", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  controls(l, wide - side[1]);
  spfx_ui_splitter(l->ui, "Height of the index", SPFX_UI_END, &side[0], 90, 420);
  things(l, wide - side[1], side[0]);
  spfx_ui_end(l->ui);
  spfx_ui_splitter(l->ui, "Width of the page", SPFX_UI_END, &side[1], 380, TEXT_W + 2 * EDGE);
  page(l, false);
  spfx_ui_end(l->ui);
}
