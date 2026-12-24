// The sentences of Pages: words that wrap, links among them, lists said as a person says them, and a property
// as a sentence with its value in it (docs/design/pages.md).
#include "look/parts.h"

#include <ctype.h>

// A line of TEXT_L. A link is made no higher than the words around it, or its line would stand lower than
// the others.
#define LINE_H     21.0f
#define WORD_GAP   5.0f
#define EDGE_GAP   2.0f  // Between the edge of a value and a comma.
#define LINKS_GAP  12.0f // Before links behind a sentence, and between them.
#define SHORT_WORD 5     // Bytes: "m/s²" takes them all.

float look_prose_size(look *l) {
  return spfx_ui_points(l->ui, SPFX_UI_N_TEXT_L);
}

// Parts have SPACE_XL between them already. This and the gap to the heading make it the 36 above a heading.
void look_prose_above(look *l) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "above", .height = LOOK_TOKEN(SPACE_XS)});
}

void look_prose_heading(look *l, const char *text) {
  spfx_ui_label(
      l->ui, text,
      &(spfx_ui_box){.id = "heading", .role = SPFX_UI_ROLE_HEADING, .style = l->classes[LOOK_HEADING]});
}

void look_prose_part(look *l, const char *id, uint64_t key) {
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = id, .key = key, .width = SPFX_UI_GROW, .gap = LOOK_TOKEN(SPACE_S)});
}

void look_prose_begin(look *l, const char *id, const char *label) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = id,
                                      .label = label,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_START,
                                      .gap = SPFX_UI_PT(WORD_GAP),
                                      .width = SPFX_UI_GROW,
                                      .flags = SPFX_UI_WRAP});
}

// `high` is how high the line has to be, 0: as high as the word.
static void word(look *l, const char *from, size_t length, uint16_t style, bool glued, float high) {
  spfx_ui_label(l->ui, look_text(l, "%.*s", (int)length, from),
                &(spfx_ui_box){.id = "word",
                               .role = SPFX_UI_ROLE_HIDDEN,
                               .style = style,
                               .height = high > 0 ? SPFX_UI_PT(high) : (spfx_ui_size){0},
                               .text_size = look_prose_size(l),
                               .flags = glued ? SPFX_UI_GLUE : 0});
}

void look_prose_word(look *l, const char *from, size_t length, bool glued) {
  word(l, from, length, 0, glued, 0);
}

static void words_to(look *l, const char *from, const char *to, uint16_t style, float high) {
  // Punctuation that goes on from a value or a link stays with it. Further on, a quote or a bracket begins a
  // word like any other.
  for (bool first = true; from < to; first = false) {
    while (from < to && *from == ' ') from++;
    const char *end = from;
    while (end < to && *end != ' ') end++;
    if (end > from) word(l, from, (size_t)(end - from), style, first && strchr(".,:;!?", *from), high);
    from = end;
  }
}

// Room behind a word that belongs to it, so that no line begins with it.
static void room_behind(look *l, float points) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "gap",
                                     .width = SPFX_UI_PT(points),
                                     .height = SPFX_UI_PT(1),
                                     .role = SPFX_UI_ROLE_HIDDEN,
                                     .flags = SPFX_UI_GLUE});
}

void look_prose_links_begin(look *l) {
  room_behind(l, LINKS_GAP - WORD_GAP);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "links",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_START,
                                      .gap = SPFX_UI_PT(LINKS_GAP),
                                      .flags = SPFX_UI_WRAP});
}

void look_prose(look *l, const char *text) {
  words_to(l, text, text + strlen(text), 0, 0);
}

bool look_prose_link(look *l, const char *id, uint64_t key, const char *text, const char *tip) {
  return spfx_ui_button(l->ui, text,
                        &(spfx_ui_box){.id = id,
                                       .key = key,
                                       .tip = tip,
                                       .style = SPFX_UI_STYLE_LINK,
                                       .height = SPFX_UI_PT(LINE_H),
                                       .text_size = look_prose_size(l)});
}

bool look_prose_name(look *l, uint64_t key, const char *name) {
  const char *text = look_short(l, name); // A link is one box, which a long name would push off the page.
  return look_prose_link(l, "part", key, text, text == name ? NULL : name);
}

size_t look_prose_can(const look *l, look_verb *verbs, size_t count) {
  size_t kept = 0;
  for (size_t i = 0; i < count; i++)
    if (look_can(l, verbs[i].what, NULL)) verbs[kept++] = verbs[i];
  return kept;
}

// ---- Paragraphs ----

static void add(look_para *p, look_piece piece) {
  if (p->count < LOOK_COUNT(p->piece)) p->piece[p->count++] = piece;
}

void look_para_words(look_para *p, const char *words) {
  add(p, (look_piece){.text = words});
}

void look_para_muted(look_para *p, const char *words) {
  add(p, (look_piece){.text = words, .muted = true});
}

void look_para_mark(look_para *p, const char *mark) {
  add(p, (look_piece){.text = mark, .glued = true});
}

void look_para_link(look_para *p, const char *words, look_do what) {
  add(p, (look_piece){.text = words, .what = what});
}

// The first letter of a sentence that begins with a verb.
static const char *capital(look *l, const char *text) {
  return look_text(l, "%c%s", toupper((unsigned char)text[0]), text + 1);
}

void look_para_list(look *l, look_para *p, const look_verb *verbs, size_t count, bool first, bool comma) {
  for (size_t i = 0; i < count; i++) {
    look_verb v = verbs[i];
    if (!i && first && v.before) v.before = capital(l, v.before);
    if (!i && first && !v.before) v.link = capital(l, v.link);
    if (i && i + 1 == count) look_para_words(p, "or");
    if (v.before) look_para_words(p, v.before);
    look_para_link(p, v.link, v.what);
    if (v.after) look_para_words(p, v.after);
    // No comma between the last two, unless the sentence needs one to be read.
    if (i + 2 < count || (i + 2 == count && comma)) look_para_mark(p, ",");
  }
}

void look_para_stop_first(look_para *p) {
  look_para_words(p, "Stop the game to change more than these values.");
  look_para_link(p, "Stop", LOOK_DO_PLAY);
}

// The link of a paragraph. True when it was pressed.
static bool para_link(look *l, const look_piece *piece) {
  if (piece->what == LOOK_DO_CHOOSE) // Its words say what it chooses.
    return look_prose_link(l, "start", 0, piece->text, NULL);
  if (piece->what == LOOK_DO_PLAY)
    return look_prose_link(l, "stop", 0, piece->text,
                           look_tip(l, LOOK_DO_PLAY, "Stop and go back to editing"));
  // Adding a component has one name in all arrangements, whether it is a button or this link.
  const char *id = piece->what == LOOK_DO_ADD_PART ? "add part" : look_action_of(piece->what)->id;
  bool pressed = look_prose_link(l, id, 0, piece->text, look_tip(l, piece->what, look_words(l, piece->what)));
  if (piece->what == LOOK_DO_ADD_PART) look_part_list(l); // It hangs from its link.
  return pressed;
}

look_do look_para_show(look *l, const char *id, const look_para *p) {
  const char *all = "";
  for (size_t i = 0; i < p->count; i++)
    all = look_text(l, "%s%s%s", all, i && !p->piece[i].glued ? " " : "", p->piece[i].text);
  look_prose_begin(l, id, all);
  look_do pressed = LOOK_DO_NONE;
  for (size_t i = 0; i < p->count; i++) {
    const look_piece *piece = &p->piece[i];
    const char *text = piece->text;
    if (piece->what) {
      if (para_link(l, piece)) pressed = piece->what;
    } else if (piece->glued) {
      word(l, text, strlen(text), 0, true, 0);
    } else {
      words_to(l, text, text + strlen(text), piece->muted ? SPFX_UI_STYLE_MUTED : 0, 0);
    }
  }
  spfx_ui_end(l->ui);
  return pressed;
}

// Words of a sentence with a value in it. They are as high as the value, so that every line of the page's
// sentences is, also one that has only words.
static void says_words(look *l, const char *from, const char *to) {
  words_to(l, from, to, 0, LOOK_SAYS_H);
}

void look_prose_clear(look *l) {
  if (l->prefs.high_contrast) room_behind(l, EDGE_GAP);
}

// What a tried value was, and both ways out, behind the sentence it belongs to: the eye is there already.
static void tried(look *l, const look_prop *p) {
  if (!p->tuned || l->held == p->id) return;
  size_t prop = (size_t)(p - l->props);
  const char *text = p->differ ? p->live ? "They were different before." : "You tried other values."
                     : p->live ? "It was"
                               : "You tried";
  says_words(l, text, text + strlen(text));
  if (!p->differ)
    spfx_ui_label(l->ui, look_text(l, "%s.", look_as_said(l, p, p->other)),
                  &(spfx_ui_box){.id = "other",
                                 .style = p->live ? 0 : SPFX_UI_STYLE_CHANGED,
                                 .height = SPFX_UI_PT(LOOK_SAYS_H),
                                 .text_size = look_prose_size(l)});
  look_prose_links_begin(l);
  if (spfx_ui_button(l->ui, "Keep",
                     &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK,
                                    .height = SPFX_UI_PT(LOOK_SAYS_H),
                                    .text_size = look_prose_size(l),
                                    .tip = look_keep_tip(l, p),
                                    .flags = p->cannot_keep ? SPFX_UI_DISABLED : 0}))
    look_ask_row(l, LOOK_DO_KEEP, prop);
  if (spfx_ui_button(l->ui, "Discard",
                     &(spfx_ui_box){.style = SPFX_UI_STYLE_LINK,
                                    .height = SPFX_UI_PT(LOOK_SAYS_H),
                                    .text_size = look_prose_size(l),
                                    .tip = look_discard_tip(l, p, true)}))
    look_ask_row(l, LOOK_DO_DISCARD, prop);
  spfx_ui_end(l->ui);
}

// What a sentence goes on with behind its value. A short word there is most often the unit, and stays with
// its number.
static void behind_value(look *l, const look_prop *p, const char *text) {
  bool words = p->p.info->count > 1 || p->p.info->kind == SPFX_KIND_ENTITY; // Those have no edge (value.c).
  if (text[0] != ' ' && !words) look_prose_clear(l);
  const char *end = text[0] == ' ' ? text + 1 + strcspn(text + 1, " ") : text;
  size_t length = (size_t)(end - text);
  if (length > 1 && length <= SHORT_WORD + 1) {
    room_behind(l, WORD_GAP);
    word(l, text + 1, length - 1, 0, true, LOOK_SAYS_H);
    text = end;
  }
  says_words(l, text, text + strlen(text));
}

// `says` holds {} where the value goes.
static void sentence(look *l, const look_prop *p, const char *says) {
  const char *hole = strstr(says, "{}");
  if (!hole) hole = says + strlen(says);
  look_prose_begin(l, p->p.key, p->p.label);
  look_value_ways(l, p); // It takes the line that has just begun.
  says_words(l, says, hole);
  look_value(l, p, LOOK_IN_SENTENCE);
  behind_value(l, p, *hole ? hole + 2 : hole);
  // A box to tick ends no sentence.
  if (p->p.info->kind != SPFX_KIND_BOOL || (*hole && hole[2])) word(l, ".", 1, 0, true, LOOK_SAYS_H);
  tried(l, p);
  spfx_ui_end(l->ui);
}

// Always about one thing, as a script's author writes it. Of several, the heading says "each".
static const char *says_of(const look_prop *p) {
  static const struct {
    const char *key, *says;
  } own[] = {{"transform.position", "Stands at {}"},
             {"transform.rotation", "Is turned by {}"},
             {"transform.scale", "Is {} times its own size"}};
  for (size_t i = 0; i < LOOK_COUNT(own); i++)
    if (!strcmp(p->p.key, own[i].key)) return own[i].says;
  return p->p.says;
}

void look_prose_prop(look *l, const look_prop *p) {
  const char *says = says_of(p);
  if (says) {
    sentence(l, p, says);
    return;
  }
  look_prose_begin(l, p->p.key, p->p.label);
  look_value_ways(l, p); // It takes the line that has just begun.
  spfx_ui_label(l->ui, p->p.label,
                &(spfx_ui_box){.id = "label",
                               .width = LOOK_TOKEN(LABEL_W),
                               .height = SPFX_UI_PT(LOOK_SAYS_H),
                               .style = SPFX_UI_STYLE_MUTED,
                               .text_size = look_prose_size(l),
                               .tip = p->p.doc});
  look_value(l, p, LOOK_IN_SENTENCE);
  tried(l, p);
  spfx_ui_end(l->ui);
}
