// Writes project.d.luau: every name a script can use, for people, for completion and for the type checker.
#include "script/shim.h"

#include <spfx/script_component.h>
#include <spfx/transform.h>
#include <stdio.h>

typedef struct def_writer {
  bas_arena *arena;
  BAS_ARRAY(char) text;
  const spfx_registry *registry;
  const spfx_meta *const *metas;
  size_t meta_count;
} def_writer;

static void put(def_writer *w, const char *text) {
  size_t size = strlen(text);
  BAS_RESERVE(w->arena->allocator, &w->text, w->text.count + (int)size);
  memcpy(w->text.items + w->text.count, text, size);
  w->text.count += (int)size;
}

static void putf(def_writer *w, const char *format, ...) SPFX_PRINTF(2, 3);
static void putf(def_writer *w, const char *format, ...) {
  bas_arena_mark mark = bas_arena_save(w->arena);
  va_list args;
  va_start(args, format);
  put(w, bas_arena_vprintf(w->arena, format, args));
  va_end(args);
  bas_arena_restore(w->arena, mark);
}

// ---- Names ----

static bool listed(const char *name, const char *const *list) {
  for (; *list; list++)
    if (!strcmp(name, *list)) return true;
  return false;
}

static const char *const keywords[] = {
    "and",   "break", "do",  "else", "elseif", "end",    "false", "for",  "function", "if",    "in",
    "local", "nil",   "not", "or",   "repeat", "return", "then",  "true", "until",    "while", NULL};

// What every entity has. A component or function of the same name can't be reached through it.
static const char *const entity_members[] = {
    "name",     "alive", "active",   "parent",         "position", "x",   "y",      "z",
    "rotation", "angle", "scale",    "despawn",        "has",      "add", "remove", "get",
    "set",      "find",  "children", "world_position", "teleport", NULL};

const char *const *sct_entity_members(void) {
  return entity_members;
}

static const char *const globals[] = {
    "assert",       "bit32",  "buffer",   "color",  "coroutine", "count",      "each",     "error",
    "getmetatable", "input",  "ipairs",   "math",   "nearest",   "newproxy",   "next",     "pairs",
    "pcall",        "print",  "rawequal", "rawget", "rawlen",    "rawset",     "require",  "select",
    "setmetatable", "spfx",   "string",   "table",  "time",      "tonumber",   "tostring", "type",
    "typeof",       "unpack", "utf8",     "vector", "wait",      "wait_until", "xpcall",   NULL};

static bool usable(const char *name) {
  return sct_good_name(name) && !listed(name, keywords);
}

static bool is_component(const spfx_type_info *info) {
  // Tags have no fields, and scripts are named "script:<id>".
  return info->field_count && info->id != SPFX_TYPE_TRANSFORM && info->id != SPFX_TYPE_SCRIPT &&
         usable(info->name) && !listed(info->name, entity_members);
}

const char *const *sct_components(const spfx_registry *registry, bas_arena *arena, size_t *count) {
  size_t total = 0;
  for (spfx_type t = 0; (t = spfx_registry_next(registry, t));)
    if (is_component(spfx_registry_type(registry, t))) total++;
  const char **names = BAS_ARENA_ARRAY(arena, const char *, total + 1);
  *count = 0;
  for (spfx_type t = 0; (t = spfx_registry_next(registry, t));) {
    const spfx_type_info *info = spfx_registry_type(registry, t);
    if (is_component(info)) names[(*count)++] = info->name;
  }
  return names;
}

// rigid_body_2d becomes RigidBody2d.
static char *pascal(bas_arena *arena, const char *name, const char *suffix) {
  char *out = bas_arena_alloc(arena, strlen(name) + strlen(suffix) + 1), *at = out;
  bool upper = true;
  for (; *name; name++) {
    if (*name == '_') {
      upper = true;
      continue;
    }
    *at++ = upper && *name >= 'a' && *name <= 'z' ? (char)(*name - 'a' + 'A') : *name;
    upper = false;
  }
  memcpy(at, suffix, strlen(suffix) + 1);
  return out;
}

const char *sct_component_type(bas_arena *arena, const char *name) {
  static const char *const taken[] = {"color", "entity", "image", "script_self", "self", NULL};
  // Two names that differ only in underscores would give one type.
  size_t length = strlen(name);
  bool plain = !listed(name, taken) && !strstr(name, "__") && name[length - 1] != '_';
  if (length > 6 && !strcmp(name + length - 6, "_asset")) plain = false; // audio_asset and the kind audio.
  return plain ? pascal(arena, name, "") : bas_arena_printf(arena, "Component_%s", name);
}

static const char *asset_type(bas_arena *arena, const char *kind) {
  if (!strcmp(kind, "image")) return "Image";
  return pascal(arena, sct_good_name(kind) ? kind : "other", "Asset");
}

// ---- Fields ----

static void put_quoted(def_writer *w, const char *text) {
  put(w, "\"");
  for (; *text; text++) {
    char piece[3] = {*text, 0, 0};
    if (*text == '"' || *text == '\\') piece[0] = '\\', piece[1] = *text;
    put(w, piece);
  }
  put(w, "\"");
}

static void put_type(def_writer *w, const spfx_field_info *field) {
  switch (field->kind) {
  case SPFX_KIND_BOOL: put(w, "boolean"); return;
  case SPFX_KIND_I32:
  case SPFX_KIND_U32:
  case SPFX_KIND_F32:
  case SPFX_KIND_F64: put(w, "number"); return;
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3: put(w, "vector"); return;
  case SPFX_KIND_COLOR: put(w, "Color"); return;
  case SPFX_KIND_STRING: put(w, "string"); return;
  case SPFX_KIND_ENTITY: put(w, "Entity"); return;
  case SPFX_KIND_ASSET: put(w, asset_type(w->arena, field->asset)); return;
  case SPFX_KIND_ENUM:
    for (uint32_t i = 0; i < field->value_count; i++) {
      if (i) put(w, " | ");
      put_quoted(w, field->values[i].name);
    }
    return;
  case SPFX_KIND_RECT: // Only its parts can be reached.
  case SPFX_KIND_NONE: break;
  }
  put(w, "any");
}

static void put_doc(def_writer *w, const char *indent, const char *doc, const char *unit) {
  if (!doc && !unit) return;
  putf(w, "%s-- ", indent);
  for (const char *c = doc ? doc : ""; *c; c++) {
    char piece[2] = {(unsigned char)*c < ' ' ? ' ' : *c, 0};
    put(w, piece);
  }
  if (unit) putf(w, "%s%s", doc ? " In " : "In ", unit);
  put(w, unit ? ".\n" : "\n");
}

static bool has_field(const spfx_type_info *info, const char *name) {
  for (uint32_t i = 0; i < info->field_count; i++)
    if (!strcmp(info->fields[i].name, name)) return true;
  return false;
}

static void put_parts(def_writer *w, const spfx_type_info *info, const spfx_field_info *field) {
  const char *parts = field->kind == SPFX_KIND_VEC2   ? "xy"
                      : field->kind == SPFX_KIND_VEC3 ? "xyz"
                      : field->kind == SPFX_KIND_RECT ? "xywh"
                                                      : "";
  for (; *parts; parts++) {
    const char *name = bas_arena_printf(w->arena, "%s_%c", field->name, *parts);
    if (!has_field(info, name)) putf(w, "    %s: number\n", name);
  }
}

static const spfx_item_meta *find_meta(const def_writer *w, const char *name, bool function) {
  for (size_t m = 0; m < w->meta_count; m++) {
    const spfx_item_meta *items = function ? w->metas[m]->functions : w->metas[m]->types;
    uint32_t count = function ? w->metas[m]->function_count : w->metas[m]->type_count;
    for (uint32_t i = 0; i < count; i++)
      if (!strcmp(items[i].name, name)) return &items[i];
  }
  return NULL;
}

static void put_component(def_writer *w, const spfx_type_info *info) {
  const spfx_item_meta *meta = find_meta(w, info->name, false);
  put(w, "\n");
  put_doc(w, "", meta ? meta->doc : NULL, NULL);
  putf(w, "declare extern type %s with\n", sct_component_type(w->arena, info->name));
  for (uint32_t i = 0; i < info->field_count; i++) {
    const spfx_field_info *field = &info->fields[i];
    if (field->count > 1 || !usable(field->name)) continue;
    const spfx_field_meta *about = meta && i < meta->field_count ? &meta->fields[i] : NULL;
    put_doc(w, "    ", about ? about->doc : NULL, about ? about->unit : NULL);
    if (field->kind != SPFX_KIND_RECT) {
      putf(w, "    %s: ", field->name);
      put_type(w, field);
      put(w, "\n");
    }
    put_parts(w, info, field);
  }
  put(w, "end\n");
}

// ---- Functions of the schema ----

static bool is_method(const spfx_function_info *function) {
  return function->param_count && function->params[0].kind == SPFX_KIND_ENTITY &&
         function->params[0].count <= 1;
}

bool sct_function_offered(const spfx_function_info *function, bool *method) {
  *method = is_method(function);
  if (!usable(function->name) || listed(function->name, *method ? entity_members : globals)) return false;
  for (uint32_t i = 0; i < function->param_count; i++)
    if (function->params[i].count > 1 || function->params[i].kind == SPFX_KIND_RECT) return false;
  // The reflection says neither how long a text is nor which choices there are, so no game can hand one out.
  // tests/sheet/test_offered.c compares this with what the runtime binds.
  return function->result != SPFX_KIND_RECT && function->result != SPFX_KIND_ENUM &&
         function->result != SPFX_KIND_STRING;
}

static void put_function(def_writer *w, const spfx_function_info *function) {
  bool method = is_method(function);
  const spfx_item_meta *meta = find_meta(w, function->name, true);
  const char *indent = method ? "    " : "";
  put_doc(w, indent, meta ? meta->doc : NULL, NULL);
  putf(w, method ? "    function %s(self" : "declare function %s(", function->name);
  for (uint32_t i = method; i < function->param_count; i++) {
    const spfx_field_info *param = &function->params[i];
    if (i) put(w, ", ");
    if (usable(param->name))
      putf(w, "%s: ", param->name);
    else
      putf(w, "value_%u: ", i + 1);
    put_type(w, param);
  }
  put(w, "): ");
  if (function->result == SPFX_KIND_NONE)
    put(w, "()");
  else if (function->result == SPFX_KIND_ENUM || function->result == SPFX_KIND_ASSET)
    put(w, "any"); // The description doesn't say which.
  else
    put_type(w, &(spfx_field_info){.kind = function->result});
  put(w, "\n");
}

static void put_functions(def_writer *w, bool methods) {
  const spfx_function_info *function;
  bool method;
  for (uint32_t i = 0; (function = spfx_registry_function(w->registry, i)); i++)
    if (sct_function_offered(function, &method) && method == methods) put_function(w, function);
}

// A component with the name of a method: entity.name is the method, and spfx.need still gives the component.
static bool hidden_by_method(const def_writer *w, const char *component) {
  const spfx_function_info *function;
  bool method;
  for (uint32_t i = 0; (function = spfx_registry_function(w->registry, i)); i++)
    if (!strcmp(function->name, component) && sct_function_offered(function, &method) && method) return true;
  return false;
}

// ---- Fixed parts ----

static const char *const head =
    "-- Every name a script can use, made from the project's components and functions. Do not edit.\n"
    "--\n"
    "-- A vector can't be changed in place. So every vector `size` also has `size_x` and `size_y`.\n"
    "\n"
    "declare extern type Color with\n"
    "    read r: number\n"
    "    read g: number\n"
    "    read b: number\n"
    "    read a: number\n"
    "end\n"
    "\n"
    "declare color: {\n"
    "    -- From 0 to 1. Without the last value the color is opaque.\n"
    "    read rgb: (red: number, green: number, blue: number, alpha: number?) -> Color,\n"
    "    -- \"#ff8800\", or \"#ff880080\" for half transparent.\n"
    "    read hex: (text: string) -> Color,\n"
    "    read white: Color,\n"
    "    read black: Color,\n"
    "    read red: Color,\n"
    "    read green: Color,\n"
    "    read blue: Color,\n"
    "    read yellow: Color,\n"
    "    read transparent: Color,\n"
    "}\n";

static const char *const entity_head =
    "\n"
    "-- A thing in the world.\n"
    "declare extern type Entity with\n"
    "    name: string\n"
    "    -- False once it's despawned, and for an entity that was never set.\n"
    "    read alive: boolean\n"
    "    -- Switched off, it isn't drawn and its scripts don't run.\n"
    "    active: boolean\n"
    "    read parent: Entity?\n"
    "    -- Where it is, relative to its parent. In m.\n"
    "    position: vector\n"
    "    x: number\n"
    "    y: number\n"
    "    z: number\n"
    "    -- Around x, y and z. In deg.\n"
    "    rotation: vector\n"
    "    -- The part of the rotation around z, which is all a flat game needs. In deg.\n"
    "    angle: number\n"
    "    scale: vector\n";

static const char *const entity_tail =
    "    -- Removes the entity and its children.\n"
    "    function despawn(self): ()\n"
    "    -- Whether it has a component or a tag.\n"
    "    function has(self, name: string): boolean\n"
    "    function add(self, name: string, values: { [string]: any }?): ()\n"
    "    function remove(self, name: string): ()\n"
    "    -- A field declared by one of its scripts or sheets.\n"
    "    function get(self, name: string): any\n"
    "    function set(self, name: string, value: any): ()\n"
    "    -- A child, by name or by path: \"arm/hand\".\n"
    "    function find(self, path: string): Entity?\n"
    "    function children(self): { Entity }\n"
    "    function world_position(self): vector\n"
    "    -- Moves it without blending from where it was.\n"
    "    function teleport(self, position: vector): ()\n";

static const char *const script_part =
    "\n"
    "-- What `self` has besides the script's own fields.\n"
    "export type ScriptSelf = {\n"
    "    read entity: Entity,\n"
    "    -- Starts a function that may wait. It runs now, up to its first wait.\n"
    "    read run: (self: any, sequence: () -> ()) -> (),\n"
    "    -- The same, unless one of this name is still running.\n"
    "    read run_once: (self: any, name: string, sequence: () -> ()) -> (),\n"
    "    read stop: (self: any, name: string) -> (),\n"
    "}\n"
    "\n"
    "declare spfx: {\n"
    "    -- Declares a script's fields. The result is also the type of `self`.\n"
    "    read fields: <F>(fields: F) -> F & ScriptSelf,\n"
    "    -- A number with limits and a unit.\n"
    "    read range: (start: number, lowest: number, highest: number, unit: string?) -> number,\n"
    "    -- A whole number.\n"
    "    read int: (start: number, lowest: number?, highest: number?) -> number,\n"
    "    -- A text with room for more than the usual 127 bytes.\n"
    "    read text: (start: string, bytes: number) -> string,\n"
    "    -- One of a few texts. It starts as the first.\n"
    "    read choice: (first: string, ...string) -> string,\n"
    "    -- An entity, set in the editor or later.\n"
    "    read entity: () -> Entity,\n"
    "    read image: (path: string?) -> Image,\n"
    "    -- Not shown in the inspector.\n"
    "    read hidden: <T>(value: T) -> T,\n"
    "    -- Left out of saved games.\n"
    "    read unsaved: <T>(value: T) -> T,\n"
    "    -- The field had another name before. Keeps the values people have set.\n"
    "    read was: <T>(old_name: string, value: T) -> T,\n"
    "    -- Any value, kept only while the game runs.\n"
    "    read state: <T>(value: T) -> T,\n"
    "    -- A component that is added together with the script.\n"
    "    read need: {\n";

static const char *const tail =
    "    },\n"
    "}\n"
    "\n"
    "-- Every entity with a tag or a component: for enemy in each(\"enemy\") do\n"
    "declare function each(tag_or_component: string): () -> Entity\n"
    "declare function count(tag_or_component: string): number\n"
    "declare function nearest(tag_or_component: string, to: vector, within: number?): Entity?\n"
    "\n"
    "-- The actions of the project's settings.\n"
    "declare input: {\n"
    "    read held: (action: string) -> boolean,\n"
    "    read pressed: (action: string) -> boolean,\n"
    "    read released: (action: string) -> boolean,\n"
    "    -- From -1 to 1.\n"
    "    read axis: (negative: string, positive: string) -> number,\n"
    "}\n"
    "\n"
    "declare time: {\n"
    "    -- Seconds of game time.\n"
    "    read now: number,\n"
    "    read tick: number,\n"
    "    -- The length of one tick, the same as dt.\n"
    "    read step: number,\n"
    "}\n"
    "\n"
    "-- Waits for some seconds, or for one tick. Only in `start` and in functions started with self:run.\n"
    "declare function wait(seconds: number?): ()\n"
    "declare function wait_until(condition: () -> boolean): ()\n";

// ---- The file ----

// One type per kind of asset that a component or function mentions.
static void put_assets(def_writer *w, const char *const *components, size_t count) {
  BAS_ARRAY(const char *) seen = {0};
  BAS_PUSH(w->arena->allocator, &seen, "Image");
  for (size_t c = 0; c < count; c++) {
    const spfx_type_info *info =
        spfx_registry_type(w->registry, spfx_registry_find(w->registry, components[c]));
    for (uint32_t i = 0; i < info->field_count; i++)
      if (info->fields[i].kind == SPFX_KIND_ASSET)
        BAS_PUSH(w->arena->allocator, &seen, asset_type(w->arena, info->fields[i].asset));
  }
  const spfx_function_info *function;
  for (uint32_t f = 0; (function = spfx_registry_function(w->registry, f)); f++)
    for (uint32_t i = 0; i < function->param_count; i++)
      if (function->params[i].kind == SPFX_KIND_ASSET)
        BAS_PUSH(w->arena->allocator, &seen, asset_type(w->arena, function->params[i].asset));
  put(w, "\n");
  for (int i = 0; i < seen.count; i++) {
    bool first = true;
    for (int k = 0; k < i; k++) first = first && strcmp(seen.items[k], seen.items[i]);
    if (first) putf(w, "declare extern type %s with\nend\n", seen.items[i]);
  }
  BAS_ARRAY_FREE(w->arena->allocator, &seen);
}

spfx_str sct_definitions(const spfx_registry *registry, const spfx_meta *const *metas, size_t meta_count,
                         bas_arena *arena) {
  def_writer w = {.arena = arena, .registry = registry, .metas = metas, .meta_count = metas ? meta_count : 0};
  size_t count;
  const char *const *components = sct_components(registry, arena, &count);
  put(&w, head);
  put_assets(&w, components, count);
  for (size_t i = 0; i < count; i++)
    put_component(&w, spfx_registry_type(registry, spfx_registry_find(registry, components[i])));

  put(&w, entity_head);
  for (size_t i = 0; i < count; i++)
    if (!hidden_by_method(&w, components[i]))
      putf(&w, "    read %s: %s?\n", components[i], sct_component_type(arena, components[i]));
  put(&w, entity_tail);
  put_functions(&w, true);
  put(&w, "end\n");

  put(&w, script_part);
  for (size_t i = 0; i < count; i++)
    putf(&w, "        read %s: %s,\n", components[i], sct_component_type(arena, components[i]));
  put(&w, tail);
  put_functions(&w, false);

  spfx_str result = {bas_arena_strdup(arena, (spfx_str){w.text.items, (size_t)w.text.count}),
                     (size_t)w.text.count};
  BAS_ARRAY_FREE(arena->allocator, &w.text);
  return result;
}
