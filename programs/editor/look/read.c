// Reads the session once per build, sorted the way it is shown: the position, then what the person's scripts
// offer, then the rest, with what was set by hand before what never was.
#include "look/parts.h"

#include <stdarg.h>
#include <stdio.h>

// ---- Memory and text ----

void *look_grow(void *old, size_t count, size_t size) {
  void *out = size && count > SIZE_MAX / size ? NULL : realloc(old, count * size);
  if (out || !count) return out;
  fprintf(stderr, "The editor needs more memory than there is. Close other programs and start it again.\n");
  abort();
}

void *look_keep(look *l, size_t size) {
  size = (size + 15) & ~(size_t)15;
  if (!l->text || l->text->size - l->text->used < size) {
    size_t room = size > 65536 ? size : 65536;
    look_block *block = look_grow(NULL, 1, sizeof(*block) + room);
    *block = (look_block){.next = l->text, .size = room};
    l->text = block;
  }
  void *out = l->text->bytes + l->text->used;
  l->text->used += size;
  return memset(out, 0, size);
}

const char *look_text(look *l, const char *format, ...) {
  va_list args, again;
  va_start(args, format);
  va_copy(again, args);
  int length = vsnprintf(NULL, 0, format, args);
  va_end(args);
  size_t need = (size_t)(length > 0 ? length : 0) + 1;
  char *out = look_keep(l, need);
  vsnprintf(out, need, format, again);
  va_end(again);
  return out;
}

void look_text_reset(look *l) { // Keeps the newest block, which is large enough for most frames.
  while (l->text && l->text->next) {
    look_block *next = l->text->next;
    l->text->next = next->next;
    free(next);
  }
  if (l->text) l->text->used = 0;
}

void look_text_free(look *l) {
  look_text_reset(l);
  free(l->text);
  l->text = NULL;
}

uint64_t look_hash(const char *text) {
  uint64_t h = 0xcbf29ce484222325u;
  for (; *text; text++) h = (h ^ (unsigned char)*text) * 0x100000001b3u;
  return h;
}

// ---- Words ----

const char *look_kind_word(const look *l, ses_kind kind) {
  (void)l;
  static const char *const words[] = {
      [SES_KIND_EMPTY] = "Empty thing", [SES_KIND_SPRITE] = "Sprite", [SES_KIND_MESH] = "Model",
      [SES_KIND_LIGHT] = "Light",       [SES_KIND_CAMERA] = "Camera", [SES_KIND_ENVIRONMENT] = "Surroundings",
      [SES_KIND_GROUP] = "Group"};
  return words[kind];
}

spfx_ui_icon look_kind_icon(ses_kind kind) {
  static const spfx_ui_icon icons[] = {
      [SES_KIND_EMPTY] = SPFX_UI_ICON_EMPTY,   [SES_KIND_SPRITE] = SPFX_UI_ICON_IMAGE,
      [SES_KIND_MESH] = SPFX_UI_ICON_MESH,     [SES_KIND_LIGHT] = SPFX_UI_ICON_LIGHT,
      [SES_KIND_CAMERA] = SPFX_UI_ICON_CAMERA, [SES_KIND_ENVIRONMENT] = SPFX_UI_ICON_ENVIRONMENT,
      [SES_KIND_GROUP] = SPFX_UI_ICON_GROUP};
  return icons[kind];
}

uint8_t look_title_icon(const look *l) {
  return (uint8_t)(!l->chosen_count       ? SPFX_UI_ICON_SCENE
                   : l->chosen_count == 1 ? look_kind_icon(l->chosen_row.kind)
                                          : SPFX_UI_ICON_GROUP);
}

// As the controls show it: three decimals at most, and none that say nothing.
static const char *short_number(look *l, double number) {
  char text[352];
  int length = snprintf(text, sizeof(text), "%.3f", number);
  while (length > 0 && text[length - 1] == '0') length--;
  if (length > 0 && text[length - 1] == '.') length--;
  text[length] = 0;
  return look_text(l, "%s", strcmp(text, "-0") ? text : "0");
}

ses_choice *look_choices(look *l, const spfx_property *p, size_t *count) {
  size_t room = ses_choices(l->ses, p, NULL, 0);
  ses_choice *out = look_keep(l, (room + 1) * sizeof(*out));
  size_t got = ses_choices(l->ses, p, out, room);
  *count = got < room ? got : room;
  return out;
}

// Text knows files only by their ID.
static const char *file_names(look *l, const spfx_property *p, const char *text) {
  uint32_t slots = p->info->count > 1 ? p->info->count : 1;
  spfx_id *ids = look_keep(l, slots * sizeof(*ids));
  if (!spfx_property_parse(p, text, ids)) return "a file that is gone";
  size_t count;
  const ses_choice *files = look_choices(l, p, &count);
  const char *out = "";
  for (uint32_t i = 0; i < slots; i++) {
    if (!ids[i].value) continue;
    const char *name = "a file that is gone";
    for (size_t k = 0; k < count; k++)
      if (files[k].id.value == ids[i].value)
        name = files[k].missing ? look_text(l, "Missing: %s", files[k].name) : files[k].name;
    out = look_text(l, "%s%s%s", out, out[0] ? ", " : "", name);
  }
  return out[0] ? out : "nothing";
}

const char *look_readable(look *l, const spfx_property *p, const char *text) {
  if (!text) return "";
  if (p->info->kind == SPFX_KIND_ASSET) return file_names(l, p, text);
  if (p->info->kind == SPFX_KIND_BOOL) return strcmp(text, "true") ? "off" : "on";
  size_t length = strlen(text);
  if (length >= 2 && (text[0] == '"' || text[0] == '[')) text++, length -= 2;
  for (uint32_t i = 0; p->info->kind == SPFX_KIND_ENUM && i < p->info->value_count; i++) {
    const char *name = p->info->values[i].name;
    if (strlen(name) == length && !strncmp(name, text, length)) return p->choices[i];
  }
  if (p->info->kind == SPFX_KIND_STRING || p->info->kind == SPFX_KIND_COLOR)
    return look_text(l, "%.*s", (int)length, text);
  const char *out = "", *end = text + length;
  while (text < end) { // One number, or several with commas between them.
    char *after;
    double number = strtod(text, &after);
    if (after == text) return look_text(l, "%.*s", (int)(end - text), text);
    out = look_text(l, "%s%s%s", out, out[0] ? ", " : "", short_number(l, number));
    for (text = after; text < end && (*text == ',' || *text == ' ' || *text == ']');) text++;
  }
  return p->unit ? look_text(l, "%s %s", out, p->unit) : out;
}

static const char *thing_names(look *l, const spfx_property *p, const void *value) {
  const char *out = "";
  for (uint32_t i = 0; i < (p->info->count > 1 ? p->info->count : 1); i++) {
    ses_item item = {0};
    memcpy(&item.entity, (const spfx_entity *)value + i, sizeof(item.entity));
    if (!item.entity.id) continue;
    ses_row row;
    const char *name = ses_row_of(l->ses, item, &row) ? look_text(l, "%s", row.name) : "a thing that is gone";
    out = look_text(l, "%s%s%s", out, out[0] ? ", " : "", name);
  }
  return out[0] ? out : "nothing";
}

const char *look_formatted(look *l, const spfx_property *p, const void *value) {
  if (!value) return "";
  if (p->info->kind == SPFX_KIND_ENTITY) return thing_names(l, p, value);
  size_t length = spfx_property_format(p, value, NULL, 0);
  char *text = look_keep(l, length + 1);
  spfx_property_format(p, value, text, length + 1);
  return look_readable(l, p, text);
}

const char *look_formatted_saved(look *l, const spfx_property *p, const void *saved) {
  if (p->info->kind != SPFX_KIND_ENTITY) return look_formatted(l, p, saved);
  const char *out = "";
  for (uint32_t i = 0; i < (p->info->count > 1 ? p->info->count : 1); i++) {
    const char *name = ses_property_saved_name(l->ses, p, i);
    if (name) out = look_text(l, "%s%s%s", out, out[0] ? ", " : "", name);
  }
  return out[0] ? out : "nothing";
}

// ---- What stays visible ----

static bool was_seen(const look *l, uint64_t id) {
  for (size_t i = 0; i < l->seen_count; i++)
    if (l->seen[i] == id) return true;
  return false;
}

static void see(look *l, uint64_t id) {
  if (was_seen(l, id)) return;
  if (l->seen_count == l->seen_room) {
    l->seen_room = l->seen_room ? l->seen_room * 2 : 64;
    l->seen = look_grow(l->seen, l->seen_room, sizeof(*l->seen));
  }
  l->seen[l->seen_count++] = id;
}

static bool is_open(const look *l, spfx_type type) {
  for (size_t i = 0; i < l->opened_count; i++)
    if (l->opened[i] == type) return true;
  return false;
}

void look_open_section(look *l, spfx_type type, bool open) {
  for (size_t i = 0; i < l->opened_count; i++) {
    if (l->opened[i] != type) continue;
    if (!open) l->opened[i] = l->opened[--l->opened_count];
    return;
  }
  if (!open) return;
  if (l->opened_count == LOOK_COUNT(l->opened)) // The one opened first is the one to forget.
    memmove(l->opened, l->opened + 1, --l->opened_count * sizeof(l->opened[0]));
  l->opened[l->opened_count++] = type;
}

bool look_shown(const look *l, const look_section *s, const look_prop *p) {
  return s->open || was_seen(l, p->id);
}

// ---- Properties ----

bool look_nowhere(const look *l) {
  ses_item first;
  size_t count = ses_selection(l->ses, &first, 1);
  if (!count || !ses_nowhere(l->ses, first)) return false;
  ses_item *items = look_grow(NULL, count, sizeof(*items));
  ses_selection(l->ses, items, count);
  bool all = true;
  for (size_t i = 1; all && i < count; i++) all = ses_nowhere(l->ses, items[i]);
  free(items);
  return all;
}

static bool is_script(const spfx_property *p) {
  return !strncmp(p->key, "script.", 7);
}

static bool is_position(const spfx_property *p) {
  return !strcmp(p->key, "transform.position");
}

static bool is_transform(const spfx_property *p) {
  return !strncmp(p->key, "transform.", 10);
}

// The transform, then scripts, then everything else, each in its own order. Where a place means nothing, the
// transform comes last.
static int rank(const spfx_property *p, bool nowhere) {
  if (is_transform(p)) return nowhere ? 3 : 0;
  return is_script(p) ? 1 : 2;
}

static look_section *section_for(look *l, const spfx_property *p, size_t at) {
  if (l->section_count) {
    look_section *last = &l->sections[l->section_count - 1];
    if (last->type == p->type) return last;
  }
  if (l->section_count == l->section_room) {
    l->section_room = l->section_room ? l->section_room * 2 : 16;
    l->sections = look_grow(l->sections, l->section_room, sizeof(*l->sections));
  }
  look_section *s = &l->sections[l->section_count++];
  *s = (look_section){.name = p->component,
                      .type = p->type,
                      .script = is_script(p),
                      .first = at,
                      .open = is_open(l, p->type)};
  return s;
}

static void fill(look *l, look_prop *out, const spfx_property *p) {
  *out = (look_prop){.p = *p, .id = look_hash(p->key)};
  out->value = ses_property_get(l->ses, p, &out->mixed);
  out->mixed_parts = out->mixed ? ses_property_differing(l->ses, p) : 0;
  // The session tells of the one whose value shows. Where several differ, one of them was set all the same.
  out->set = ses_property_is_set(l->ses, p) || (out->mixed && l->play == SES_EDITING);
  size_t *at = look_keep(l, (l->tried_count + 1) * sizeof(*at));
  size_t count = ses_property_tuned(l->ses, p, at, l->tried_count);
  for (size_t i = 0; i < count; i++) {
    look_tried *c = &l->tried[at[i]];
    c->row = out->id;
    if (!i || !c->cannot_keep) out->cannot_keep = c->cannot_keep;
  }
  out->tuned = count > 0;
  if (!out->tuned) return;
  out->change = at[0];
  out->live = l->play != SES_EDITING;
  const look_tried *c = &l->tried[at[0]];
  ses_tuned_state state = ses_property_tuned_state(l->ses, p);
  out->differ = state.differ;
  out->other = state.differ ? LOOK_DIFFERENT : out->live ? c->before : c->now;
  out->restores = state.saved_is_another;
  if (!out->restores || l->chosen_count != 1) return;
  // A difference that nobody can see is none.
  out->restores = strcmp(look_formatted_saved(l, p, ses_property_saved(l->ses, p, NULL)), c->before) != 0;
}

static void read_properties(look *l) {
  l->prop_count = l->section_count = 0;
  size_t count = ses_properties(l->ses, NULL, 0);
  if (!count) return;
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  size_t got = ses_properties(l->ses, all, count);
  if (got < count) count = got;
  if (count > l->prop_room) {
    l->prop_room = count;
    l->props = look_grow(l->props, count, sizeof(*l->props));
  }
  uint64_t shown_for = l->chosen.id.value ? l->chosen.id.value : l->chosen.entity.id;
  if (l->seen_for != shown_for) l->seen_count = 0;
  l->seen_for = shown_for;
  bool nowhere = look_nowhere(l);
  for (int group = 0; group < 4; group++)
    for (size_t i = 0; i < count; i++) {
      if (rank(&all[i], nowhere) != group) continue;
      look_prop *p = &l->props[l->prop_count];
      fill(l, p, &all[i]);
      look_section *s = section_for(l, &all[i], l->prop_count);
      l->prop_count++;
      s->count++;
      // A script's own fields are what its author wants to be changed, so all of them show.
      bool own = s->script && strcmp(p->p.info->name, "disabled") != 0;
      bool told = p->set || is_position(&p->p) || (nowhere && !strncmp(p->p.key, "environment.", 12));
      if (own || p->tuned || (told && !(nowhere && is_transform(&p->p)))) see(l, p->id);
      if (!was_seen(l, p->id)) s->folded++;
    }
  free(all);
}

// ---- All of it ----

static void read_problems(look *l) {
  // The problem that "Next problem" went to may be solved, and others with it. It goes on where the first of
  // those that came after it stands now.
  size_t after = l->problem_open && l->problem_at < l->problem_count ? l->problem_count - l->problem_at : 0;
  uint64_t *keys = look_keep(l, (after + 1) * sizeof(*keys));
  for (size_t i = 0; i < after; i++) keys[i] = l->problems[l->problem_at + i].key;
  size_t room = l->problem_count, count = ses_problems(l->ses, l->problems, room);
  if (count > room) {
    l->problems = look_grow(l->problems, count, sizeof(*l->problems));
    ses_problems(l->ses, l->problems, count);
  }
  l->problem_count = count;
  l->trouble_count = l->printed_count = 0;
  for (size_t i = 0; i < count; i++) {
    l->trouble_count += l->problems[i].severity != SPFX_NOTE;
    l->printed_count += l->problems[i].printed;
  }
  if (!l->problem_open) return;
  l->problem_at = count;
  for (size_t k = 0; k < after && l->problem_at == count; k++)
    for (size_t i = 0; i < count && l->problem_at == count; i++)
      if (l->problems[i].key == keys[k]) l->problem_at = i;
}

static void read_tried(look *l) {
  const spfx_inspector *inspector = ses_inspector(l->ses);
  size_t count = spfx_tune_list(inspector, NULL, 0);
  l->tried_count = 0;
  if (!count) return;
  spfx_tuned *list = look_grow(NULL, count, sizeof(*list));
  size_t got = spfx_tune_list(inspector, list, count);
  if (got < count) count = got;
  l->tried = look_keep(l, count * sizeof(*l->tried));
  l->tried_count = count;
  for (size_t i = 0; i < count; i++)
    l->tried[i] =
        (look_tried){.label = look_text(l, "%s", list[i].property.label),
                     .thing = look_text(l, "%s", list[i].entity_name ? list[i].entity_name : ""),
                     .before = look_readable(l, &list[i].property, list[i].before),
                     .now = look_readable(l, &list[i].property, list[i].now),
                     .cannot_keep = list[i].cannot_keep ? look_text(l, "%s", list[i].cannot_keep) : NULL};
  free(list);
}

uint64_t look_chosen_now(const look *l, ses_item *last) {
  const size_t count = ses_selection(l->ses, NULL, 0);
  if (!count) return 0;
  uint64_t key = 0;
  ses_item *items = look_grow(NULL, count, sizeof(*items));
  ses_selection(l->ses, items, count);
  for (size_t i = 0; i < count; i++) key = (key ^ look_node_id(items[i])) * 0x100000001b3;
  if (last) *last = items[count - 1];
  free(items);
  return key | 1;
}

void look_note_choice(look *l) {
  const uint32_t times = ses_selected_times(l->ses);
  if (times == l->chosen_times) return;
  l->chosen_times = times;
  l->choice++;
  l->since = true;
  l->chosen_by_hand = look_chosen_now(l, NULL);
  if (!l->chosen_by_hand) l->card_for = 0;
  // While editing, a click on what is chosen already moves nothing under the hand.
  if (l->sheet_for != l->chosen_by_hand || l->play != SES_EDITING) l->sheet_for = 0;
}

void look_read(look *l) {
  l->play = ses_play_state(l->ses);
  read_problems(l);
  read_tried(l);
  l->chosen_count = ses_selection(l->ses, NULL, 0);
  l->chosen = (ses_item){0};
  l->chosen_row = (ses_row){.name = ""};
  l->chosen_key = look_chosen_now(l, &l->chosen);
  if (l->chosen_count) ses_row_of(l->ses, l->chosen, &l->chosen_row);
  look_note_choice(l);
  if (l->play == SES_EDITING) l->chosen_by_hand = l->chosen_key;
  look_follow_the_rest(l);
  const char *kind = look_kind_word(l, l->chosen_row.kind);
  l->title = !l->chosen_count                              ? ses_scene_name(l->ses)
             : l->chosen_count > 1                         ? look_text(l, "%zu things", l->chosen_count)
             : l->chosen_row.name && l->chosen_row.name[0] ? l->chosen_row.name
                                                           : kind;
  read_properties(l);
  look_part_find(l);
  look_outline_read(l);
}
