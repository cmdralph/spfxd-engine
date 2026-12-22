// project.toml becomes the settings payload. Also here: reading the values that documents and sidecars hold,
// which every importer needs.
#include "import/import.h"

#include <spfx/input.h>

#include <math.h>
#include <stdio.h>

// ---- Values ----

bool imp_value_parse(const char *text, toml_result_t *result, toml_datum_t *value) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  size_t length = strlen(text), size = length + sizeof("v = ");
  if (size > (size_t)INT32_MAX) return false;
  char *line = bas_alloc(heap, size);
  memcpy(line, "v = ", 4);
  memcpy(line + 4, text, length + 1);
  *result = toml_parse(line, (int)(size - 1));
  bas_free(heap, line, size);
  // Exactly one value: more lines would be more keys.
  if (result->ok && result->toptab.u.tab.size == 1) {
    *value = toml_seek(result->toptab, "v");
    if (value->type != TOML_UNKNOWN) return true;
  }
  toml_free(*result);
  return false;
}

bool imp_value_number(toml_datum_t value, double *out) {
  if (value.type == TOML_INT64)
    *out = (double)value.u.int64;
  else if (value.type == TOML_FP64 && isfinite(value.u.fp64))
    *out = value.u.fp64;
  else
    return false;
  return true;
}

static int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool imp_value_color(toml_datum_t value, spfx_color *out) {
  float channel[4] = {0, 0, 0, 1};
  if (value.type == TOML_STRING) {
    const char *text = value.u.s;
    size_t length = strlen(text);
    if ((length != 7 && length != 9) || text[0] != '#') return false;
    for (size_t i = 0; i < (length - 1) / 2; i++) {
      int high = hex_digit(text[1 + i * 2]), low = hex_digit(text[2 + i * 2]);
      if (high < 0 || low < 0) return false;
      channel[i] = (float)(high * 16 + low) / 255.0f;
    }
  } else if (value.type == TOML_ARRAY && (value.u.arr.size == 3 || value.u.arr.size == 4)) {
    for (int i = 0; i < value.u.arr.size; i++) {
      double number = 0;
      // Light may be brighter than 1; see-through may not be more than solid.
      if (!imp_value_number(value.u.arr.elem[i], &number) || number < 0 || number > (i < 3 ? 1e6 : 1))
        return false;
      channel[i] = (float)number;
    }
  } else {
    return false;
  }
  *out = (spfx_color){channel[0], channel[1], channel[2], channel[3]};
  return true;
}

// ---- Bindings ----

typedef struct binding_name {
  const char *name;
  spfx_settings_binding binding;
} binding_name;

#define KEY(name, code)                                                                                      \
  {                                                                                                          \
    "key:" name, {                                                                                           \
      SPFX_BIND_KEY, 0, (code)                                                                               \
    }                                                                                                        \
  }
#define MOUSE(name, code)                                                                                    \
  {                                                                                                          \
    "mouse:" name, {                                                                                         \
      SPFX_BIND_BUTTON, 0, (code)                                                                            \
    }                                                                                                        \
  }
#define PAD(name, code)                                                                                      \
  {                                                                                                          \
    "pad:" name, {                                                                                           \
      SPFX_BIND_PAD_BUTTON, 0, (code)                                                                        \
    }                                                                                                        \
  }
#define AXIS(name, code, sign)                                                                               \
  {                                                                                                          \
    "pad:" name, {                                                                                           \
      SPFX_BIND_PAD_AXIS, (sign), (code)                                                                     \
    }                                                                                                        \
  }

// Every input a project can bind, by the names in input.h without their prefixes.
static const binding_name BINDINGS[] = {
    KEY("a", SPFX_KEY_A), KEY("b", SPFX_KEY_B), KEY("c", SPFX_KEY_C), KEY("d", SPFX_KEY_D),
    KEY("e", SPFX_KEY_E), KEY("f", SPFX_KEY_F), KEY("g", SPFX_KEY_G), KEY("h", SPFX_KEY_H),
    KEY("i", SPFX_KEY_I), KEY("j", SPFX_KEY_J), KEY("k", SPFX_KEY_K), KEY("l", SPFX_KEY_L),
    KEY("m", SPFX_KEY_M), KEY("n", SPFX_KEY_N), KEY("o", SPFX_KEY_O), KEY("p", SPFX_KEY_P),
    KEY("q", SPFX_KEY_Q), KEY("r", SPFX_KEY_R), KEY("s", SPFX_KEY_S), KEY("t", SPFX_KEY_T),
    KEY("u", SPFX_KEY_U), KEY("v", SPFX_KEY_V), KEY("w", SPFX_KEY_W), KEY("x", SPFX_KEY_X),
    KEY("y", SPFX_KEY_Y), KEY("z", SPFX_KEY_Z), KEY("1", SPFX_KEY_1), KEY("2", SPFX_KEY_2),
    KEY("3", SPFX_KEY_3), KEY("4", SPFX_KEY_4), KEY("5", SPFX_KEY_5), KEY("6", SPFX_KEY_6),
    KEY("7", SPFX_KEY_7), KEY("8", SPFX_KEY_8), KEY("9", SPFX_KEY_9), KEY("0", SPFX_KEY_0),
    KEY("enter", SPFX_KEY_ENTER), KEY("escape", SPFX_KEY_ESCAPE), KEY("backspace", SPFX_KEY_BACKSPACE),
    KEY("tab", SPFX_KEY_TAB), KEY("space", SPFX_KEY_SPACE), KEY("minus", SPFX_KEY_MINUS),
    KEY("equals", SPFX_KEY_EQUALS), KEY("left_bracket", SPFX_KEY_LEFT_BRACKET),
    KEY("right_bracket", SPFX_KEY_RIGHT_BRACKET), KEY("backslash", SPFX_KEY_BACKSLASH),
    KEY("semicolon", SPFX_KEY_SEMICOLON), KEY("apostrophe", SPFX_KEY_APOSTROPHE),
    KEY("grave", SPFX_KEY_GRAVE), KEY("comma", SPFX_KEY_COMMA), KEY("period", SPFX_KEY_PERIOD),
    KEY("slash", SPFX_KEY_SLASH), KEY("caps_lock", SPFX_KEY_CAPS_LOCK), KEY("f1", SPFX_KEY_F1),
    KEY("f2", SPFX_KEY_F2), KEY("f3", SPFX_KEY_F3), KEY("f4", SPFX_KEY_F4), KEY("f5", SPFX_KEY_F5),
    KEY("f6", SPFX_KEY_F6), KEY("f7", SPFX_KEY_F7), KEY("f8", SPFX_KEY_F8), KEY("f9", SPFX_KEY_F9),
    KEY("f10", SPFX_KEY_F10), KEY("f11", SPFX_KEY_F11), KEY("f12", SPFX_KEY_F12),
    KEY("insert", SPFX_KEY_INSERT), KEY("home", SPFX_KEY_HOME), KEY("page_up", SPFX_KEY_PAGE_UP),
    KEY("delete", SPFX_KEY_DELETE), KEY("end", SPFX_KEY_END), KEY("page_down", SPFX_KEY_PAGE_DOWN),
    KEY("right", SPFX_KEY_RIGHT), KEY("left", SPFX_KEY_LEFT), KEY("down", SPFX_KEY_DOWN),
    KEY("up", SPFX_KEY_UP), KEY("pad_divide", SPFX_KEY_PAD_DIVIDE),
    KEY("pad_multiply", SPFX_KEY_PAD_MULTIPLY), KEY("pad_minus", SPFX_KEY_PAD_MINUS),
    KEY("pad_plus", SPFX_KEY_PAD_PLUS), KEY("pad_enter", SPFX_KEY_PAD_ENTER), KEY("pad_0", SPFX_KEY_PAD_0),
    KEY("pad_1", SPFX_KEY_PAD_1), KEY("pad_2", SPFX_KEY_PAD_2), KEY("pad_3", SPFX_KEY_PAD_3),
    KEY("pad_4", SPFX_KEY_PAD_4), KEY("pad_5", SPFX_KEY_PAD_5), KEY("pad_6", SPFX_KEY_PAD_6),
    KEY("pad_7", SPFX_KEY_PAD_7), KEY("pad_8", SPFX_KEY_PAD_8), KEY("pad_9", SPFX_KEY_PAD_9),
    KEY("pad_period", SPFX_KEY_PAD_PERIOD), KEY("left_ctrl", SPFX_KEY_LEFT_CTRL),
    KEY("left_shift", SPFX_KEY_LEFT_SHIFT), KEY("left_alt", SPFX_KEY_LEFT_ALT),
    KEY("left_super", SPFX_KEY_LEFT_SUPER), KEY("right_ctrl", SPFX_KEY_RIGHT_CTRL),
    KEY("right_shift", SPFX_KEY_RIGHT_SHIFT), KEY("right_alt", SPFX_KEY_RIGHT_ALT),
    KEY("right_super", SPFX_KEY_RIGHT_SUPER),

    MOUSE("left", SPFX_BUTTON_LEFT), MOUSE("right", SPFX_BUTTON_RIGHT), MOUSE("middle", SPFX_BUTTON_MIDDLE),
    MOUSE("back", SPFX_BUTTON_BACK), MOUSE("forward", SPFX_BUTTON_FORWARD),

    PAD("south", SPFX_PAD_SOUTH), PAD("east", SPFX_PAD_EAST), PAD("west", SPFX_PAD_WEST),
    PAD("north", SPFX_PAD_NORTH), PAD("back", SPFX_PAD_BACK), PAD("guide", SPFX_PAD_GUIDE),
    PAD("start", SPFX_PAD_START), PAD("left_stick", SPFX_PAD_LEFT_STICK),
    PAD("right_stick", SPFX_PAD_RIGHT_STICK), PAD("left_shoulder", SPFX_PAD_LEFT_SHOULDER),
    PAD("right_shoulder", SPFX_PAD_RIGHT_SHOULDER), PAD("dpad_up", SPFX_PAD_DPAD_UP),
    PAD("dpad_down", SPFX_PAD_DPAD_DOWN), PAD("dpad_left", SPFX_PAD_DPAD_LEFT),
    PAD("dpad_right", SPFX_PAD_DPAD_RIGHT),

    // Sticks have a direction; right and up are +. Triggers only go one way.
    AXIS("left_x-", SPFX_PAD_LEFT_X, -1), AXIS("left_x+", SPFX_PAD_LEFT_X, 1),
    AXIS("left_y-", SPFX_PAD_LEFT_Y, -1), AXIS("left_y+", SPFX_PAD_LEFT_Y, 1),
    AXIS("right_x-", SPFX_PAD_RIGHT_X, -1), AXIS("right_x+", SPFX_PAD_RIGHT_X, 1),
    AXIS("right_y-", SPFX_PAD_RIGHT_Y, -1), AXIS("right_y+", SPFX_PAD_RIGHT_Y, 1),
    AXIS("left_trigger", SPFX_PAD_LEFT_TRIGGER, 1), AXIS("right_trigger", SPFX_PAD_RIGHT_TRIGGER, 1)};

bool imp_binding_parse(const char *name, spfx_settings_binding *out) {
  for (int i = 0; i < BAS_COUNT(BINDINGS); i++) {
    if (strcmp(BINDINGS[i].name, name)) continue;
    *out = BINDINGS[i].binding;
    return true;
  }
  return false;
}

#define LONGEST_GUESS 40

// How many letters must be added, dropped or changed to get from one to the other.
static int distance(const char *a, const char *b) {
  int row[LONGEST_GUESS + 1];
  int width = (int)strlen(b);
  for (int i = 0; i <= width; i++) row[i] = i;
  for (int i = 0; a[i]; i++) {
    int diagonal = row[0];
    row[0] = i + 1;
    for (int k = 1; k <= width; k++) {
      int above = row[k];
      int best = diagonal + (a[i] != b[k - 1]);
      best = BAS_MIN(best, above + 1);
      row[k] = BAS_MIN(best, row[k - 1] + 1);
      diagonal = above;
    }
  }
  return row[width];
}

const char *imp_binding_suggest(const char *name) {
  if (strlen(name) > LONGEST_GUESS) return NULL;
  const char *closest = NULL;
  int fewest = 3; // Further off than two letters is a guess nobody is helped by.
  for (int i = 0; i < BAS_COUNT(BINDINGS); i++) {
    int far = distance(name, BINDINGS[i].name);
    if (far < fewest) fewest = far, closest = BINDINGS[i].name;
  }
  return closest;
}

// ---- The settings payload ----

typedef struct settings {
  const spfx_store *store;
  spfx_id doc;
  const char *path;
  spfx_allocator a;
  spfx_diag_sink diag;
  BAS_ARRAY(spfx_settings_action) actions;
  BAS_ARRAY(spfx_settings_binding) bindings;
  BAS_ARRAY(char) strings;
} settings;

static void note(const settings *s, spfx_severity severity, spfx_id object, const char *hint,
                 const char *format, ...) SPFX_PRINTF(5, 6);
static void note(const settings *s, spfx_severity severity, spfx_id object, const char *hint,
                 const char *format, ...) {
  char problem[400];
  va_list args;
  va_start(args, format);
  vsnprintf(problem, sizeof(problem), format, args);
  va_end(args);
  spfx_diag diag = {.severity = severity,
                    .code = "import.settings",
                    .hint = hint,
                    .path = s->path,
                    .asset = s->doc,
                    .object = object};
  bas_report(s->diag, diag, "In %s, %s.", s->path, problem);
}

static uint32_t add_string(settings *s, const char *text) {
  if (!text[0]) return 0;
  uint32_t at = (uint32_t)s->strings.count;
  size_t length = strlen(text) + 1;
  BAS_RESERVE(s->a, &s->strings, s->strings.count + (int)length);
  memcpy(s->strings.items + at, text, length);
  s->strings.count += (int)length;
  return at;
}

// One number, or `count` of them from an array, each within the range. False, leaving out alone, if unset or
// wrong; wrong values are reported.
static bool read_numbers(const settings *s, const char *key, double min, double max, bool whole, int count,
                         double *out) {
  const char *text = spfx_doc_get(s->store, (spfx_at){.doc = s->doc}, key);
  if (!text) return false;
  double values[2] = {0};
  bool good = false;
  toml_result_t parsed;
  toml_datum_t value;
  if (imp_value_parse(text, &parsed, &value)) {
    good = count == 1 || (value.type == TOML_ARRAY && value.u.arr.size == count);
    for (int i = 0; good && i < count; i++) {
      toml_datum_t item = count == 1 ? value : value.u.arr.elem[i];
      good = imp_value_number(item, &values[i]) && values[i] >= min && values[i] <= max &&
             (!whole || values[i] == floor(values[i]));
    }
    toml_free(parsed);
  }
  if (good)
    memcpy(out, values, (size_t)count * sizeof(*out));
  else
    note(s, SPFX_WARNING, (spfx_id){0}, NULL, "\"%s\" must be %s from %g to %g, so the default is used", key,
         count == 1 ? (whole ? "a whole number" : "a number") : "two whole numbers", min, max);
  return good;
}

static bool add_binding(settings *s, spfx_id action, const char *name) {
  spfx_settings_binding binding;
  if (imp_binding_parse(name, &binding)) {
    if (s->bindings.count == (int)SPFX_SETTINGS_MAX_BINDINGS) {
      note(s, SPFX_ERROR, action, NULL, "there are more than %u key bindings", SPFX_SETTINGS_MAX_BINDINGS);
      return false;
    }
    BAS_PUSH(s->a, &s->bindings, binding);
    return true;
  }
  const char *near = imp_binding_suggest(name);
  char hint[96] = "Names look like \"key:space\", \"mouse:left\", \"pad:south\" or \"pad:left_x-\".";
  if (near) snprintf(hint, sizeof(hint), "Did you mean \"%s\"?", near);
  note(s, SPFX_WARNING, action, hint, "there is no key or button called \"%.60s\"", name);
  return true;
}

static bool taken(const settings *s, const char *name) {
  for (int i = 0; i < s->actions.count; i++)
    if (!strcmp(s->strings.items + s->actions.items[i].name, name)) return true;
  return false;
}

static bool add_action(settings *s, spfx_id id) {
  spfx_at at = {s->doc, id};
  char name[128] = "";
  if (!spfx_doc_get_string(s->store, at, "name", name, sizeof(name)) || !name[0]) {
    note(s, SPFX_WARNING, id, "Give it a short name.", "an action has no usable name, and it is left out");
    return true;
  }
  if (taken(s, name)) {
    note(s, SPFX_WARNING, id, "Give every action its own name.",
         "a second action is called \"%s\", and it is left out", name);
    return true;
  }
  if (s->actions.count == (int)SPFX_SETTINGS_MAX_ACTIONS) {
    note(s, SPFX_ERROR, id, NULL, "there are more than %u actions", SPFX_SETTINGS_MAX_ACTIONS);
    return false;
  }
  spfx_settings_action action = {.name = add_string(s, name), .first_binding = (uint32_t)s->bindings.count};
  const char *text = spfx_doc_get(s->store, at, "keys");
  bool good = true;
  toml_result_t parsed;
  toml_datum_t value;
  if (text && imp_value_parse(text, &parsed, &value)) {
    bool listed = value.type == TOML_ARRAY;
    for (int i = 0; good && listed && i < value.u.arr.size; i++) {
      if (value.u.arr.elem[i].type == TOML_STRING)
        good = add_binding(s, id, value.u.arr.elem[i].u.s);
      else
        listed = false;
    }
    if (!listed)
      note(s, SPFX_WARNING, id, NULL, "\"keys\" of \"%s\" must be a list of names such as \"key:space\"",
           name);
    toml_free(parsed);
  }
  action.binding_count = (uint32_t)s->bindings.count - action.first_binding;
  BAS_PUSH(s->a, &s->actions, action);
  return good;
}

static bool add_actions(settings *s) {
  spfx_at top = {.doc = s->doc};
  size_t count = spfx_doc_children(s->store, top, NULL, 0);
  if (!count) return true;
  spfx_id *ids = BAS_NEW_ARRAY(s->a, spfx_id, count);
  spfx_doc_children(s->store, top, ids, count);
  bool good = true;
  for (size_t i = 0; good && i < count; i++) {
    const char *kind = spfx_doc_kind(s->store, (spfx_at){s->doc, ids[i]});
    if (kind && !strcmp(kind, "action")) good = add_action(s, ids[i]);
  }
  BAS_FREE_ARRAY(s->a, ids, count);
  return good;
}

static void read_header(settings *s, spfx_settings_payload *out) {
  spfx_at top = {.doc = s->doc};
  char name[256] = "";
  if (spfx_doc_get_string(s->store, top, "name", name, sizeof(name))) out->name = add_string(s, name);
  double size[2], number;
  if (read_numbers(s, "window.size", 1, 16384, true, 2, size)) {
    out->window_width = (uint32_t)size[0];
    out->window_height = (uint32_t)size[1];
  }
  if (read_numbers(s, "world.tick_rate", 1, 1000, true, 1, &number)) out->tick_rate = (uint32_t)number;
  if (read_numbers(s, "world.pixels_per_unit", 0.001, 100000, false, 1, &number))
    out->pixels_per_unit = (float)number;
  if (!spfx_doc_get(s->store, top, "start_scene")) return;
  spfx_ref scene;
  if (spfx_doc_get_ref(s->store, top, "start_scene", &scene) && scene.asset.value && !scene.depth &&
      !scene.part[0])
    out->start_scene = scene.asset;
  else
    note(s, SPFX_WARNING, (spfx_id){0}, "Choose a scene of this project.", "\"start_scene\" names no scene");
}

bool imp_settings_cook(const spfx_store *store, spfx_id doc, const char *path, spfx_allocator a,
                       spfx_diag_sink diag, spfx_bytes *out) {
  settings s = {.store = store, .doc = doc, .path = path, .a = bas_allocator_or_default(a), .diag = diag};
  spfx_settings_payload head = {
      .window_width = 1280, .window_height = 720, .tick_rate = 60, .pixels_per_unit = 100};
  *out = (spfx_bytes){0};
  BAS_PUSH(s.a, &s.strings, 0); // Offset 0 is the empty string.
  read_header(&s, &head);
  bool good = add_actions(&s);
  if (good) {
    size_t actions = (size_t)s.actions.count * sizeof(spfx_settings_action);
    size_t bindings = (size_t)s.bindings.count * sizeof(spfx_settings_binding);
    head.action_count = (uint32_t)s.actions.count;
    head.actions_offset = sizeof(head);
    head.binding_count = (uint32_t)s.bindings.count;
    head.bindings_offset = head.actions_offset + (uint32_t)actions;
    head.strings_size = (uint32_t)s.strings.count;
    head.strings_offset = head.bindings_offset + (uint32_t)bindings;
    size_t size = head.strings_offset + head.strings_size;
    uint8_t *payload = bas_alloc(s.a, size);
    memcpy(payload, &head, sizeof(head));
    if (actions) memcpy(payload + head.actions_offset, s.actions.items, actions);
    if (bindings) memcpy(payload + head.bindings_offset, s.bindings.items, bindings);
    memcpy(payload + head.strings_offset, s.strings.items, head.strings_size);
    *out = (spfx_bytes){payload, size};
  }
  BAS_ARRAY_FREE(s.a, &s.actions);
  BAS_ARRAY_FREE(s.a, &s.bindings);
  BAS_ARRAY_FREE(s.a, &s.strings);
  return good;
}

static bool cook_settings(spfx_import *io, void *user) {
  (void)user;
  const spfx_store *store = NULL;
  spfx_id doc = {0};
  if (!spfx_import_document(io, &store, &doc)) return false;
  spfx_bytes payload;
  if (!imp_settings_cook(store, doc, spfx_import_path(io), (spfx_allocator){0}, imp_import_sink(io),
                         &payload))
    return false;
  bool sent = spfx_import_emit(io, NULL, SPFX_BLOB_SETTINGS, SPFX_SETTINGS_LAYOUT, payload.ptr, payload.len);
  bas_free(bas_allocator_or_default((spfx_allocator){0}), (void *)(uintptr_t)payload.ptr, payload.len);
  return sent;
}

const spfx_importer imp_settings_importer = {
    .name = "settings", .version = 1, .document_type = "project", .cook = cook_settings};
