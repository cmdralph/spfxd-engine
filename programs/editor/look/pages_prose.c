// The sentences of Pages: words that wrap, links among them, and a property said as a sentence with its value
// in it (docs/design/pages.md).
#include "look/parts.h"

#include <ctype.h>

void look_prose_heading(look *l, const char *text) {
  spfx_ui_label(l->ui, text,
                &(spfx_ui_box){.id = "heading",
                               .role = SPFX_UI_ROLE_HEADING,
                               .style = l->classes[LOOK_STRONG],
                               .text_size = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_L)});
}

void look_prose_part(look *l, const char *id, uint64_t key) {
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = id, .key = key, .width = SPFX_UI_GROW, .gap = LOOK_TOKEN(SPACE_S)});
}

void look_prose_word(look *l, const char *from, size_t length, bool glued) {
  spfx_ui_label(l->ui, look_text(l, "%.*s", (int)length, from),
                &(spfx_ui_box){.id = "word", .role = SPFX_UI_ROLE_HIDDEN, .flags = glued ? SPFX_UI_GLUE : 0});
}

static void words_to(look *l, const char *from, const char *to) {
  while (from < to) {
    while (from < to && *from == ' ') from++;
    const char *end = from;
    while (end < to && *end != ' ') end++;
    if (end > from) look_prose_word(l, from, (size_t)(end - from), ispunct((unsigned char)*from) != 0);
    from = end;
  }
}

void look_prose(look *l, const char *text) {
  words_to(l, text, text + strlen(text));
}

void look_prose_begin(look *l, const char *id, const char *label) {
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
  look_prose(l, p->live ? "It was" : "You tried");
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
  look_prose_begin(l, p->p.key, p->p.label);
  words_to(l, says, hole);
  look_value(l, p, LOOK_IN_SENTENCE);
  if (*hole) look_prose(l, hole + 2);
  // A box to tick ends no sentence.
  if (p->p.info->kind != SPFX_KIND_BOOL || (*hole && hole[2])) look_prose_word(l, ".", 1, true);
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

void look_prose_prop(look *l, const look_prop *p) {
  const char *says = says_of(l, p);
  if (says) {
    sentence(l, p, says);
    return;
  }
  look_prose_begin(l, p->p.key, p->p.label);
  spfx_ui_label(
      l->ui, p->p.label,
      &(spfx_ui_box){
          .id = "label", .width = LOOK_TOKEN(LABEL_W), .style = SPFX_UI_STYLE_MUTED, .tip = p->p.doc});
  look_value(l, p, LOOK_IN_SENTENCE);
  tried(l, p);
  spfx_ui_end(l->ui);
}
