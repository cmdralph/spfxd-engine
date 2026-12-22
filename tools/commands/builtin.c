// The commands that change documents. Each runs inside one step, so it either happens whole or not at all.
#include "commands/cmd.h"

#include <stdio.h>

// The objects an "object" argument stands for: the one named, or everything selected.
static int targets(spfx_call *call, spfx_at **out) {
  spfx_at named = spfx_call_object(call, "object");
  int count = call->selected ? (int)call->context->selection_count : 1;
  *out = BAS_ARENA_ARRAY(&call->arena, spfx_at, count);
  for (int i = 0; i < count; i++)
    (*out)[i] = call->selected ? (spfx_at){named.doc, call->context->selection[i]} : named;
  return count;
}

// What to call an object in a message: its name, or the file for the file's own settings.
static const char *label(spfx_call *call, spfx_at at) {
  if (!at.object.value) return bas_arena_strdup(&call->arena, bas_str(spfx_store_path(call->store, at.doc)));
  char name[256];
  if (spfx_doc_get_string(call->store, at, "name", name, sizeof(name)) && *name)
    return bas_arena_strdup(&call->arena, bas_str(name));
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(at.object, id);
  return bas_arena_printf(&call->arena, "#%s", id);
}

static void say(spfx_call *call, const char *format, ...) SPFX_PRINTF(2, 3);
static void say(spfx_call *call, const char *format, ...) {
  va_list args;
  va_start(args, format);
  spfx_call_print(call, bas_arena_vprintf(&call->arena, format, args));
  va_end(args);
}

static bool fail(spfx_call *call, const char *hint, const char *format, ...) SPFX_PRINTF(3, 4);
static bool fail(spfx_call *call, const char *hint, const char *format, ...) {
  va_list args;
  va_start(args, format);
  const char *message = bas_arena_vprintf(&call->arena, format, args);
  va_end(args);
  return spfx_call_fail(call, message, hint);
}

// Only entities: a sheet row or a setting is changed with set.
static bool check_entity(spfx_call *call, spfx_at at) {
  const char *kind = at.object.value ? spfx_doc_kind(call->store, at) : NULL;
  if (kind && strcmp(kind, "entity") == 0) return true;
  return fail(call, "Name an entity, such as Player or Lights/Torch.", "%s is not an entity.",
              label(call, at));
}

// ---- What the engine knows ----

static bool known_key(const spfx_call *call, spfx_at at, const char *key) {
  spfx_doc_field_rule rule;
  return doc_rule(call->store->context.schema, spfx_store_type(call->store, at.doc), "entity", key, &rule);
}

// Whether an entity may be given this component. Script slots are named by whoever writes them.
static bool check_component(spfx_call *call, spfx_at at, const char *component) {
  if (!call->store->context.schema || known_key(call, at, component) ||
      spfx_doc_has_component(call->store, at, component))
    return true;
  return fail(call, "Such as light, camera, sprite, mesh or script.<name>.",
              "There is no component called \"%s\".", component);
}

// Refuses a new field of an entity, or a new setting of the project or of an input action, that nothing would
// read, which is nearly always a typing mistake. What a file already holds can be changed whatever it is
// called, and so can a script's own values and overrides.
static bool check_key(spfx_call *call, spfx_at at, const char *key) {
  const char *kind = at.object.value ? spfx_doc_kind(call->store, at) : NULL;
  if (!call->store->context.schema) return true;
  bool action = kind && strcmp(kind, "action") == 0;
  if ((!at.object.value || action) && strcmp(spfx_store_type(call->store, at.doc), "project") == 0) {
    spfx_doc_field_rule rule;
    if (spfx_doc_get(call->store, at, key) ||
        doc_rule(call->store->context.schema, "project", action ? "action" : "", key, &rule))
      return true;
    return fail(call, "Check how it is spelled.", "%s has no setting called \"%s\".",
                action ? "An input action" : "The project", key);
  }
  if (!kind || strcmp(kind, "entity") != 0) return true;
  if (spfx_doc_get(call->store, at, key) || known_key(call, at, key)) return true;
  if (strncmp(key, "inside.", 7) == 0 || strncmp(key, "script.", 7) == 0) return true;
  const char *dot = strrchr(key, '.');
  if (!dot) return fail(call, "Check how it is spelled.", "Entities have no field called \"%s\".", key);
  const char *component = bas_arena_strdup(&call->arena, (spfx_str){key, (size_t)(dot - key)});
  if (!known_key(call, at, component)) return check_component(call, at, component);
  return fail(call, "Check how it is spelled.", "%s has no field called \"%s\".", component, dot + 1);
}

// ---- Values ----

static bool is_value(const char *text) {
  toml_result_t parsed;
  char why[DOC_WHY_SIZE];
  if (!doc_value_parse(bas_str(text), &parsed, why)) return false;
  toml_free(parsed);
  return true;
}

static const char *quoted(spfx_call *call, const char *text) {
  doc_text out = {call->commands->allocator};
  doc_value_add_string(&out, bas_str(text));
  const char *copy = bas_arena_strdup(&call->arena, (spfx_str){out.ptr, out.len});
  doc_text_free(&out);
  return copy;
}

// The reference to the file at a path, or to a part of it written "path:part". NULL if there is no file.
static const char *reference_to(spfx_call *call, const char *text) {
  if (!spfx_call_project(call) || *text == '@') return NULL;
  spfx_ref ref = {.asset = cmd_find_asset(call, text)};
  const char *path = text;
  const char *colon = strrchr(text, ':');
  if (!ref.asset.value && colon && strlen(colon + 1) < sizeof(ref.part)) {
    path = bas_arena_strdup(&call->arena, (spfx_str){text, (size_t)(colon - text)});
    ref.asset = cmd_find_asset(call, path);
    snprintf(ref.part, sizeof(ref.part), "%s", colon + 1);
  }
  if (!ref.asset.value) return NULL;
  size_t size = spfx_ref_format(&ref, path, NULL, 0) + 1;
  char *out = bas_arena_alloc(&call->arena, size);
  spfx_ref_format(&ref, path, out, size);
  return quoted(call, out);
}

// The TOML text to store for what was typed. People leave the quotes off text and give files by their path,
// so where the field takes either, that is what a word that is no value means. NULL, reported, if it means
// nothing.
static const char *value_text(spfx_call *call, spfx_at at, const char *key, const char *value) {
  if (is_value(value)) return value;
  const char *kind = spfx_doc_kind(call->store, at);
  spfx_doc_field_rule rule = {0};
  bool known = doc_rule(call->store->context.schema, spfx_store_type(call->store, at.doc), kind ? kind : "",
                        key, &rule);
  if (!bas_utf8_valid(bas_str(value))) {
    fail(call, "Save the file that holds it as UTF-8.", "The value for %s is not UTF-8 text.", key);
    return NULL;
  }
  if (!known || rule.type == SPFX_DOC_FIELD_ASSET) {
    const char *reference = reference_to(call, value);
    if (reference) return reference;
  }
  switch (known ? rule.type : SPFX_DOC_FIELD_ANY) {
  case SPFX_DOC_FIELD_STRING:
  case SPFX_DOC_FIELD_ENUM:
  case SPFX_DOC_FIELD_COLOR:
  case SPFX_DOC_FIELD_OBJECT: return quoted(call, value);
  case SPFX_DOC_FIELD_ASSET:
    if (*value == '@') return quoted(call, value);
    fail(call, "Paths start at the project's folder, such as art/hero.png.",
         "There is no file \"%s\" in the project.", value);
    return NULL;
  default:
    fail(call, "Put text in quotes, such as '\"hello\"', and lists in brackets, such as \"[1, 2, 3]\".",
         "\"%s\" is not a value.", value);
    return NULL;
  }
}

// ---- Fields ----

static bool run_set(spfx_call *call) {
  const char *key = spfx_call_string(call, "key"), *value = spfx_call_string(call, "value");
  spfx_at *at;
  int count = targets(call, &at);
  for (int i = 0; i < count; i++) {
    if (!check_key(call, at[i], key)) return false;
    const char *text = value_text(call, at[i], key, value);
    const char *before = label(call, at[i]); // The name may be what is set.
    if (!text || !spfx_doc_set(call->store, at[i], key, text)) return false;
    say(call, "Set %s of %s to %s.", key, before, value);
  }
  return true;
}

static bool run_unset(spfx_call *call) {
  const char *key = spfx_call_string(call, "key");
  spfx_at *at;
  int count = targets(call, &at), reset = 0;
  for (int i = 0; i < count; i++) {
    if (!spfx_doc_get(call->store, at[i], key)) continue;
    if (!spfx_doc_set(call->store, at[i], key, NULL)) return false;
    say(call, "Reset %s of %s.", key, label(call, at[i]));
    reset++;
  }
  if (reset) return true;
  return fail(call, "Check how the field is spelled.", "%s has no value of its own for %s to reset.",
              label(call, at[0]), key);
}

// ---- Entities ----

// Names are what paths such as "Lights/Torch" are made of, so they can't look like a path or an ID.
static bool check_name(spfx_call *call, const char *name) {
  bool usable =
      *name && !strchr(name, '/') && *name != '#' && strcmp(name, ".") != 0 && bas_utf8_valid(bas_str(name));
  for (const char *c = name; *c && usable; c++) usable = (unsigned char)*c >= ' ' && *c != 0x7f;
  if (usable) return true;
  return fail(call, "Use a name without /, not starting with #, on one line.", "\"%s\" can't be a name.",
              name);
}

static bool run_entity_add(spfx_call *call) {
  const char *name = spfx_call_string(call, "name");
  if (!check_name(call, name)) return false;
  spfx_id doc = spfx_call_id(call, "doc");
  spfx_at parent = {doc, spfx_call_object(call, "parent").object};
  if (parent.object.value && !check_entity(call, parent)) return false;
  spfx_at at = spfx_doc_add(call->store, parent, "entity", (spfx_id){0});
  if (!at.object.value || !spfx_doc_set_string(call->store, at, "name", name)) return false;
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(at.object, id);
  say(call, "Added %s (#%s).", name, id);
  return true;
}

static bool run_entity_remove(spfx_call *call) {
  spfx_at *at;
  int count = targets(call, &at);
  for (int i = 0; i < count; i++) {
    if (at[i].object.value && !spfx_doc_kind(call->store, at[i])) continue; // It went with its parent.
    if (!check_entity(call, at[i])) return false;
    const char *name = label(call, at[i]);
    if (!spfx_doc_remove(call->store, at[i])) return false;
    say(call, "Removed %s.", name);
  }
  return true;
}

static bool run_entity_move(spfx_call *call) {
  spfx_at parent = spfx_call_object(call, "parent"), after = spfx_call_object(call, "after");
  bool has_parent = spfx_call_string(call, "parent"), has_after = spfx_call_string(call, "after");
  bool first = spfx_call_number(call, "first", 0) != 0;
  if (first && has_after) return fail(call, "Give one of them.", "after and first say two different places.");
  if (parent.object.value && !check_entity(call, parent)) return false;
  if (has_after && !check_entity(call, after)) return false;
  if (has_after && has_parent && spfx_doc_parent(call->store, after).value != parent.object.value) {
    return fail(call, "Name a child of the new parent, or leave parent out.", "%s is not below %s.",
                label(call, after), label(call, parent));
  }
  spfx_id previous = has_after ? after.object : (spfx_id){0};
  spfx_at *at;
  int count = targets(call, &at);
  // Put first, each goes first among its own neighbours, behind those of them moved before it.
  spfx_id *moved_below = BAS_ARENA_ARRAY(&call->arena, spfx_id, count);
  for (int i = 0; i < count; i++) {
    if (!check_entity(call, at[i])) return false;
    if (has_after && at[i].object.value == after.object.value)
      return fail(call, "Name another entity.", "%s can't go after itself.", label(call, after));
    spfx_id below = parent.object;
    if (!has_parent && has_after)
      below = spfx_doc_parent(call->store, after);
    else if (!has_parent && first)
      below = spfx_doc_parent(call->store, at[i]);
    if (first) previous = SPFX_DOC_FIRST;
    for (int k = i - 1; first && k >= 0; k--) {
      if (moved_below[k].value != below.value) continue;
      previous = at[k].object;
      break;
    }
    moved_below[i] = below;
    if (!spfx_doc_move(call->store, at[i], below, previous)) return false;
    if (has_after) previous = at[i].object;
    say(call, "Moved %s.", label(call, at[i]));
  }
  return true;
}

static bool run_entity_rename(spfx_call *call) {
  const char *name = spfx_call_string(call, "name");
  spfx_at *at;
  if (targets(call, &at) > 1)
    return fail(call, "Select one entity.", "Only one entity can be renamed at once.");
  if (!check_name(call, name) || !check_entity(call, at[0])) return false;
  const char *before = label(call, at[0]);
  if (!spfx_doc_set_string(call->store, at[0], "name", name)) return false;
  say(call, "Renamed %s to %s.", before, name);
  return true;
}

// ---- Components ----

static bool run_component_add(spfx_call *call) {
  const char *component = spfx_call_string(call, "component");
  spfx_at *at;
  int count = targets(call, &at);
  for (int i = 0; i < count; i++) {
    if (!check_entity(call, at[i]) || !check_component(call, at[i], component)) return false;
    if (spfx_doc_has_component(call->store, at[i], component)) {
      say(call, "%s already has %s.", label(call, at[i]), component);
      continue;
    }
    if (!spfx_doc_add_component(call->store, at[i], component)) return false;
    say(call, "Added %s to %s.", component, label(call, at[i]));
  }
  return true;
}

static bool run_component_remove(spfx_call *call) {
  const char *component = spfx_call_string(call, "component");
  spfx_at *at;
  int count = targets(call, &at), removed = 0;
  for (int i = 0; i < count; i++) {
    if (!check_entity(call, at[i])) return false;
    if (!spfx_doc_has_component(call->store, at[i], component)) continue;
    if (!spfx_doc_remove_component(call->store, at[i], component)) return false;
    say(call, "Removed %s from %s.", component, label(call, at[i]));
    removed++;
  }
  if (removed) return true;
  return fail(call, "Check how the component is spelled.", "%s has no %s to remove.", label(call, at[0]),
              component);
}

// ---- The table ----

#define DOC_PARAM    {"doc", SPFX_PARAM_DOC, false, "The scene, prefab or other file, by path or @id."}
#define OBJECT_PARAM {"object", SPFX_PARAM_OBJECT, false, "By name path such as Lights/Torch, or #id."}

static const spfx_command set_command = {
    .name = "set",
    .title = "Set value",
    .summary = "Sets one field of an object.",
    .example = "scenes/level1.scene.toml Lights/Torch light.range 8",
    .params = {DOC_PARAM,
               {"object", SPFX_PARAM_OBJECT, false,
                "By name path such as Lights/Torch, or #id. A dot means the file's own settings."},
               {"key", SPFX_PARAM_KEY, false, "The field, such as transform.position."},
               {"value", SPFX_PARAM_VALUE, false,
                "Text, a number, a list such as \"[1, 2, 3]\", or a file's path."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_set,
};

static const spfx_command unset_command = {
    .name = "unset",
    .title = "Reset value",
    .summary = "Takes a field back to its default.",
    .example = "scenes/level1.scene.toml Lights/Torch light.range",
    .params = {DOC_PARAM, OBJECT_PARAM, {"key", SPFX_PARAM_KEY, false, "The field, such as light.range."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_unset,
};

static const spfx_command entity_add_command = {
    .name = "entity.add",
    .title = "Add entity",
    .summary = "Adds an empty entity to a scene or prefab.",
    .shortcut = "mod+shift+n",
    .example = "scenes/level1.scene.toml Lamp parent=Lights",
    .params = {DOC_PARAM,
               {"name", SPFX_PARAM_STRING, false, "What to call it."},
               {"parent", SPFX_PARAM_OBJECT, true, "The entity to put it under. Left out: the top."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_entity_add,
};

static const spfx_command entity_remove_command = {
    .name = "entity.remove",
    .title = "Remove entity",
    .summary = "Removes an entity and everything below it.",
    .example = "scenes/level1.scene.toml Statue",
    .params = {DOC_PARAM, OBJECT_PARAM},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_entity_remove,
};

static const spfx_command entity_move_command = {
    .name = "entity.move",
    .title = "Move entity",
    .summary = "Moves an entity to another parent or place.",
    .example = "scenes/level1.scene.toml Statue parent=Lights",
    .params = {DOC_PARAM,
               OBJECT_PARAM,
               {"parent", SPFX_PARAM_OBJECT, true, "The new parent, or a dot for the top."},
               {"after", SPFX_PARAM_OBJECT, true, "The neighbour it should follow."},
               {"first", SPFX_PARAM_BOOL, true, "true to put it before its neighbours."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_entity_move,
};

static const spfx_command entity_rename_command = {
    .name = "entity.rename",
    .title = "Rename entity",
    .summary = "Gives an entity another name.",
    .example = "scenes/level1.scene.toml Statue Monument",
    .params = {DOC_PARAM, OBJECT_PARAM, {"name", SPFX_PARAM_STRING, false, "The new name."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_entity_rename,
};

static const spfx_command component_add_command = {
    .name = "component.add",
    .title = "Add component",
    .summary = "Gives an entity a component with its default values.",
    .example = "scenes/level1.scene.toml Statue light",
    .params = {DOC_PARAM,
               OBJECT_PARAM,
               {"component", SPFX_PARAM_STRING, false, "Such as light, camera or sprite."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_component_add,
};

static const spfx_command component_remove_command = {
    .name = "component.remove",
    .title = "Remove component",
    .summary = "Takes a component and its values off an entity.",
    .example = "scenes/level1.scene.toml Player box_collider_2d",
    .params = {DOC_PARAM,
               OBJECT_PARAM,
               {"component", SPFX_PARAM_STRING, false, "Such as light, camera or sprite."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_component_remove,
};

const spfx_command *const cmd_document_commands[] = {
    &set_command,         &unset_command,         &entity_add_command,    &entity_remove_command,
    &entity_move_command, &entity_rename_command, &component_add_command, &component_remove_command,
};
const int cmd_document_command_count = BAS_COUNT(cmd_document_commands);
