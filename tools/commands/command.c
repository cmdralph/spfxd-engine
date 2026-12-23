// The registry, and everything between a command line and a command's run function.
#include "commands/cmd.h"
#include "os/os.h"
#include "project/project.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

bool cmd_fail(const spfx_store *store, const char *code, const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  doc_store_report(store, SPFX_ERROR, code, (spfx_at){0}, hint, "%s", message);
  return false;
}

int cmd_param_count(const spfx_command *command) {
  int count = 0;
  while (count < SPFX_COMMAND_PARAMS && command->params[count].name) count++;
  return count;
}

const char *cmd_usage(bas_arena *arena, const spfx_command *command) {
  const char *usage = bas_arena_printf(arena, "spfx %s", command->name);
  for (int i = 0; i < cmd_param_count(command); i++) {
    const spfx_param *param = &command->params[i];
    usage = bas_arena_printf(arena, param->optional ? "%s [%s]" : "%s <%s>", usage, param->name);
  }
  return usage;
}

// ---- The registry ----

spfx_commands *spfx_commands_create(spfx_allocator allocator) {
  allocator = bas_allocator_or_default(allocator);
  spfx_commands *commands = allocator.fn(allocator.user, NULL, 0, sizeof(*commands));
  if (!commands) return NULL;
  *commands = (spfx_commands){.allocator = allocator};
  for (int i = 0; i < cmd_document_command_count; i++) spfx_commands_add(commands, cmd_document_commands[i]);
  for (int i = 0; i < cmd_build_command_count; i++) spfx_commands_add(commands, cmd_build_commands[i]);
  return commands;
}

void spfx_commands_destroy(spfx_commands *commands) {
  if (!commands) return;
  spfx_allocator a = commands->allocator;
  BAS_ARRAY_FREE(a, &commands->items);
  BAS_DELETE(a, commands);
}

// Where a name is, or where it would go.
static int place_of(const spfx_commands *commands, const char *name) {
  int low = 0, high = commands->items.count;
  while (low < high) {
    int middle = low + (high - low) / 2;
    if (strcmp(commands->items.items[middle]->name, name) < 0)
      low = middle + 1;
    else
      high = middle;
  }
  return low;
}

const spfx_command *spfx_commands_find(const spfx_commands *commands, const char *name) {
  if (!name) return NULL;
  int at = place_of(commands, name);
  if (at == commands->items.count || strcmp(commands->items.items[at]->name, name) != 0) return NULL;
  return commands->items.items[at];
}

bool spfx_commands_add(spfx_commands *commands, const spfx_command *command) {
  if (!command || !command->name || !*command->name || !command->run || !command->example) return false;
  if (spfx_commands_find(commands, command->name)) return false;
  int at = place_of(commands, command->name);
  BAS_PUSH(commands->allocator, &commands->items, command);
  memmove(&commands->items.items[at + 1], &commands->items.items[at],
          sizeof(command) * (size_t)(commands->items.count - 1 - at));
  commands->items.items[at] = command;
  return true;
}

size_t spfx_commands_count(const spfx_commands *commands) {
  return (size_t)commands->items.count;
}

const spfx_command *spfx_commands_at(const spfx_commands *commands, size_t index) {
  return index < (size_t)commands->items.count ? commands->items.items[index] : NULL;
}

// ---- Which word is which argument ----

static bool usage_failure(spfx_call *call, const char *format, ...) SPFX_PRINTF(2, 3);
static bool usage_failure(spfx_call *call, const char *format, ...) {
  va_list args;
  va_start(args, format);
  const char *problem = bas_arena_vprintf(&call->arena, format, args);
  va_end(args);
  const char *hint = bas_arena_printf(&call->arena, "Usage: %s", cmd_usage(&call->arena, call->command));
  return cmd_fail(call->store, "command.usage", hint, "%s", problem);
}

// The parameter a "name=value" word is for, or -1 if it is an ordinary word.
static int named(const spfx_command *command, const char *word, const char **value) {
  const char *equals = strchr(word, '=');
  if (!equals) return -1;
  size_t length = (size_t)(equals - word);
  for (int i = 0; i < cmd_param_count(command); i++) {
    const char *name = command->params[i].name;
    if (strlen(name) != length || memcmp(name, word, length) != 0) continue;
    *value = equals + 1;
    return i;
  }
  return -1;
}

// Whether the editor's focus or selection can stand in for an argument.
static bool can_default(const spfx_call *call, spfx_param_type type) {
  const spfx_command_context *context = call->context;
  if (type == SPFX_PARAM_DOC) return context->focus.value != 0;
  return type == SPFX_PARAM_OBJECT && context->focus.value && context->selection_count;
}

static bool bind(spfx_call *call, int argc, const char *const *argv) {
  const spfx_command *command = call->command;
  int count = cmd_param_count(command), words = 0;
  const char **word = BAS_ARENA_ARRAY(&call->arena, const char *, argc + 1);
  for (int i = 0; i < argc; i++) {
    const char *value;
    int param = named(command, argv[i], &value);
    if (param < 0) {
      word[words++] = argv[i];
      continue;
    }
    if (call->text[param]) return usage_failure(call, "%s is given twice.", command->params[param].name);
    call->text[param] = value;
  }

  // With fewer words than required arguments, the document and then the object are the ones left out.
  bool skipped[SPFX_COMMAND_PARAMS] = {false};
  int required = 0;
  for (int i = 0; i < count; i++) required += !call->text[i] && !command->params[i].optional;
  int short_by = required - words;
  const spfx_param_type defaultable[] = {SPFX_PARAM_DOC, SPFX_PARAM_OBJECT};
  for (int t = 0; t < BAS_COUNT(defaultable); t++) {
    for (int i = 0; i < count && short_by > 0; i++) {
      const spfx_param *param = &command->params[i];
      if (call->text[i] || param->optional || param->type != defaultable[t]) continue;
      if (!can_default(call, param->type)) continue;
      skipped[i] = true;
      short_by--, required--;
    }
  }

  int next = 0;
  for (int i = 0; i < count; i++) {
    if (call->text[i] || skipped[i]) continue;
    bool optional = command->params[i].optional;
    if (!optional) required--;
    if (next < words && (!optional || words - next > required)) call->text[i] = word[next++];
  }
  if (next < words) {
    return usage_failure(call, "%s doesn't take \"%s\". Put quotes around an argument that holds spaces.",
                         command->name, word[next]);
  }
  for (int i = 0; i < count; i++) {
    const spfx_param *param = &command->params[i];
    if (call->text[i] || param->optional) continue;
    if (!can_default(call, param->type))
      return usage_failure(call, "%s needs <%s>.", command->name, param->name);
    if (param->type == SPFX_PARAM_DOC)
      call->id[i] = call->context->focus;
    else
      call->selected = true;
  }
  return true;
}

// ---- What an argument names ----

// Paths are written with forward slashes, and Windows people type the other kind.
static const char *project_path(spfx_call *call, const char *text) {
  char *path = bas_arena_strdup(&call->arena, bas_str(text));
  for (char *c = path; *c; c++)
    if (*c == '\\') *c = '/';
  while (path[0] == '.' && path[1] == '/') path += 2;
  return path;
}

spfx_id cmd_find_asset(spfx_call *call, const char *text) {
  spfx_project *project = call->context->project;
  spfx_ref ref;
  if (*text == '@') {
    if (!spfx_ref_parse(text, &ref)) return (spfx_id){0};
    if (spfx_store_state(call->store, ref.asset) != SPFX_DOC_NONE) return ref.asset;
    spfx_asset_info info;
    if (!project || !spfx_project_asset(project, ref.asset, &info) || info.missing) return (spfx_id){0};
    spfx_project_find(project, info.path);
    return ref.asset;
  }
  const char *path = project_path(call, text);
  if (project) {
    spfx_id found = spfx_project_find(project, path);
    if (found.value) return found;
  }
  // A document made but not saved yet is no file.
  char normal[TLS_PATH_MAX + 1];
  if (!tls_path_normalise(bas_str(path), normal)) path = normal;
  size_t count = spfx_store_documents(call->store, NULL, 0);
  spfx_id *documents = BAS_ARENA_ARRAY(&call->arena, spfx_id, count);
  spfx_store_documents(call->store, documents, count);
  for (size_t i = 0; i < count; i++)
    if (strcmp(spfx_store_path(call->store, documents[i]), path) == 0) return documents[i];
  return (spfx_id){0};
}

// The document object arguments are looked up in: the command's own, else the focused one.
static spfx_id home_document(const spfx_call *call) {
  for (int i = 0; i < cmd_param_count(call->command); i++)
    if (call->command->params[i].type == SPFX_PARAM_DOC && call->id[i].value) return call->id[i];
  return call->context->focus;
}

static bool read_number(spfx_call *call, int i) {
  const spfx_param *param = &call->command->params[i];
  const char *text = call->text[i];
  if (param->type == SPFX_PARAM_BOOL) {
    bool yes = strcmp(text, "true") == 0 || strcmp(text, "yes") == 0 || strcmp(text, "1") == 0;
    bool no = strcmp(text, "false") == 0 || strcmp(text, "no") == 0 || strcmp(text, "0") == 0;
    call->number[i] = yes;
    return yes || no || usage_failure(call, "%s must be true or false, not \"%s\".", param->name, text);
  }
  char *end;
  double value = param->type == SPFX_PARAM_INT ? (double)strtoll(text, &end, 10) : strtod(text, &end);
  if (end == text || *end || !isfinite(value)) {
    return usage_failure(call, "%s must be a %snumber, not \"%s\".", param->name,
                         param->type == SPFX_PARAM_INT ? "whole " : "", text);
  }
  call->number[i] = value;
  return true;
}

static bool resolve(spfx_call *call) {
  const spfx_command *command = call->command;
  int count = cmd_param_count(command);
  for (int i = 0; i < count; i++) {
    spfx_param_type type = command->params[i].type;
    const char *text = call->text[i];
    if (!text || (type != SPFX_PARAM_DOC && type != SPFX_PARAM_ASSET)) continue;
    call->id[i] = cmd_find_asset(call, text);
    if (!call->id[i].value) {
      return cmd_fail(call->store, "command.no-file",
                      "Paths start at the project's folder, such as scenes/level1.scene.toml.",
                      "There is no file \"%s\" in the project.", text);
    }
    if (type == SPFX_PARAM_DOC && spfx_store_state(call->store, call->id[i]) == SPFX_DOC_NONE) {
      return cmd_fail(call->store, "command.not-a-document", "Give a scene, prefab or other .toml file.",
                      "\"%s\" holds nothing that can be changed here.", text);
    }
  }
  spfx_id home = home_document(call);
  for (int i = 0; i < count; i++) {
    const spfx_param *param = &command->params[i];
    const char *text = call->text[i];
    if (param->type == SPFX_PARAM_BOOL || param->type == SPFX_PARAM_INT || param->type == SPFX_PARAM_FLOAT) {
      if (text && !read_number(call, i)) return false;
      continue;
    }
    if (param->type != SPFX_PARAM_OBJECT) continue;
    if (!text) {
      if (param->optional) continue;
      // What is selected belongs to the focused document.
      if (home.value != call->context->focus.value)
        return usage_failure(call, "%s needs <%s>.", command->name, param->name);
      call->object[i] = (spfx_at){home, call->context->selection[0]};
      continue;
    }
    if (!home.value)
      return usage_failure(call, "%s needs a file to look for \"%s\" in.", command->name, text);
    if (strcmp(text, ".") == 0) {
      call->object[i] = (spfx_at){home, {0}};
      continue;
    }
    call->object[i] = spfx_doc_find(call->store, home, text);
    if (!call->object[i].object.value) return false; // Already reported.
  }
  return true;
}

// ---- Running ----

static bool run_call(spfx_call *call, int argc, const char *const *argv) {
  const spfx_command *command = call->command;
  if (!bind(call, argc, argv) || !resolve(call)) return false;
  bool edits = command->flags & SPFX_COMMAND_EDITS;
  spfx_project *project = call->context->project;
  if (edits && project && !spfx_project_writable(project)) {
    return cmd_fail(call->store, "command.read-only",
                    "Close whatever else has it open, or upgrade the project first.",
                    "The project is open for reading only, so nothing can be changed.");
  }
  if (command->enabled && !command->enabled(call)) {
    return cmd_fail(call->store, "command.disabled", NULL, "%s has nothing to do right now.", command->title);
  }
  if (project) project->in_command++;
  bool done = false;
  if (!edits) {
    done = command->run(call);
  } else if (spfx_doc_begin(call->store, command->title)) {
    done = command->run(call);
    if (done)
      done = spfx_doc_commit(call->store);
    else
      spfx_doc_cancel(call->store);
  }
  if (project) prj_command_over(project);
  return done;
}

bool cmd_run(spfx_commands *commands, const spfx_command_context *context, spfx_store *store, int argc,
             const char *const *argv) {
  if (argc <= 0)
    return cmd_fail(store, "command.usage", "\"spfx help\" lists the commands.", "No command was given.");
  const spfx_command *command = spfx_commands_find(commands, argv[0]);
  if (!command) {
    return cmd_fail(store, "command.unknown", "\"spfx help\" lists the commands.",
                    "There is no command \"%s\".", argv[0]);
  }
  spfx_call call = {.commands = commands, .context = context, .command = command, .store = store};
  bas_arena_init(&call.arena, commands->allocator, 4096);
  bool done = run_call(&call, argc - 1, argv + 1);
  bas_arena_free(&call.arena);
  return done;
}

// The store the context names. Without one, and without a project, a store of its own that *own says to free.
static spfx_store *context_store(const spfx_commands *commands, const spfx_command_context *context,
                                 bool *own) {
  *own = false;
  if (context->store) return context->store;
  if (context->project) return spfx_project_store(context->project);
  *own = true;
  return spfx_store_create(&(spfx_store_desc){.allocator = commands->allocator});
}

bool spfx_command_run_args(spfx_commands *commands, const spfx_command_context *context, int argc,
                           const char *const *argv) {
  bool own;
  spfx_store *store = context_store(commands, context, &own);
  if (!store) return false;
  bool done = cmd_run(commands, context, store, argc, argv);
  if (own) spfx_store_destroy(store);
  return done;
}

bool spfx_command_run(spfx_commands *commands, const spfx_command_context *context, const char *line) {
  bool own;
  spfx_store *store = context_store(commands, context, &own);
  if (!store) return false;
  bas_arena arena;
  bas_arena_init(&arena, commands->allocator, 4096);
  int argc;
  const char **argv;
  const char *why;
  bool done = cmd_split(&arena, line ? line : "", &argc, &argv, &why);
  if (!done)
    cmd_fail(store, "command.usage", NULL, "The command line can't be read: %s.", why);
  else
    done = cmd_run(commands, context, store, argc, argv);
  bas_arena_free(&arena);
  if (own) spfx_store_destroy(store);
  return done;
}

bool spfx_command_enabled(spfx_commands *commands, const spfx_command_context *context, const char *name) {
  const spfx_command *command = spfx_commands_find(commands, name);
  if (!command) return false;
  if (!command->enabled) return true;
  bool own;
  spfx_store *store = context_store(commands, context, &own);
  if (!store) return false;
  spfx_call call = {.commands = commands, .context = context, .command = command, .store = store};
  bas_arena_init(&call.arena, commands->allocator, 512);
  bool enabled = command->enabled(&call);
  bas_arena_free(&call.arena);
  if (own) spfx_store_destroy(store);
  return enabled;
}

// ---- What a command asks about its call ----

spfx_project *spfx_call_project(const spfx_call *call) {
  return call->context->project;
}

spfx_store *spfx_call_store(const spfx_call *call) {
  return call->store;
}

static int param_index(const spfx_call *call, const char *name) {
  for (int i = 0; i < cmd_param_count(call->command); i++)
    if (strcmp(call->command->params[i].name, name) == 0) return i;
  return -1;
}

const char *spfx_call_string(const spfx_call *call, const char *name) {
  int i = param_index(call, name);
  return i < 0 ? NULL : call->text[i];
}

spfx_id spfx_call_id(const spfx_call *call, const char *name) {
  int i = param_index(call, name);
  return i < 0 ? (spfx_id){0} : call->id[i];
}

spfx_at spfx_call_object(const spfx_call *call, const char *name) {
  int i = param_index(call, name);
  return i < 0 ? (spfx_at){0} : call->object[i];
}

double spfx_call_number(const spfx_call *call, const char *name, double fallback) {
  int i = param_index(call, name);
  return i < 0 || !call->text[i] ? fallback : call->number[i];
}

void spfx_call_print(spfx_call *call, const char *line) {
  if (call->context->print) call->context->print(call->context->print_user, line);
}

bool spfx_call_fail(spfx_call *call, const char *message, const char *hint) {
  return cmd_fail(call->store, "command.failed", hint, "%s", message);
}

// ---- The reference ----

static void add(doc_text *out, const char *format, ...) SPFX_PRINTF(2, 3);
static void add(doc_text *out, const char *format, ...) {
  char line[1024];
  va_list args;
  va_start(args, format);
  int length = vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  doc_text_add(out, (spfx_str){line, BAS_MIN((size_t)length, sizeof(line) - 1)});
}

char *spfx_commands_write_docs(const spfx_commands *commands, spfx_allocator allocator) {
  // The work is done on the engine's heap. The text leaves the engine: with no allocator its caller frees
  // it with free(), and on Windows the engine's own default is not the heap that free() knows.
  spfx_allocator working = bas_allocator_or_default(allocator);
  doc_text out = {working};
  bas_arena arena;
  bas_arena_init(&arena, working, 2048);
  add(&out, "# Commands\n");
  for (int i = 0; i < commands->items.count; i++) {
    const spfx_command *command = commands->items.items[i];
    bas_arena_reset(&arena);
    add(&out, "\n## %s\n\n%s. %s\n", command->name, command->title, command->summary);
    if (command->flags & SPFX_COMMAND_WINDOW) add(&out, "Only in the editor.\n");
    add(&out, "\n```\n%s\n```\n", cmd_usage(&arena, command));
    int count = cmd_param_count(command);
    if (count) add(&out, "\n| Argument | Meaning |\n|---|---|\n");
    for (int p = 0; p < count; p++)
      add(&out, "| `%s` | %s |\n", command->params[p].name, command->params[p].help);
    if (*command->example) add(&out, "\nExample: `spfx %s %s`\n", command->name, command->example);
  }
  bas_arena_free(&arena);
  // Handed out with exactly its own size, which is what the caller's allocator is told when it is freed.
  char *text =
      allocator.fn ? allocator.fn(allocator.user, NULL, 0, out.len + 1) : (char *)malloc(out.len + 1);
  if (text) memcpy(text, out.ptr, out.len + 1);
  doc_text_free(&out);
  return text;
}
