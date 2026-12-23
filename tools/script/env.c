// The environment: the current text and declared fields of every script, and the names they can use.
#include "script/deep.h"
#include "script/script.h"
#include "sheet/sheet.h"

// ---- The program's callbacks ----

// Luau is read on a thread of the tools' own (deep.c), and the program's functions must still be called on
// the program's thread: a window or anything else tied to it would break. So a call into the environment does
// its work on a second thread and waits here. What the work reports is kept until it is over, so a report
// function may ask the environment for anything, also for what was being worked on. Looking for a path can't
// wait, so that is done in between.
typedef struct env_call {
  SDL_Semaphore *asked, *answered;
  const char *path; // To be found. NULL: the work is over.
  spfx_id found;
  bas_arena said; // The texts of the reports.
  BAS_ARRAY(spfx_diag) reports;
  spfx_allocator allocator;
  void (*work)(void *user);
  void *user;
} env_call;

// What the environment holds in place of the program's callbacks.
typedef struct env_relay {
  spfx_diag_sink diag;
  spfx_id (*find)(void *user, const char *path);
  void *user;
  env_call *call; // Whose work is being done now. NULL: none, so callbacks are run where they are made.
  bool finding;   // The program is looking for a path, and the work in the middle of a file.
} env_relay;

static const char *kept(env_call *call, const char *text) {
  return text ? bas_arena_strdup(&call->said, bas_str(text)) : NULL;
}

static void relay_report(void *user, const spfx_diag *diag) {
  const env_relay *relay = user;
  env_call *call = relay->call;
  if (!call) {
    bas_report(relay->diag, *diag, "%s", diag->message);
    return;
  }
  spfx_diag copy = *diag;
  copy.code = kept(call, diag->code);
  copy.message = kept(call, diag->message);
  copy.hint = kept(call, diag->hint);
  copy.path = kept(call, diag->path);
  BAS_PUSH(call->allocator, &call->reports, copy);
}

static spfx_id relay_find(void *user, const char *path) {
  const env_relay *relay = user;
  env_call *call = relay->call;
  if (!call) return relay->find(relay->user, path);
  call->path = path;
  SDL_SignalSemaphore(call->asked);
  SDL_WaitSemaphore(call->answered);
  return call->found;
}

static int SDLCALL work_apart(void *data) {
  env_call *call = data;
  call->work(call->user);
  call->path = NULL;
  SDL_SignalSemaphore(call->asked);
  return 0;
}

bool sct_env_serve(const spfx_script_env *env, void (*work)(void *user), void *user) {
  env_relay *relay = env->diag.user;
  if (relay->call) { // Part of other work, whose callbacks are answered already.
    work(user);
    return true;
  }
  env_call call = {.asked = SDL_CreateSemaphore(0),
                   .answered = SDL_CreateSemaphore(0),
                   .allocator = env->allocator,
                   .work = work,
                   .user = user};
  bas_arena_init(&call.said, env->allocator, 0);
  relay->call = &call; // Before the thread starts, which then sees it.
  SDL_Thread *thread =
      call.asked && call.answered ? sct_deep_thread(work_apart, "spfx script caller", &call) : NULL;
  while (thread) {
    SDL_WaitSemaphore(call.asked);
    if (!call.path) break;
    relay->call = NULL; // What the program calls meanwhile is work of its own.
    bool nested = relay->finding;
    relay->finding = true;
    call.found = relay->find(relay->user, call.path);
    relay->finding = nested;
    relay->call = &call;
    SDL_SignalSemaphore(call.answered);
  }
  if (thread) SDL_WaitThread(thread, NULL);
  SDL_DestroySemaphore(call.asked);
  SDL_DestroySemaphore(call.answered);
  relay->call = NULL; // From here on a callback may start other work.
  for (int i = 0; i < call.reports.count; i++) {
    const spfx_diag *report = &call.reports.items[i];
    bas_report(relay->diag, *report, "%s", report->message);
  }
  BAS_ARRAY_FREE(call.allocator, &call.reports);
  bas_arena_free(&call.said);
  return thread != NULL;
}

void sct_report_no_thread(spfx_diag_sink diag, spfx_id script, const char *path) {
  bas_report(diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "script.no-thread",
                         .hint = "Close other programs and try again.",
                         .path = path,
                         .asset = script},
             "The script can't be read, because the system has no thread left.");
}

static void ignore(void *user, const spfx_diag *diag) {
  (void)user;
  (void)diag;
}

spfx_script_env *spfx_script_env_create(const spfx_script_env_desc *desc) {
  if (!desc || !desc->registry) return NULL;
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  spfx_script_env *env = BAS_NEW(a, spfx_script_env);
  env->allocator = a;
  env_relay *relay = BAS_NEW(a, env_relay);
  *relay = (env_relay){.diag = desc->diag, .find = desc->find, .user = desc->user};
  env->diag = (spfx_diag_sink){relay_report, relay};
  env->registry = desc->registry;
  env->metas = desc->metas;
  env->meta_count = desc->metas ? desc->meta_count : 0;
  env->find = desc->find ? relay_find : NULL;
  env->user = relay;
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
  sht_vocabulary_free(env);
  env_relay *relay = env->diag.user;
  BAS_DELETE(env->allocator, relay);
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

typedef struct declare_job {
  const spfx_script_env *env;
  sct_file *file;
} declare_job;

static void declare(void *user) {
  const declare_job *job = user;
  sct_file *file = job->file;
  // Problems are reported by whoever compiles or checks the file, not on every keystroke.
  // Component names aren't checked here: the module that declares one may still be loading.
  const sct_names names = {.find = job->env->find, .user = job->env->user};
  file->declared =
      sct_declare(&file->source, &names, &file->arena, (spfx_diag_sink){ignore, NULL}, &file->declaration);
}

bool spfx_script_env_set_file(spfx_script_env *env, spfx_id script, const char *path, const char *source,
                              size_t size) {
  if (((const env_relay *)env->diag.user)->finding)
    return refuse_file(env, script, path,
                       "A script can't be changed while a path in one is being looked up.");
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

  declare_job job = {env, file};
  sct_env_serve(env, declare, &job); // Without a thread, whoever compiles or checks the file says so.
  return true;
}

void sct_env_set_lines(spfx_script_env *env, spfx_id script, const sct_line *lines, size_t count) {
  int i = file_index(env, script);
  if (!count || i == env->files.count || env->files.items[i]->source.id.value != script.value) return;
  sct_file *file = env->files.items[i];
  sct_line *copy = BAS_ARENA_ARRAY(&file->arena, sct_line, count);
  for (size_t k = 0; k < count; k++) {
    copy[k] = lines[k];
    if (lines[k].label) copy[k].label = bas_arena_strdup(&file->arena, bas_str(lines[k].label));
  }
  file->lines = copy;
  file->line_count = count;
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

typedef struct compile_job {
  const spfx_script_env *env;
  const sct_file *file;
  bool strip;
  spfx_bytes payload;
} compile_job;

static void compile(void *user) {
  compile_job *job = user;
  job->payload = build(job->env, job->file, job->env->diag, job->strip);
}

spfx_bytes spfx_script_compile(spfx_script_env *env, spfx_id script, bool strip) {
  compile_job job = {env, known_file(env, script), strip, {0}};
  if (job.file && !sct_env_serve(env, compile, &job))
    sct_report_no_thread(env->diag, script, job.file->source.path);
  return job.payload;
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

typedef struct sheet_sink {
  const sct_file *file;
  spfx_diag_sink next;
} sheet_sink;

// Nobody sees the code made from a sheet, so a problem in it names the row instead of the line.
static void report_row(void *user, const spfx_diag *diag) {
  const sheet_sink *sheet = user;
  spfx_diag row = *diag;
  row.line = row.column = 0;
  const char *label = NULL;
  if (diag->line > 0 && (size_t)diag->line <= sheet->file->line_count) {
    const sct_line *line = &sheet->file->lines[diag->line - 1];
    row.object = line->block.value ? line->block : line->row;
    label = line->label;
  }
  bas_report(sheet->next, row, "%s%s%s", label ? label : "", label ? ": " : "", diag->message);
}

typedef struct check_job {
  spfx_script_env *env;
  const sct_file *file;
  size_t errors;
} check_job;

static void check(void *user) {
  check_job *job = user;
  spfx_script_env *env = job->env;
  const sct_file *file = job->file;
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
  if (!env->checker) return;
  sheet_sink sheet = {file, env->diag};
  spfx_diag_sink diag = file->lines ? (spfx_diag_sink){report_row, &sheet} : env->diag;
  if (sct_check_callbacks(&file->source, diag))
    job->errors = sct_checker_run(env->checker, &file->source, diag);
}

size_t spfx_script_check(spfx_script_env *env, spfx_id script) {
  check_job job = {env, known_file(env, script), 1};
  if (job.file && !sct_env_serve(env, check, &job))
    sct_report_no_thread(env->diag, script, job.file->source.path);
  return job.errors;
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
