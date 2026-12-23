// What the tuning panel shows. Its look is the design's (docs/design.md): components and tokens only.
#include "inspect/panel.h"

#include <spfx/ui_icons.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define PANEL_W    300.0f
#define PANEL_EDGE 16.0f // From the window's edges.
#define NOTE_NS    2000000000ull

static const char EMPTY[] = "Nothing here has a range to tune. Give a field a range in its schema, or in a "
                            "comment in its script.";

// What a click asked for, done once everything is built so that nothing changes underneath the rows.
typedef struct action {
  enum { NONE, KEEP, DISCARD } what;
  size_t index; // Or SPFX_TUNED_ALL.
} action;

typedef struct thing {
  spfx_entity entity;
  const char *name;
} thing;

// ---- What can be tuned ----

static bool is_number(spfx_kind kind) {
  return kind == SPFX_KIND_I32 || kind == SPFX_KIND_U32 || kind == SPFX_KIND_F32 || kind == SPFX_KIND_F64 ||
         kind == SPFX_KIND_VEC2 || kind == SPFX_KIND_VEC3 || kind == SPFX_KIND_RECT;
}

// Numbers with a range, and the switches and choices of the game's own components and scripts, which have the
// only two or few values there are. Lists have no control here.
static bool listed(const spfx_property *property) {
  if (property->info->count > 1) return false;
  if (is_number(property->info->kind)) return property->min != 0 || property->max != 0;
  if (property->info->kind != SPFX_KIND_BOOL && property->info->kind != SPFX_KIND_ENUM) return false;
  bool engine = property->type < 128;
  // Every script has this one; it isn't something its author made.
  bool switched_off = strncmp(property->key, "script.", 7) == 0 && !strcmp(property->info->name, "disabled");
  return !engine && !switched_off;
}

// Whether an entity has anything to show. Asked of each component type once.
typedef BAS_ARRAY(spfx_type) type_list;
typedef struct known_types {
  spfx_allocator allocator;
  type_list seen, tunable;
} known_types;

static bool has_type(const type_list *list, spfx_type type) {
  for (int i = 0; i < list->count; i++) {
    if (list->items[i] == type) return true;
  }
  return false;
}

static bool tunable(ins_panel *panel, known_types *known, spfx_entity entity) {
  spfx_type types[64];
  size_t count = spfx_components(panel->world, entity, types, BAS_COUNT(types));
  count = BAS_MIN(count, BAS_COUNT(types));
  bool fresh = false;
  for (size_t i = 0; i < count; i++) fresh = fresh || !has_type(&known->seen, types[i]);
  if (fresh) {
    size_t total = spfx_inspect(panel->inspector, panel->world, entity, NULL, 0);
    spfx_property *properties = BAS_NEW_ARRAY(known->allocator, spfx_property, total);
    spfx_inspect(panel->inspector, panel->world, entity, properties, total);
    for (size_t i = 0; i < total; i++) {
      if (listed(&properties[i]) && !has_type(&known->tunable, properties[i].type))
        BAS_PUSH(known->allocator, &known->tunable, properties[i].type);
    }
    for (size_t i = 0; i < count; i++) {
      if (!has_type(&known->seen, types[i])) BAS_PUSH(known->allocator, &known->seen, types[i]);
    }
    BAS_FREE_ARRAY(known->allocator, properties, total);
  }
  for (size_t i = 0; i < count; i++) {
    if (has_type(&known->tunable, types[i])) return true;
  }
  return false;
}

typedef BAS_ARRAY(thing) thing_list;

static uint64_t name_key(const char *name) {
  return bas_hash_str(bas_str(name)) | 1; // The map takes no zero.
}

// The name as it is, or with the first number from 2 up that nothing listed before is called. `taken` holds
// every name handed out, each with the number to try next for another of that name, so that a level with
// thousands of coins doesn't compare each with all before it.
static const char *own_name(bas_map *taken, bas_arena *arena, const char *name, size_t *tried) {
  uint64_t key = name_key(name), next = 0;
  ++*tried;
  if (!bas_map_get(taken, key, &next)) {
    bas_map_set(taken, key, 2);
    return bas_arena_strdup(arena, bas_str(name));
  }
  for (;;) {
    const char *label = bas_arena_printf(arena, "%s %llu", name, (unsigned long long)next++);
    ++*tried;
    if (bas_map_get(taken, name_key(label), NULL)) continue;
    bas_map_set(taken, key, next);
    bas_map_set(taken, name_key(label), 2);
    return label;
  }
}

// Every entity with something to tune, in tree order, each by a name of its own: "Coin", "Coin 2".
static void find_things(ins_panel *panel, bas_arena *arena, thing_list *things) {
  spfx_allocator allocator = panel->inspector->allocator;
  known_types known = {.allocator = allocator};
  bas_map taken;
  bas_map_init(&taken, allocator);
  panel->tried = 0;
  spfx_entity entity = spfx_first_child(panel->world, (spfx_entity){0});
  while (entity.id) {
    if (tunable(panel, &known, entity)) {
      const char *name = spfx_entity_name(panel->world, entity);
      if (!name[0]) name = "Unnamed";
      BAS_PUSH(allocator, things, (thing){entity, own_name(&taken, arena, name, &panel->tried)});
    }
    spfx_entity next = spfx_first_child(panel->world, entity);
    while (!next.id && entity.id) {
      next = spfx_next_sibling(panel->world, entity);
      entity = spfx_parent(panel->world, entity);
    }
    entity = next;
  }
  bas_map_free(&taken);
  BAS_ARRAY_FREE(allocator, &known.seen);
  BAS_ARRAY_FREE(allocator, &known.tunable);
}

static bool has_script(const ins_panel *panel, spfx_entity entity) {
  spfx_type types[64];
  size_t count = spfx_components(panel->world, entity, types, BAS_COUNT(types));
  const spfx_registry *registry = spfx_world_registry(panel->world);
  for (size_t i = 0; i < BAS_MIN(count, BAS_COUNT(types)); i++) {
    const spfx_type_info *type = spfx_registry_type(registry, types[i]);
    if (type && ins_script_of(type->name).value) return true;
  }
  return false;
}

// The one chosen last, also after a restart has made it anew. Before that, one with a script, because that is
// what the person tuning made.
static int chosen_thing(ins_panel *panel, const thing_list *things) {
  for (int i = 0; i < things->count; i++) {
    if (things->items[i].entity.id == panel->chosen.id) return i;
  }
  for (int i = 0; panel->chosen_stable.value && i < things->count; i++) {
    if (spfx_stable_id(panel->world, things->items[i].entity).value == panel->chosen_stable.value) return i;
  }
  for (int i = 0; i < things->count; i++) {
    if (has_script(panel, things->items[i].entity)) return i;
  }
  return 0;
}

static void choose(ins_panel *panel, spfx_entity entity) {
  panel->chosen = entity;
  panel->chosen_stable = spfx_stable_id(panel->world, entity);
}

// ---- Values ----

static int parts_of(const spfx_field_info *info) {
  return info->kind == SPFX_KIND_VEC2   ? 2
         : info->kind == SPFX_KIND_VEC3 ? 3
         : info->kind == SPFX_KIND_RECT ? 4
                                        : 1;
}

static double number_at(const spfx_field_info *info, const void *value, int part) {
  const unsigned char *at = value;
  switch (info->kind) {
  case SPFX_KIND_I32: {
    int32_t v;
    memcpy(&v, at, sizeof(v));
    return v;
  }
  case SPFX_KIND_U32: {
    uint32_t v;
    memcpy(&v, at, sizeof(v));
    return v;
  }
  case SPFX_KIND_F64: {
    double v;
    memcpy(&v, at, sizeof(v));
    return v;
  }
  default: {
    float v;
    memcpy(&v, at + (size_t)part * sizeof(float), sizeof(v));
    return (double)v;
  }
  }
}

static void set_number(const spfx_field_info *info, void *value, int part, double number) {
  unsigned char *at = value;
  switch (info->kind) {
  case SPFX_KIND_I32: {
    int32_t v = (int32_t)llround(BAS_MAX(INT32_MIN, BAS_MIN(number, INT32_MAX)));
    memcpy(at, &v, sizeof(v));
    break;
  }
  case SPFX_KIND_U32: {
    uint32_t v = (uint32_t)llround(BAS_MAX(0, BAS_MIN(number, UINT32_MAX)));
    memcpy(at, &v, sizeof(v));
    break;
  }
  case SPFX_KIND_F64: memcpy(at, &number, sizeof(number)); break;
  default: {
    float v = (float)number;
    memcpy(at + (size_t)part * sizeof(float), &v, sizeof(v));
    break;
  }
  }
}

// A change's old value as a person reads it: no quotes or brackets, "off" for false, a choice by its label.
static const char *readable(bas_arena *arena, const spfx_property *property, const char *text) {
  if (property->info->kind == SPFX_KIND_BOOL) return strcmp(text, "true") ? "off" : "on";
  size_t length = strlen(text);
  if (length >= 2 && (text[0] == '"' || text[0] == '[')) text++, length -= 2;
  for (uint32_t i = 0; property->info->kind == SPFX_KIND_ENUM && i < property->info->value_count; i++) {
    const char *name = property->info->values[i].name;
    if (strlen(name) == length && !strncmp(name, text, length)) return property->choices[i];
  }
  char *out = bas_arena_alloc(arena, length + 1);
  size_t n = 0;
  for (size_t i = 0; i < length; i++) {
    // "2.0" reads as "2".
    if (text[i] == '.' && i + 1 < length && text[i + 1] == '0' && (i + 2 == length || text[i + 2] == ',')) {
      i++;
      continue;
    }
    out[n++] = text[i];
  }
  out[n] = 0;
  return out;
}

// ---- One row ----

static void control(ins_panel *panel, spfx_ui *ui, const spfx_property *property) {
  const spfx_field_info *info = property->info;
  const void *data = spfx_property_get(panel->world, panel->chosen, property);
  if (!data) return;
  unsigned char value[16] = {0}; // The largest of the kinds listed.
  memcpy(value, data, info->size);

  if (info->kind == SPFX_KIND_BOOL) {
    bool on = value[0] != 0;
    if (spfx_ui_checkbox(ui, "", &on, &(spfx_ui_box){.label = property->label, .tip = property->doc})) {
      value[0] = on;
      spfx_tune(panel->inspector, panel->world, panel->chosen, property, value);
    }
    return;
  }
  if (info->kind == SPFX_KIND_ENUM) {
    uint32_t current = 0;
    memcpy(&current, value, BAS_MIN(info->size, sizeof(current)));
    int index = -1;
    for (uint32_t i = 0; i < info->value_count; i++) {
      if (info->values[i].value == current) index = (int)i;
    }
    if (spfx_ui_combo(ui, property->label, &index, property->choices, (int)info->value_count,
                      &(spfx_ui_box){.width = SPFX_UI_GROW, .tip = property->doc}) &&
        index >= 0) {
      memcpy(value, &info->values[index].value, BAS_MIN(info->size, sizeof(uint32_t)));
      spfx_tune(panel->inspector, panel->world, panel->chosen, property, value);
    }
    return;
  }

  static const char *const axes[] = {"X", "Y", "Z"}, *const sides[] = {"X", "Y", "W", "H"};
  int parts = parts_of(info);
  bool whole = info->kind == SPFX_KIND_I32 || info->kind == SPFX_KIND_U32;
  for (int part = 0; part < parts; part++) {
    spfx_ui_number_desc desc = {
        .box = {.tip = property->doc, .width = SPFX_UI_GROW},
        .min = property->min,
        .max = property->max,
        .step = property->step > 0 ? property->step
                : whole            ? 1
                                   : 0,
        .unit = property->unit,
        .prefix = parts == 1                     ? NULL
                  : info->kind == SPFX_KIND_RECT ? sides[part]
                                                 : axes[part],
    };
    const char *name = parts == 1 ? property->label : desc.prefix;
    double number = number_at(info, value, part);
    uint32_t phases = spfx_ui_number(ui, name, &number, &desc);
    uint64_t row = bas_hash_str(bas_str(property->key));
    if (phases & SPFX_UI_EDIT_BEGAN) panel->editing = row;
    if (phases & (SPFX_UI_EDIT_CHANGED | SPFX_UI_EDIT_CANCELLED)) {
      set_number(info, value, part, number);
      spfx_tune(panel->inspector, panel->world, panel->chosen, property, value);
    }
    if ((phases & (SPFX_UI_EDIT_COMMITTED | SPFX_UI_EDIT_CANCELLED)) && panel->editing == row)
      panel->editing = 0;
  }
}

// Lines under a control start where the text inside it does.
static void begin_under(spfx_ui *ui, uint64_t key) {
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "under",
                                   .key = key,
                                   .layout = SPFX_UI_ROW,
                                   .align = SPFX_UI_CENTER,
                                   .gap = SPFX_UI_TOKEN(SPACE_S),
                                   .width = SPFX_UI_GROW});
  spfx_ui_leaf(ui, &(spfx_ui_box){.width = SPFX_UI_TOKEN(LABEL_W), .role = SPFX_UI_ROLE_HIDDEN});
}

// "was 2.5", Keep and Discard under the control of a changed value.
static void changed_line(spfx_ui *ui, bas_arena *arena, const spfx_tuned *change, const ins_change *record,
                         size_t index, action *wanted) {
  float small = spfx_ui_points(ui, SPFX_UI_N_TEXT_S);
  // Set from the right and over the whole row: beside two buttons the control alone would cut the old value.
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "under",
                                   .layout = SPFX_UI_ROW,
                                   .align = SPFX_UI_CENTER,
                                   .gap = SPFX_UI_TOKEN(SPACE_XS),
                                   .width = SPFX_UI_GROW});
  spfx_ui_leaf(ui, &(spfx_ui_box){.width = SPFX_UI_GROW, .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_label(
      ui, bas_arena_printf(arena, "was %s", readable(arena, &change->property, change->before)),
      &(spfx_ui_box){
          .id = "was", .style = SPFX_UI_STYLE_MUTED, .text_size = small, .pad_x = SPFX_UI_TOKEN(SPACE_S)});
  if (!change->cannot_keep &&
      spfx_ui_button(ui, "Keep", &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET, .text_size = small}))
    *wanted = (action){KEEP, index};
  if (spfx_ui_button(ui, "Discard", &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET, .text_size = small}))
    *wanted = (action){DISCARD, index};
  spfx_ui_end(ui);
  const char *notes[] = {change->cannot_keep,
                         record->replaced ? "The game changes this while it runs." : NULL};
  for (int i = 0; i < BAS_COUNT(notes); i++) {
    if (!notes[i]) continue;
    begin_under(ui, (uint64_t)i + 1);
    spfx_ui_label(ui, notes[i],
                  &(spfx_ui_box){.style = SPFX_UI_STYLE_MUTED,
                                 .text_size = small,
                                 .width = SPFX_UI_GROW,
                                 .pad_x = SPFX_UI_TOKEN(SPACE_S),
                                 .flags = SPFX_UI_WRAP});
    spfx_ui_end(ui);
  }
}

static void property_row(ins_panel *panel, spfx_ui *ui, bas_arena *arena, const spfx_property *property,
                         const spfx_tuned *changes, action *wanted) {
  int index = ins_change_find(panel->inspector, panel->world, panel->chosen, property);
  // A line that would appear under a drag waits for the hand to let go, so the row never moves.
  bool waiting = panel->editing == bas_hash_str(bas_str(property->key));
  bool changed = index >= 0;
  spfx_ui_begin(ui, &(spfx_ui_box){.id = property->key,
                                   .width = SPFX_UI_GROW,
                                   .label = property->label,
                                   .role = SPFX_UI_ROLE_GROUP});
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "value",
                                   .layout = SPFX_UI_ROW,
                                   .align = SPFX_UI_CENTER,
                                   .gap = SPFX_UI_TOKEN(SPACE_S),
                                   .width = SPFX_UI_GROW,
                                   .height = SPFX_UI_TOKEN(ROW_H),
                                   .tip = property->doc});
  spfx_ui_label(ui, property->label,
                &(spfx_ui_box){.id = "label",
                               .width = SPFX_UI_TOKEN(LABEL_W),
                               .style = changed ? SPFX_UI_STYLE_CHANGED : SPFX_UI_STYLE_MUTED,
                               .tip = property->doc});
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "control",
                                   .layout = SPFX_UI_ROW,
                                   .align = SPFX_UI_CENTER,
                                   .gap = SPFX_UI_TOKEN(SPACE_XS),
                                   .width = SPFX_UI_GROW});
  control(panel, ui, property);
  spfx_ui_end(ui);
  spfx_ui_end(ui);
  if (changed && !waiting)
    changed_line(ui, arena, &changes[index], panel->inspector->changes.items[index], (size_t)index, wanted);
  spfx_ui_end(ui);
}

// Scripts first, because they are what the person made, then the transform, then the rest.
static int rank(const spfx_property *property) {
  if (!strncmp(property->key, "script.", 7)) return 0;
  return property->type == 1 ? 1 : 2; // The transform is type 1.
}

static void rows(ins_panel *panel, spfx_ui *ui, bas_arena *arena, const spfx_tuned *changes, action *wanted) {
  spfx_allocator allocator = panel->inspector->allocator;
  size_t count = spfx_inspect(panel->inspector, panel->world, panel->chosen, NULL, 0);
  spfx_property *properties = BAS_NEW_ARRAY(allocator, spfx_property, count);
  spfx_inspect(panel->inspector, panel->world, panel->chosen, properties, count);
  const float above = spfx_ui_points(ui, SPFX_UI_N_SPACE_L) - spfx_ui_points(ui, SPFX_UI_N_SPACE_XS);
  for (int group = 0; group < 3; group++) {
    const char *component = NULL;
    for (size_t i = 0; i < count; i++) {
      const spfx_property *property = &properties[i];
      if (rank(property) != group || !listed(property)) continue;
      if (!component || strcmp(component, property->component) != 0) {
        component = property->component;
        spfx_ui_leaf(ui, &(spfx_ui_box){.key = property->type,
                                        .id = "above",
                                        .height = SPFX_UI_PT(above),
                                        .role = SPFX_UI_ROLE_HIDDEN});
        spfx_ui_label(ui, component,
                      &(spfx_ui_box){.key = property->type,
                                     .style = SPFX_UI_STYLE_HEADING,
                                     .role = SPFX_UI_ROLE_HEADING,
                                     .text_size = spfx_ui_points(ui, SPFX_UI_N_TEXT_M)});
      }
      property_row(panel, ui, arena, property, changes, wanted);
    }
  }
  BAS_FREE_ARRAY(allocator, properties, count);
}

// ---- Keeping ----

// The file the first change would be written to, for saying where it went.
static void scene_name(ins_panel *panel, size_t index, char *out, size_t size) {
  snprintf(out, size, "the project");
  if (index == SPFX_TUNED_ALL) index = 0;
  const ins_change *change = panel->inspector->changes.items[index];
  spfx_at object;
  spfx_asset_info info;
  if (!ins_document_object(panel->inspector, change->stable, &object) ||
      !spfx_project_asset(panel->inspector->project, object.doc, &info))
    return;
  const char *slash = strrchr(info.path, '/');
  snprintf(out, size, "%s", slash ? slash + 1 : info.path);
}

// Keeps and saves. If the file can't be written the step is taken back and the changes stay listed.
static void keep(ins_panel *panel, size_t index) {
  spfx_project *project = panel->inspector->project;
  char where[128] = "the project";
  if (project) scene_name(panel, index, where, sizeof(where));
  bool ok = ins_keep(panel->inspector, index, true);
  panel->note_failed = !ok;
  panel->note_until_ns = panel->now_ns + NOTE_NS;
  if (ok)
    snprintf(panel->note, sizeof(panel->note), "Kept in %s", where);
  else
    snprintf(panel->note, sizeof(panel->note),
             "Couldn't write %s. Check that the file can be written, then keep again.", where);
}

static bool has_note(const ins_panel *panel) {
  return panel->note[0] && (panel->note_failed || panel->now_ns < panel->note_until_ns);
}

// The most the footer takes, so that the rows leave it room: a box that fits its content would be squeezed
// along with them.
static float footer_height(const ins_panel *panel, const spfx_ui *ui, size_t count) {
  if (!count && !has_note(panel)) return 0;
  float height = spfx_ui_points(ui, SPFX_UI_N_BORDER_W) + 2 * spfx_ui_points(ui, SPFX_UI_N_SPACE_S);
  if (count) height += spfx_ui_points(ui, SPFX_UI_N_CONTROL_H);
  if (has_note(panel))
    height += spfx_ui_points(ui, SPFX_UI_N_SPACE_XS) +
              (panel->note_failed ? 3 : 1) * spfx_ui_points(ui, SPFX_UI_N_CONTROL_H);
  return height;
}

static void footer(ins_panel *panel, spfx_ui *ui, const spfx_tuned *changes, size_t count, action *wanted) {
  bool note = has_note(panel);
  if (!count && !note) return;
  spfx_ui_separator(ui);
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "footer",
                                   .width = SPFX_UI_GROW,
                                   .pad_x = SPFX_UI_TOKEN(SPACE_M),
                                   .pad_y = SPFX_UI_TOKEN(SPACE_S),
                                   .gap = SPFX_UI_TOKEN(SPACE_XS)});
  if (note)
    spfx_ui_label(ui, panel->note,
                  &(spfx_ui_box){.id = "note",
                                 .width = SPFX_UI_GROW,
                                 .flags = SPFX_UI_WRAP,
                                 .style = panel->note_failed ? SPFX_UI_STYLE_DANGER : SPFX_UI_STYLE_MUTED});
  if (count) {
    bool any = false;
    for (size_t i = 0; i < count; i++) any = any || !changes[i].cannot_keep;
    char number[32];
    snprintf(number, sizeof(number), count == 1 ? "%zu change" : "%zu changes", count);
    spfx_ui_begin(ui, &(spfx_ui_box){.id = "all",
                                     .layout = SPFX_UI_ROW,
                                     .align = SPFX_UI_CENTER,
                                     .gap = SPFX_UI_TOKEN(SPACE_XS),
                                     .width = SPFX_UI_GROW});
    spfx_ui_label(ui, number, &(spfx_ui_box){.id = "count", .width = SPFX_UI_GROW});
    if (spfx_ui_button(ui, count == 1 ? "Discard" : "Discard all",
                       &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET}))
      *wanted = (action){DISCARD, SPFX_TUNED_ALL};
    if (spfx_ui_button(ui, count == 1 ? "Keep" : "Keep all",
                       &(spfx_ui_box){.style = SPFX_UI_STYLE_PRIMARY, .flags = any ? 0 : SPFX_UI_DISABLED}))
      *wanted = (action){KEEP, SPFX_TUNED_ALL};
    spfx_ui_end(ui);
  }
  spfx_ui_end(ui);
}

// ---- The panel ----

static void header(ins_panel *panel, spfx_ui *ui) {
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "header",
                                   .layout = SPFX_UI_ROW,
                                   .align = SPFX_UI_CENTER,
                                   .width = SPFX_UI_GROW,
                                   .height = SPFX_UI_TOKEN(BAR_H)});
  // The icon's own padding puts its mark level with the right edge of the fields.
  spfx_ui_leaf(ui, &(spfx_ui_box){.id = "left", .width = SPFX_UI_TOKEN(SPACE_M)});
  spfx_ui_label(
      ui, "Tuning",
      &(spfx_ui_box){.style = SPFX_UI_STYLE_HEADING, .role = SPFX_UI_ROLE_HEADING, .width = SPFX_UI_GROW});
  if (spfx_ui_button(ui, "",
                     &(spfx_ui_box){.id = "close",
                                    .icon = SPFX_UI_ICON_CLOSE,
                                    .label = "Close",
                                    .tip = "Close (F1)",
                                    .style = SPFX_UI_STYLE_QUIET}))
    panel->open = false;
  spfx_ui_leaf(ui, &(spfx_ui_box){.id = "right", .width = SPFX_UI_TOKEN(SPACE_XS)});
  spfx_ui_end(ui);
}

static void body(ins_panel *panel, spfx_ui *ui, bas_arena *arena, const spfx_tuned *changes, size_t count,
                 float room, action *wanted) {
  spfx_allocator allocator = panel->inspector->allocator;
  thing_list things = {0};
  find_things(panel, arena, &things);
  if (!things.count) {
    spfx_ui_begin(ui, &(spfx_ui_box){.id = "empty",
                                     .width = SPFX_UI_GROW,
                                     .pad_x = SPFX_UI_TOKEN(SPACE_L),
                                     .pad_y = SPFX_UI_TOKEN(SPACE_L)});
    spfx_ui_label(ui, EMPTY,
                  &(spfx_ui_box){.style = SPFX_UI_STYLE_MUTED, .flags = SPFX_UI_WRAP, .width = SPFX_UI_GROW});
    spfx_ui_end(ui);
  } else {
    int index = chosen_thing(panel, &things);
    choose(panel, things.items[index].entity);
    spfx_ui_begin(ui, &(spfx_ui_box){.id = "thing",
                                     .width = SPFX_UI_GROW,
                                     .height = SPFX_UI_TOKEN(CONTROL_H),
                                     .pad_x = SPFX_UI_TOKEN(SPACE_M)});
    if (things.count == 1) {
      // Weight 600, as a heading, at the size of the rest.
      spfx_ui_label(
          ui, things.items[0].name,
          &(spfx_ui_box){.style = SPFX_UI_STYLE_HEADING, .text_size = spfx_ui_points(ui, SPFX_UI_N_TEXT_M)});
    } else {
      const char **names = BAS_NEW_ARRAY(allocator, const char *, things.count);
      for (int i = 0; i < things.count; i++) names[i] = things.items[i].name;
      if (spfx_ui_combo(ui, "Thing", &index, names, things.count, &(spfx_ui_box){.width = SPFX_UI_GROW}))
        choose(panel, things.items[index].entity);
      BAS_FREE_ARRAY(allocator, names, things.count);
    }
    spfx_ui_end(ui);
    // What the header, the name and the footer leave; more scrolls.
    float most = room - spfx_ui_points(ui, SPFX_UI_N_BAR_H) - spfx_ui_points(ui, SPFX_UI_N_CONTROL_H) -
                 footer_height(panel, ui, count);
    spfx_ui_begin(ui, &(spfx_ui_box){.id = "body",
                                     .key = panel->chosen.id,
                                     .width = SPFX_UI_GROW,
                                     .height = {.kind = SPFX_UI_SIZE_FIT, .max = BAS_MAX(1.0f, most)},
                                     .flags = SPFX_UI_SCROLL_Y,
                                     .pad_x = SPFX_UI_TOKEN(SPACE_M),
                                     .pad_y = SPFX_UI_TOKEN(SPACE_S),
                                     .gap = SPFX_UI_TOKEN(SPACE_XS)});
    rows(panel, ui, arena, changes, wanted);
    spfx_ui_end(ui);
  }
  BAS_ARRAY_FREE(allocator, &things);
}

void ins_panel_build(spfx_ui *ui, void *user) {
  ins_panel *panel = user;
  if (spfx_ui_shortcut(ui, 0, SPFX_UI_KEY_F1)) {
    panel->open = !panel->open;
    spfx_ui_invalidate(ui, (spfx_ui_surface){0});
  }
  if (!panel->world || !panel->inspector) return;
  if (!spfx_ui_is_editing(ui)) panel->editing = 0;

  // It fades in and out where it is, and stays while it fades.
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "spfx-tuning-layer",
                                   .width = SPFX_UI_GROW,
                                   .height = SPFX_UI_GROW,
                                   .layout = SPFX_UI_STACK,
                                   .flags = SPFX_UI_PASSTHROUGH});
  spfx_ui_id layer = spfx_ui_last_id(ui);
  float fade = spfx_ui_animate(ui, layer, 0, panel->open ? 0.0f : 1.0f, SPFX_UI_D_FADE);
  if (!panel->open && fade >= 1) {
    spfx_ui_end(ui);
    return;
  }

  bas_arena arena;
  bas_arena_init(&arena, panel->inspector->allocator, 4096);
  size_t count = spfx_tune_list(panel->inspector, NULL, 0);
  spfx_tuned *changes = BAS_ARENA_ARRAY(&arena, spfx_tuned, count);
  spfx_tune_list(panel->inspector, changes, count);
  action wanted = {NONE, 0};

  float width = BAS_MAX(0.0f, BAS_MIN(PANEL_W, panel->width - 2 * PANEL_EDGE));
  float room = BAS_MAX(1.0f, panel->height - 2 * PANEL_EDGE);
  spfx_ui_size height = {.kind = SPFX_UI_SIZE_FIT, .max = room};
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "tuning",
                                   .label = "Tuning",
                                   .role = SPFX_UI_ROLE_DIALOG,
                                   .style = SPFX_UI_STYLE_POPUP,
                                   .anchor = SPFX_UI_TOP_RIGHT,
                                   .offset = {-PANEL_EDGE, PANEL_EDGE},
                                   .width = SPFX_UI_PT(width),
                                   .height = height,
                                   .pad_x = SPFX_UI_PT(0),
                                   .pad_y = SPFX_UI_PT(0),
                                   .flags = SPFX_UI_CLICKABLE | SPFX_UI_CLIP,
                                   .cursor = SPFX_UI_CURSOR_ARROW,
                                   .fade = fade});
  header(panel, ui);
  body(panel, ui, &arena, changes, count, room, &wanted);
  footer(panel, ui, changes, count, &wanted);
  spfx_ui_end(ui);
  spfx_ui_end(ui);
  bas_arena_free(&arena);

  if (wanted.what == KEEP) keep(panel, wanted.index);
  if (wanted.what == DISCARD) spfx_tune_discard(panel->inspector, panel->world, wanted.index);
  if (wanted.what != NONE) spfx_ui_invalidate(ui, (spfx_ui_surface){0});
}
