// The environment: the current text and declared fields of every script, and the names they can use.
#include "script/shim.h"

#include "script/script.h"

static void ignore(void *user, const spfx_diag *diag) {
  (void)user;
  (void)diag;
}

spfx_script_env *spfx_script_env_create(const spfx_script_env_desc *desc) {
  if (!desc || !desc->registry) return NULL;
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  spfx_script_env *env = BAS_NEW(a, spfx_script_env);
  env->allocator = a;
  env->diag = desc->diag;
  env->registry = desc->registry;
  env->metas = desc->metas;
  env->meta_count = desc->metas ? desc->meta_count : 0;
  env->find = desc->find;
  env->user = desc->user;
  return env;
}

static void free_file(spfx_script_env *env, sct_file *file) {
  bas_arena_free(&file->arena);
  BAS_DELETE(env->allocator, file);
}

void spfx_script_env_destroy(spfx_script_env *env) {
  if (!env) return;
  for (int i = 0; i < env->files.count; i++) free_file(env, env->files.items[i]);
  BAS_ARRAY_FREE(env->allocator, &env->files);
  sct_checker_destroy(env->checker);
  BAS_DELETE(env->allocator, env);
}

// ---- Files ----

// Where a script is in the list, or where it belongs.
static int file_index(const spfx_script_env *env, spfx_id script) {
  int low = 0, high = env->files.count;
  while (low < high) {
    int middle = (low + high) / 2;
    if (env->files.items[middle]->source.id.value < script.value)
      low = middle + 1;
    else
      high = middle;
  }
  return low;
}

const sct_file *sct_env_file(const spfx_script_env *env, spfx_id script) {
  int i = file_index(env, script);
  return i < env->files.count && env->files.items[i]->source.id.value == script.value ? env->files.items[i]
                                                                                      : NULL;
}

sct_names sct_env_names(const spfx_script_env *env, bas_arena *arena) {
  sct_names names = {.find = env->find, .user = env->user};
  names.components = sct_components(env->registry, arena, &names.component_count);
  return names;
}

static bool refuse_file(spfx_script_env *env, spfx_id script, const char *path, const char *message) {
  bas_report(env->diag,
             (spfx_diag){.severity = SPFX_ERROR, .code = "script.unreadable", .path = path, .asset = script},
             "%s", message);
  return false;
}

bool spfx_script_env_set_file(spfx_script_env *env, spfx_id script, const char *path, const char *source,
                              size_t size) {
  int i = file_index(env, script);
  bool known = i < env->files.count && env->files.items[i]->source.id.value == script.value;
  if (!source) {
    if (!known) return true;
    free_file(env, env->files.items[i]);
    env->files.count--;
    memmove(&env->files.items[i], &env->files.items[i + 1],
            (size_t)(env->files.count - i) * sizeof(env->files.items[0]));
    return true;
  }
  if (!script.value || !path || !path[0] || !bas_utf8_valid(bas_str(path)))
    return refuse_file(env, script, NULL, "A script needs an ID and a path.");
  if (size > SCT_MAX_SOURCE) return refuse_file(env, script, path, "This script is too large.");

  sct_file *file = BAS_NEW(env->allocator, sct_file);
  bas_arena_init(&file->arena, env->allocator, 4096);
  file->source = (sct_source){script,
                              bas_arena_strdup(&file->arena, bas_str(path)),
                              {bas_arena_strdup(&file->arena, (spfx_str){source, size}), size}};
  // The old file goes only now, so its own text and path may be given again.
  if (known) {
    free_file(env, env->files.items[i]);
  } else {
    BAS_RESERVE(env->allocator, &env->files, env->files.count + 1);
    memmove(&env->files.items[i + 1], &env->files.items[i],
            (size_t)(env->files.count - i) * sizeof(env->files.items[0]));
    env->files.count++;
  }
  env->files.items[i] = file;

  // Problems are reported by whoever compiles or checks the file, not on every keystroke.
  // Component names aren't checked here: the module that declares one may still be loading.
  const sct_names names = {.find = env->find, .user = env->user};
  file->declared =
      sct_declare(&file->source, &names, &file->arena, (spfx_diag_sink){ignore, NULL}, &file->declaration);
  return true;
}

const spfx_script_declaration *spfx_script_declared(const spfx_script_env *env, spfx_id script) {
  const sct_file *file = sct_env_file(env, script);
  return file ? &file->declaration : NULL;
}

// ---- What is made from them ----

static const sct_file *known_file(const spfx_script_env *env, spfx_id script) {
  const sct_file *file = sct_env_file(env, script);
  if (!file)
    bas_report(env->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "script.unknown",
                           .hint = "Give its text to the environment first.",
                           .asset = script},
               "There's no script with this ID.");
  return file;
}

static spfx_bytes build(const spfx_script_env *env, const sct_file *file, spfx_diag_sink diag, bool strip) {
  bas_arena scratch;
  bas_arena_init(&scratch, env->allocator, 0);
  spfx_bytes payload = sct_build_payload(&(sct_build){.source = file->source,
                                                      .names = sct_env_names(env, &scratch),
                                                      .allocator = env->allocator,
                                                      .diag = diag,
                                                      .strip = strip});
  bas_arena_free(&scratch);
  return payload;
}

spfx_bytes spfx_script_compile(spfx_script_env *env, spfx_id script, bool strip) {
  const sct_file *file = known_file(env, script);
  return file ? build(env, file, env->diag, strip) : (spfx_bytes){0};
}

void spfx_script_free(spfx_script_env *env, spfx_bytes data) {
  bas_free(env->allocator, (void *)data.ptr, data.len);
}

spfx_bytes spfx_script_definitions(spfx_script_env *env) {
  bas_arena scratch;
  bas_arena_init(&scratch, env->allocator, 0);
  spfx_str text = sct_definitions(env->registry, env->metas, env->meta_count, &scratch);
  void *copy = bas_alloc(env->allocator, text.len);
  memcpy(copy, text.ptr, text.len);
  bas_arena_free(&scratch);
  return (spfx_bytes){copy, text.len};
}

size_t spfx_script_check(spfx_script_env *env, spfx_id script) {
  const sct_file *file = known_file(env, script);
  if (!file) return 1;
  // Making a checker takes longer than checking a file, so it's kept until the definitions change.
  bas_arena scratch;
  bas_arena_init(&scratch, env->allocator, 0);
  spfx_str definitions = sct_definitions(env->registry, env->metas, env->meta_count, &scratch);
  uint64_t key = bas_hash_str(definitions);
  if (!env->checker || env->checker_key != key) {
    sct_checker_destroy(env->checker);
    env->checker = sct_checker_create(definitions, env->diag);
    env->checker_key = key;
  }
  bas_arena_free(&scratch);
  if (!env->checker) return 1;
  sct_check_callbacks(&file->source, env->diag);
  return sct_checker_run(env->checker, &file->source, env->diag);
}

// ---- Names ----

bool sct_good_name(const char *name) {
  if (name[0] < 'a' || name[0] > 'z') return false;
  size_t i = 0;
  for (; name[i]; i++)
    if (i >= SPFX_SCRIPT_MAX_NAME ||
        !((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '_'))
      return false;
  return true;
}

enum { NEAREST_MAX = 40 }; // Longer names aren't compared.

// How many letters have to be added, removed, changed or swapped with their neighbour.
static int distance(const char *a, int a_len, const char *b, int b_len) {
  int rows[3][NEAREST_MAX + 1];
  for (int k = 0; k <= b_len; k++) rows[0][k] = k;
  for (int i = 1; i <= a_len; i++) {
    int *row = rows[i % 3], *above = rows[(i + 2) % 3], *before = rows[(i + 1) % 3];
    row[0] = i;
    for (int k = 1; k <= b_len; k++) {
      int best = above[k - 1] + (a[i - 1] != b[k - 1]);
      best = BAS_MIN(best, above[k] + 1);
      best = BAS_MIN(best, row[k - 1] + 1);
      if (i > 1 && k > 1 && a[i - 1] == b[k - 2] && a[i - 2] == b[k - 1])
        best = BAS_MIN(best, before[k - 2] + 1);
      row[k] = best;
    }
  }
  return rows[a_len % 3][b_len];
}

const char *sct_nearest(const char *name, const char *const *candidates, size_t count) {
  size_t length = strlen(name);
  if (!length || length > NEAREST_MAX) return NULL;
  int best = length < 4 ? 2 : length < 8 ? 3 : 4; // One more than what still counts as a slip.
  const char *nearest = NULL;
  for (size_t i = 0; i < count; i++) {
    size_t other = strlen(candidates[i]);
    if (!other || other > NEAREST_MAX) continue;
    int d = distance(name, (int)length, candidates[i], (int)other);
    if (d < best) best = d, nearest = candidates[i];
  }
  return nearest;
}
