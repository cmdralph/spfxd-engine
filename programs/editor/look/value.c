// The control for one value: numbers, vectors, switches, choices, files, text. Dragging and typing reach the
// session at once and become one step when they end.
#include "look/parts.h"

#include <stdint.h>

// A text in a sentence is as wide as what it says, between these.
#define WORDS_LEAST 40.0f  // Or an empty one couldn't be clicked.
#define WORDS_MOST  280.0f // The widest a value gets on a page (rows.c).
#define IN_WORD     6.0f   // Beside the text in the field of a sentence (theme.c).

// ---- Telling the session ----

void look_tell(look *l, const look_prop *p, uint32_t phases, const void *value, unsigned parts) {
  if (phases & SPFX_UI_EDIT_BEGAN) {
    l->held = p->id;
    l->held_with = look_chosen_key(l);
    l->holding = false;
  }
  if (phases & SPFX_UI_EDIT_CHANGED) {
    ses_property_set_parts(l->ses, &p->p, value, parts, SES_EDIT_LIVE);
    l->holding = true;
  }
  if (!(phases & (SPFX_UI_EDIT_COMMITTED | SPFX_UI_EDIT_CANCELLED))) return;
  // An edit that changed nothing leaves nothing behind, not even a value that now counts as set.
  if (l->holding)
    ses_property_set_parts(l->ses, &p->p, value, parts,
                           phases & SPFX_UI_EDIT_CANCELLED ? SES_EDIT_CANCEL : SES_EDIT_DONE);
  look_value_take(l);
}

void look_untell(look *l, const look_prop *p) {
  if (l->holding) ses_property_set(l->ses, &p->p, p->value, SES_EDIT_CANCEL);
  l->holding = false;
}

void look_value_take(look *l) {
  l->holding = false;
  l->held = 0;
}

// ---- Numbers ----

static int parts_of(const spfx_field_info *info) {
  switch (info->kind) {
  case SPFX_KIND_VEC2: return 2;
  case SPFX_KIND_VEC3: return 3;
  case SPFX_KIND_RECT: return 4;
  default: return 1;
  }
}

static double number_at(const spfx_field_info *info, const unsigned char *value, int part) {
  union {
    int32_t i;
    uint32_t u;
    float f;
    double d;
  } v = {0};
  switch (info->kind) {
  case SPFX_KIND_I32: memcpy(&v.i, value, sizeof(v.i)); return v.i;
  case SPFX_KIND_U32: memcpy(&v.u, value, sizeof(v.u)); return v.u;
  case SPFX_KIND_F64: memcpy(&v.d, value, sizeof(v.d)); return v.d;
  default: memcpy(&v.f, value + (size_t)part * sizeof(float), sizeof(v.f)); return (double)v.f;
  }
}

static double between(double v, double lo, double hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

static void put_number(const spfx_field_info *info, unsigned char *value, int part, double number) {
  switch (info->kind) {
  case SPFX_KIND_I32: {
    int32_t v = (int32_t)lround(between(number, INT32_MIN, INT32_MAX));
    memcpy(value, &v, sizeof(v));
    break;
  }
  case SPFX_KIND_U32: {
    uint32_t v = (uint32_t)llround(between(number, 0, UINT32_MAX));
    memcpy(value, &v, sizeof(v));
    break;
  }
  case SPFX_KIND_F64: memcpy(value, &number, sizeof(number)); break;
  default: {
    float v = (float)number;
    memcpy(value + (size_t)part * sizeof(float), &v, sizeof(v));
    break;
  }
  }
}

static uint16_t class_of(const look *l, const look_prop *p, look_shape shape) {
  if (shape == LOOK_IN_CELL) return l->classes[p->live ? LOOK_CELL_CHANGED : LOOK_CELL];
  if (shape == LOOK_IN_SENTENCE) return l->classes[p->live ? LOOK_WORD_CHANGED : LOOK_WORD];
  return SPFX_UI_STYLE_DEFAULT;
}

static spfx_ui_size width_of(look_shape shape) {
  if (shape != LOOK_IN_SENTENCE) return SPFX_UI_GROW;
  return (spfx_ui_size){.kind = SPFX_UI_SIZE_FIT, .min = 8}; // As wide as its digits.
}

static spfx_ui_size height_of(look_shape shape) {
  return shape == LOOK_IN_SENTENCE ? SPFX_UI_PT(LOOK_SAYS_H) : (spfx_ui_size){0};
}

// In a table a number is as wide as it is with its unit: the unit belongs to it, not to the column's edge.
static spfx_ui_size number_width(look_shape shape, int parts) {
  if (shape != LOOK_IN_CELL || parts > 1) return width_of(shape);
  return (spfx_ui_size){.kind = SPFX_UI_SIZE_FIT, .min = 40};
}

// In a flat view a sentence leaves out what has no meaning there: how deep a thing stands, how thick it is,
// and turning it out of the picture. As one bit for each part. What was changed there all the same is said,
// and so is what differs between several things.
static unsigned unsaid_of(const look *l, const look_prop *p, double x, double y, double z) {
  if (ses_view_get_mode(l->ses) != SES_VIEW_2D) return 0;
  if (!strcmp(p->p.key, "transform.position")) return z == 0 ? 4 : 0;
  if (!strcmp(p->p.key, "transform.scale")) return z == 1 ? 4 : 0;
  if (!strcmp(p->p.key, "transform.rotation")) return x == 0 && y == 0 ? 3 : 0;
  return 0;
}

static bool is_told(const look *l, const look_prop *p) {
  return l->told == p->id && l->told_with == look_chosen_key(l);
}

static unsigned unsaid(const look *l, const look_prop *p, const unsigned char *value) {
  if (p->p.info->kind != SPFX_KIND_VEC3) return 0;
  unsigned out = unsaid_of(l, p, number_at(p->p.info, value, 0), number_at(p->p.info, value, 1),
                           number_at(p->p.info, value, 2));
  if (out & p->mixed_parts) out = 0; // All of it or nothing: without letters, the place tells which is which.
  // On the way to 0.5 there is a 0, and the field that it is typed into must live on.
  return is_told(l, p) ? out & l->told_out : out;
}

// Remembers what a sentence leaves out while a person is in it.
static void tell_apart(look *l, const look_prop *p, unsigned out, bool inside) {
  if (inside) {
    l->told = p->id;
    l->told_with = look_chosen_key(l);
    l->told_out = out;
  } else if (l->told == p->id) {
    l->told = 0;
    spfx_ui_invalidate(l->ui, l->screen); // What stayed only for the person can go now.
  }
}

const char *look_as_said(look *l, const look_prop *p, const char *text) {
  if (p->p.info->kind != SPFX_KIND_VEC3 || !p->value) return text;
  double number[3];
  const char *part[3], *at = text;
  int length[3];
  for (int i = 0; i < 3; i++) {
    char *end;
    at += strspn(at, ", ");
    number[i] = strtod(at, &end);
    if (end == at) return text; // Words, as for values that differ.
    part[i] = at;
    length[i] = (int)(end - at);
    at = end;
  }
  // Only what neither of them says, or one would have more numbers than the other.
  unsigned out = unsaid(l, p, p->value) & unsaid_of(l, p, number[0], number[1], number[2]);
  if (!out) return text;
  const char *said = "";
  for (int i = 0; i < 3; i++)
    if (!(out >> i & 1)) said = look_text(l, "%s%s%.*s", said, said[0] ? ", " : "", length[i], part[i]);
  return look_text(l, "%s%s", said, at); // With its unit.
}

static void comma(look *l) {
  look_prose_clear(l);
  spfx_ui_label(l->ui, ",",
                &(spfx_ui_box){.id = "comma", .role = SPFX_UI_ROLE_HIDDEN, .flags = SPFX_UI_GLUE});
}

static void numbers(look *l, const look_prop *p, look_shape shape) {
  const spfx_field_info *info = p->p.info;
  static const char *const axes[] = {"X", "Y", "Z"}, *const sides[] = {"X", "Y", "W", "H"};
  unsigned char value[16] = {0};
  memcpy(value, p->value, info->size);
  int parts = parts_of(info);
  bool whole = info->kind == SPFX_KIND_I32 || info->kind == SPFX_KIND_U32;
  // Four letters don't fit in a table, two of four would only confuse, and nobody says them in a sentence.
  bool said = shape == LOOK_IN_SENTENCE, letters = !said && (parts < 4 || shape != LOOK_IN_CELL);
  bool any = false, inside = false;
  unsigned out = said ? unsaid(l, p, value) : 0;
  for (int part = 0; part < parts; part++) {
    if (out >> part & 1) continue;
    if (said && any) comma(l);
    any = true;
    const char *axis = parts == 1 ? NULL : info->kind == SPFX_KIND_RECT ? sides[part] : axes[part];
    double number = number_at(info, value, part);
    uint32_t phases = spfx_ui_number(
        l->ui, axis ? axis : p->p.label, &number,
        &(spfx_ui_number_desc){.box = {.label = axis ? look_text(l, "%s %s", p->p.label, axis) : p->p.label,
                                       .style = class_of(l, p, shape),
                                       .width = number_width(shape, parts),
                                       .height = height_of(shape),
                                       .flags = p->mixed_parts >> part & 1 ? SPFX_UI_MIXED : 0},
                               .min = p->p.min,
                               .max = p->p.max,
                               .step = p->p.step > 0 ? p->p.step
                                       : whole       ? 1
                                                     : 0,
                               .prefix = letters ? axis : NULL,
                               // Three units in a row say no more than none.
                               .unit = parts > 1 ? NULL : p->p.unit});
    spfx_ui_signal signal = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui));
    inside |= signal.focused || signal.held;
    if (!phases) continue;
    put_number(info, value, part, number);
    look_tell(l, p, phases, value, 1u << part);
  }
  if (said && parts == 3) tell_apart(l, p, out, inside);
}

// ---- Switches and choices ----

static void yes_or_no(look *l, const look_prop *p, look_shape shape) {
  bool on = *(const unsigned char *)p->value != 0;
  if (!spfx_ui_checkbox(l->ui, "", &on,
                        &(spfx_ui_box){.id = p->p.key,
                                       .label = p->p.label,
                                       .height = height_of(shape),
                                       // It has no words, but stands on the line as if it had.
                                       .text_size = shape == LOOK_IN_SENTENCE ? look_prose_size(l) : 0,
                                       .flags = p->mixed ? SPFX_UI_MIXED : 0}))
    return;
  unsigned char value = on;
  ses_property_set(l->ses, &p->p, &value, SES_EDIT_DONE);
}

static void choice(look *l, const look_prop *p, look_shape shape) {
  const spfx_field_info *info = p->p.info;
  uint32_t value = 0;
  size_t size = info->size < sizeof(value) ? info->size : sizeof(value);
  memcpy(&value, p->value, size); // Little-endian, as everything the engine runs on.
  int index = -1;
  for (uint32_t i = 0; i < info->value_count; i++)
    if (info->values[i].value == value) index = (int)i;
  if (!spfx_ui_combo(l->ui, p->p.label, &index, p->p.choices, (int)info->value_count,
                     &(spfx_ui_box){.style = class_of(l, p, shape),
                                    .width = width_of(shape),
                                    .height = height_of(shape),
                                    .flags = p->mixed ? SPFX_UI_MIXED : 0}) ||
      index < 0)
    return;
  value = info->values[index].value;
  ses_property_set(l->ses, &p->p, &value, SES_EDIT_DONE);
}

// ---- Files ----

bool look_file_gone(look *l, const look_prop *p) {
  if (!p->value || p->mixed || p->p.info->kind != SPFX_KIND_ASSET || p->p.info->count > 1) return false;
  spfx_id now;
  memcpy(&now, p->value, sizeof(now));
  size_t count;
  const ses_choice *files = look_choices(l, &p->p, &count);
  for (size_t i = 0; now.value && i < count; i++)
    if (files[i].id.value == now.value) return files[i].missing;
  return false;
}

static void file_of(look *l, const look_prop *p, look_shape shape) {
  spfx_id now;
  memcpy(&now, p->value, sizeof(now));
  size_t count;
  ses_choice *files = look_choices(l, &p->p, &count);
  const char **names = look_keep(l, (count + 1) * sizeof(*names));
  names[0] = "None";
  int index = now.value ? -1 : 0;
  bool gone = false;
  for (size_t i = 0; i < count; i++) {
    names[i + 1] = files[i].missing ? look_text(l, "Missing: %s", files[i].name) : files[i].name;
    if (files[i].id.value != now.value) continue;
    index = (int)i + 1;
    gone = files[i].missing && !p->mixed;
  }
  int chosen = index;
  spfx_ui_box box = {.style = class_of(l, p, shape),
                     .width = width_of(shape),
                     .height = height_of(shape),
                     .icon = gone ? SPFX_UI_ICON_PROBLEM : SPFX_UI_ICON_NONE,
                     .tip = gone ? "This file, or this part of it, is gone. Choose another one." : NULL,
                     .flags = p->mixed ? SPFX_UI_MIXED : 0};
  if (!spfx_ui_combo(l->ui, p->p.label, &chosen, names, (int)count + 1, &box) || chosen < 0) return;
  ses_property_set(l->ses, &p->p, chosen ? &files[chosen - 1].id : &(spfx_id){0}, SES_EDIT_DONE);
}

// ---- The rest ----

static void words(look *l, const look_prop *p, look_shape shape) {
  size_t size = p->p.info->size;
  char *text = look_keep(l, size);
  memcpy(text, p->value, size);
  text[size - 1] = 0;
  spfx_ui_size width = SPFX_UI_GROW;
  if (shape == LOOK_IN_SENTENCE)
    width = (spfx_ui_size){.kind = SPFX_UI_SIZE_FIT, .min = WORDS_LEAST, .max = WORDS_MOST};
  uint32_t phases = spfx_ui_field(l->ui, p->p.label, text, size,
                                  &(spfx_ui_field_desc){.box = {.style = class_of(l, p, shape),
                                                                .width = width,
                                                                .height = height_of(shape),
                                                                .flags = p->mixed ? SPFX_UI_MIXED : 0}});
  if (phases) look_tell(l, p, phases, text, SES_WHOLE);
}

void look_plain_value(look *l, const char *text, const spfx_ui_box *box) {
  spfx_ui_box b = box ? *box : (spfx_ui_box){.width = SPFX_UI_GROW};
  if (!b.style) b.style = SPFX_UI_STYLE_MUTED;
  if (b.pad_x.kind == SPFX_UI_SIZE_FIT) b.pad_x = LOOK_TOKEN(SPACE_S);
  spfx_ui_label(l->ui, text, &b);
}

// A value that can't be changed here. In a sentence it is one of the words, as far from them as they are from
// each other. Beside a label it begins where what stands in the fields above and below it does.
static void only_shown(look *l, const look_prop *p, const char *text, look_shape shape) {
  if (shape != LOOK_IN_SENTENCE) {
    look_plain_value(l, text, NULL);
    return;
  }
  spfx_ui_size beside = p->p.says ? SPFX_UI_PT(0) : SPFX_UI_PT(IN_WORD);
  look_plain_value(
      l, text, &(spfx_ui_box){.height = height_of(shape), .text_size = look_prose_size(l), .pad_x = beside});
}

void look_value(look *l, const look_prop *p, look_shape shape) {
  if (!p->value) return;
  if (p->p.info->count > 1) { // Lists can't be changed here yet, so they don't look as if they could.
    const char *text = look_formatted(l, &p->p, p->value);
    bool empty = !text[strspn(text, "\", ")] || !strcmp(text, "nothing"); // Only quotes: all are empty.
    only_shown(l, p, empty ? "None" : text, shape);
    return;
  }
  switch (p->p.info->kind) {
  case SPFX_KIND_BOOL: yes_or_no(l, p, shape); break;
  case SPFX_KIND_ENUM: choice(l, p, shape); break;
  case SPFX_KIND_COLOR: look_color(l, p, shape); break;
  case SPFX_KIND_ASSET: file_of(l, p, shape); break;
  case SPFX_KIND_STRING: words(l, p, shape); break;
  case SPFX_KIND_ENTITY: only_shown(l, p, look_formatted(l, &p->p, p->value), shape); break;
  case SPFX_KIND_NONE: break;
  default: numbers(l, p, shape); break;
  }
}
