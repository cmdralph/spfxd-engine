// The words of a sheet: triggers, conditions and actions, built in or made from the schema's functions.
#include "sheet/sheet.h"

// ---- Built in ----

static const char *const comparisons[] = {"==", "~=", "<", "<=", ">", ">=", NULL};

#define EXPRESSION(key) {.name = key, .kind = SPFX_SHEET_EXPRESSION}
#define OPTIONAL(key)   {.name = key, .kind = SPFX_SHEET_EXPRESSION, .optional = true}
#define TARGET(key)     {.name = key, .kind = SPFX_SHEET_TARGET}
#define NAME(key)       {.name = key, .kind = SPFX_SHEET_NAME}

static const spfx_sheet_param every_params[] = {EXPRESSION("seconds")};
static const spfx_sheet_param compare_params[] = {
    EXPRESSION("left"),
    {.name = "is", .kind = SPFX_SHEET_CHOICE, .choices = comparisons},
    EXPRESSION("right")};
static const spfx_sheet_param value_params[] = {EXPRESSION("value")};
static const spfx_sheet_param action_params[] = {NAME("action")};
static const spfx_sheet_param has_params[] = {OPTIONAL("of"), NAME("name")};
static const spfx_sheet_param set_params[] = {TARGET("target"), EXPRESSION("value")};
static const spfx_sheet_param toggle_params[] = {TARGET("target")};
static const spfx_sheet_param destroy_params[] = {OPTIONAL("target")};
static const spfx_sheet_param wait_params[] = {OPTIONAL("seconds")};
static const spfx_sheet_param stop_params[] = {NAME("row")};
static const spfx_sheet_param log_params[] = {{.name = "text", .kind = SPFX_SHEET_TEXT}};
static const spfx_sheet_param script_params[] = {EXPRESSION("call")};

#define NONE         NULL, 0
#define PARAMS(list) list, (size_t)BAS_COUNT(list)
#define WHEN(id, op_name, phrase, ...)                                                                       \
  {.verb = {op_name, SPFX_SHEET_TRIGGER, phrase, "When", __VA_ARGS__}, .op = SHT_OP_##id}
#define IF(id, op_name, phrase, group, ...)                                                                  \
  {.verb = {op_name, SPFX_SHEET_CONDITION, phrase, group, __VA_ARGS__}, .op = SHT_OP_##id}
#define DO(id, op_name, phrase, group, ...)                                                                  \
  {.verb = {op_name, SPFX_SHEET_ACTION, phrase, group, __VA_ARGS__}, .op = SHT_OP_##id}

// In the order of the editor's menus. Functions of entities join the group "Things", others come last.
static const sht_verb built_in[] = {
    WHEN(ALWAYS, "", "Always", NONE),
    WHEN(START, "start", "When this starts", NONE),
    WHEN(EVERY, "every", "Every {seconds} seconds", PARAMS(every_params)),
    WHEN(ELSE, "else", "Otherwise", NONE),

    IF(COMPARE, "compare", "{left} {is} {right}", "Values", PARAMS(compare_params)),
    IF(TEST, "test", "{value} is true", "Values", PARAMS(value_params)),
    IF(PRESSED, "input_pressed", "{action} was just pressed", "Input", PARAMS(action_params)),
    IF(HELD, "input_held", "{action} is held", "Input", PARAMS(action_params)),
    IF(RELEASED, "input_released", "{action} was just released", "Input", PARAMS(action_params)),
    IF(HAS, "has", "{of} has {name}", "Things", PARAMS(has_params)),

    DO(DESTROY, "destroy", "Destroy {target}", "Things", PARAMS(destroy_params)),
    DO(SET, "set", "Set {target} to {value}", "Values", PARAMS(set_params)),
    DO(ADD, "add", "Add {value} to {target}", "Values", PARAMS(set_params)),
    DO(SUBTRACT, "subtract", "Subtract {value} from {target}", "Values", PARAMS(set_params)),
    DO(TOGGLE, "toggle", "Switch {target} on or off", "Values", PARAMS(toggle_params)),
    DO(WAIT, "wait", "Wait {seconds} seconds", "Time", PARAMS(wait_params)),
    DO(WAIT_UNTIL, "wait_until", "Wait until {value}", "Time", PARAMS(value_params)),
    DO(STOP, "stop", "Stop {row}", "Time", PARAMS(stop_params)),
    DO(LOG, "log", "Write {text} to the log", "Other", PARAMS(log_params)),
    DO(SCRIPT, "script", "Run {call}", "Other", PARAMS(script_params)),
};

// Words of the design that wait for other parts of the engine.
static const struct {
  spfx_sheet_role role;
  const char *word, *hint;
} later[] = {
    {SPFX_SHEET_TRIGGER, "touch",
     "Until then, set an entity variable to nearest(\"tag\", self.position, 1)."},
    {SPFX_SHEET_TRIGGER, "touch_end", NULL},
    {SPFX_SHEET_TRIGGER, "click", NULL},
    {SPFX_SHEET_TRIGGER, "becomes", "Until then, leave out `on`, and use `once` or a variable."},
    {SPFX_SHEET_TRIGGER, "function", NULL},
    {SPFX_SHEET_TRIGGER, "despawned", NULL},
    {SPFX_SHEET_CONDITION, "chance", "Until then, use `test` with a value such as math.random() < 0.3."},
    {SPFX_SHEET_CONDITION, "each", NULL},
    {SPFX_SHEET_CONDITION, "any", NULL},
    {SPFX_SHEET_CONDITION, "nearest",
     "Until then, set an entity variable to nearest(\"tag\", self.position)."},
    {SPFX_SHEET_CONDITION, "random", NULL},
    {SPFX_SHEET_CONDITION, "none", "Until then, compare count(\"tag\") with 0."},
    {SPFX_SHEET_CONDITION, "repeat", NULL},
    {SPFX_SHEET_CONDITION, "while", NULL},
    {SPFX_SHEET_ACTION, "spawn", NULL},
    {SPFX_SHEET_ACTION, "tween", "Until then, change the value a little in a row without `on`."},
    {SPFX_SHEET_ACTION, "send", NULL},
    {SPFX_SHEET_ACTION, "call", NULL},
    {SPFX_SHEET_ACTION, "return", NULL},
    {SPFX_SHEET_ACTION, "sound_play", NULL},
    {SPFX_SHEET_ACTION, "sound.play", NULL},
};

bool sht_later_word(spfx_sheet_role role, const char *word, const char **hint) {
  for (int i = 0; i < BAS_COUNT(later); i++)
    if (later[i].role == role && !strcmp(later[i].word, word)) {
      *hint = later[i].hint;
      return true;
    }
  return false;
}

// ---- From the schema ----

typedef struct sht_vocabulary {
  uint64_t key; // Hash of the functions it was made from.
  bas_arena arena;
  BAS_ARRAY(sht_verb) verbs;
  sht_fields fields; // Of the environment's files, for names.c.
} sht_vocabulary;

static uint64_t hash_text(uint64_t key, const char *text) {
  return bas_hash(text ? text : "", text ? strlen(text) + 1 : 0, key);
}

static uint64_t functions_key(const spfx_script_env *env) {
  uint64_t key = 1;
  const spfx_function_info *function;
  for (uint32_t i = 0; (function = spfx_registry_function(env->registry, i)); i++) {
    const spfx_item_meta *meta = sht_item_meta(env, function->name, true);
    key = hash_text(hash_text(key, function->name), meta ? meta->sheet : NULL);
    key = bas_hash(&function->result, sizeof(function->result), key);
    for (uint32_t p = 0; p < function->param_count; p++) {
      const spfx_field_info *param = &function->params[p];
      key = hash_text(hash_text(key, param->name), param->asset);
      key = bas_hash(&param->kind, sizeof(param->kind), key);
      for (uint32_t v = 0; v < param->value_count; v++) key = hash_text(key, param->values[v].name);
    }
  }
  return key;
}

static bool built_in_op(const char *op) {
  for (int i = 0; i < BAS_COUNT(built_in); i++)
    if (!strcmp(built_in[i].verb.op, op)) return true;
  return false;
}

// Whether a parameter can be a field of a condition or action.
static bool usable_param(const spfx_field_info *param) {
  static const char *const taken[] = {"op", "not", "parent", "prefab", "inside", "removed"};
  for (int i = 0; i < BAS_COUNT(taken); i++)
    if (!strcmp(taken[i], param->name)) return false;
  // Only images can be declared in a script so far.
  return sct_good_name(param->name) &&
         (param->kind != SPFX_KIND_ASSET || (param->asset && !strcmp(param->asset, "image")));
}

static spfx_sheet_param make_param(bas_arena *arena, const spfx_field_info *info) {
  spfx_sheet_param out = {.name = bas_arena_strdup(arena, bas_str(info->name))};
  if (info->kind == SPFX_KIND_STRING) out.kind = SPFX_SHEET_TEXT;
  if (info->kind == SPFX_KIND_ASSET) out.kind = SPFX_SHEET_ASSET;
  if (info->kind == SPFX_KIND_ENUM) {
    const char **choices = BAS_ARENA_ARRAY(arena, const char *, info->value_count + 1);
    for (uint32_t i = 0; i < info->value_count; i++)
      choices[i] = bas_arena_strdup(arena, bas_str(info->values[i].name));
    out.kind = SPFX_SHEET_CHOICE;
    out.choices = choices;
  }
  return out;
}

// "Shake camera {strength}, {seconds}" for a function without a phrase.
static const char *make_phrase(bas_arena *arena, const spfx_function_info *function) {
  char *phrase = bas_arena_strdup(arena, bas_str(function->name));
  for (char *c = phrase; *c; c++)
    if (*c == '_') *c = ' ';
  if (*phrase >= 'a' && *phrase <= 'z') *phrase = (char)(*phrase - 'a' + 'A');
  for (uint32_t i = 0; i < function->param_count; i++)
    phrase = bas_arena_printf(arena, "%s%s {%s}", phrase, i ? "," : "", function->params[i].name);
  return phrase;
}

static bool make_verb(const spfx_script_env *env, bas_arena *arena, const spfx_function_info *function,
                      sht_verb *out) {
  bool method;
  if (!sct_function_offered(function, &method) || built_in_op(function->name) ||
      function->param_count > SHT_MAX_PARAMS ||
      (function->result != SPFX_KIND_NONE && function->result != SPFX_KIND_BOOL))
    return false;
  spfx_sheet_param *params = BAS_ARENA_ARRAY(arena, spfx_sheet_param, function->param_count);
  spfx_kind *kinds = BAS_ARENA_ARRAY(arena, spfx_kind, function->param_count);
  for (uint32_t i = 0; i < function->param_count; i++) {
    if (!usable_param(&function->params[i])) return false;
    params[i] = make_param(arena, &function->params[i]);
    kinds[i] = function->params[i].kind;
  }
  if (method) params[0].optional = true; // It's this entity.
  const spfx_item_meta *meta = sht_item_meta(env, function->name, true);
  *out = (sht_verb){.verb = {.op = bas_arena_strdup(arena, bas_str(function->name)),
                             .phrase = meta && meta->sheet ? bas_arena_strdup(arena, bas_str(meta->sheet))
                                                           : make_phrase(arena, function),
                             .group = method ? "Things" : "Other",
                             .params = params,
                             .param_count = function->param_count},
                    .method = method,
                    .params = kinds};
  return true;
}

static void add_functions(spfx_script_env *env, sht_vocabulary *words, spfx_sheet_role role, bool methods) {
  const spfx_function_info *function;
  for (uint32_t i = 0; (function = spfx_registry_function(env->registry, i)); i++) {
    sht_verb verb;
    if (role == SPFX_SHEET_CONDITION && function->result != SPFX_KIND_BOOL) continue;
    if (!make_verb(env, &words->arena, function, &verb) || verb.method != methods) continue;
    verb.verb.role = role;
    BAS_PUSH(env->allocator, &words->verbs, verb);
  }
}

static sht_vocabulary *vocabulary(spfx_script_env *env) {
  uint64_t key = functions_key(env);
  if (env->vocabulary && env->vocabulary->key == key) return env->vocabulary;
  sht_vocabulary_free(env);
  sht_vocabulary *words = env->vocabulary = BAS_NEW(env->allocator, sht_vocabulary);
  words->key = key;
  bas_arena_init(&words->arena, env->allocator, 4096);
  for (int i = 0; i < BAS_COUNT(built_in); i++) {
    BAS_PUSH(env->allocator, &words->verbs, built_in[i]);
    spfx_sheet_role role = built_in[i].verb.role;
    bool last = i + 1 == BAS_COUNT(built_in) || built_in[i + 1].verb.role != role;
    if (!strcmp(built_in[i].verb.group, "Things")) add_functions(env, words, role, true);
    if (last && role != SPFX_SHEET_TRIGGER) add_functions(env, words, role, false);
  }
  return words;
}

void sht_vocabulary_free(spfx_script_env *env) {
  sht_vocabulary *words = env->vocabulary;
  if (!words) return;
  BAS_ARRAY_FREE(env->allocator, &words->verbs);
  sht_fields_free(&words->fields, env->allocator);
  bas_arena_free(&words->arena);
  BAS_DELETE(env->allocator, words);
  env->vocabulary = NULL;
}

sht_fields *sht_env_fields(spfx_script_env *env) {
  return &vocabulary(env)->fields;
}

const sht_verb *sht_find_verb(spfx_script_env *env, spfx_sheet_role role, const char *op) {
  const sht_vocabulary *words = vocabulary(env);
  for (int i = 0; i < words->verbs.count; i++) {
    const sht_verb *verb = &words->verbs.items[i];
    if (verb->verb.role == role && !strcmp(verb->verb.op, op)) return verb;
  }
  return NULL;
}

void sht_ops(spfx_script_env *env, spfx_sheet_role role, const sht_names *names, sht_name_list *out) {
  const sht_vocabulary *words = vocabulary(env);
  for (int i = 0; i < words->verbs.count; i++)
    if (words->verbs.items[i].verb.role == role) sht_name_list_add(names, out, words->verbs.items[i].verb.op);
}

size_t spfx_sheet_verbs(spfx_script_env *env, spfx_sheet_role role, const spfx_sheet_verb **out, size_t max) {
  const sht_vocabulary *words = vocabulary(env);
  size_t count = 0;
  for (int i = 0; i < words->verbs.count; i++) {
    if (words->verbs.items[i].verb.role != role) continue;
    if (count < max) out[count] = &words->verbs.items[i].verb;
    count++;
  }
  return count;
}
