// The command line: finds the project, runs one command of the registry and saves what it changed.
//
// Exit status: 0 done, 1 the command failed, 2 the command line was wrong.
#include <spfx/tools/command.h>
#include <spfx/tools/project.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

enum { EXIT_DONE = 0, EXIT_FAILED = 1, EXIT_USAGE = 2 };

typedef struct cli {
  bool misused; // Something reported was about the command line itself.
} cli;

static void report(void *user, const spfx_diag *diag) {
  static const char *const names[] = {"Error", "Warning", "Note"};
  cli *state = user;
  if (strcmp(diag->code, "command.usage") == 0 || strcmp(diag->code, "command.unknown") == 0)
    state->misused = true;
  if (diag->path && diag->line)
    fprintf(stderr, "%s:%d: ", diag->path, diag->line);
  else if (diag->path)
    fprintf(stderr, "%s: ", diag->path);
  fprintf(stderr, "%s: %s\n", names[diag->severity <= SPFX_NOTE ? diag->severity : SPFX_ERROR],
          diag->message);
  if (diag->hint) fprintf(stderr, "  %s\n", diag->hint);
}

static void print(void *user, const char *line) {
  (void)user;
  puts(line);
}

static void *heap(void *user, void *memory, size_t old_size, size_t new_size) {
  (void)user, (void)old_size;
  if (new_size) return realloc(memory, new_size);
  free(memory);
  return NULL;
}

// ---- Help ----

static void print_usage_line(const spfx_command *command) {
  printf("spfx %s", command->name);
  for (int i = 0; i < SPFX_COMMAND_PARAMS && command->params[i].name; i++)
    printf(command->params[i].optional ? " [%s]" : " <%s>", command->params[i].name);
  putchar('\n');
}

static void help_all(const spfx_commands *commands) {
  printf("spfx makes and builds SPFXD Engine projects.\n\n"
         "Usage: spfx [--project=<folder>] <command> [arguments]\n\n"
         "Commands:\n");
  for (size_t i = 0; i < spfx_commands_count(commands); i++) {
    const spfx_command *command = spfx_commands_at(commands, i);
    if (!(command->flags & SPFX_COMMAND_WINDOW)) printf("  %-18s%s\n", command->name, command->summary);
  }
  printf("\n\"spfx help <command>\" explains one of them; \"spfx help --markdown\" prints them all.\n\n"
         "Run it in a project's folder or below. Files of the project are named by their path\n"
         "from that folder. Put quotes around an argument that holds spaces.\n");
}

static void help_one(const spfx_command *command) {
  printf("Usage: ");
  print_usage_line(command);
  printf("\n%s\n", command->summary);
  if (command->flags & SPFX_COMMAND_WINDOW) printf("It works only in the editor.\n");
  if (command->params[0].name) {
    printf("\nArguments:\n");
    for (int i = 0; i < SPFX_COMMAND_PARAMS && command->params[i].name; i++)
      printf("  %-11s%s\n", command->params[i].name, command->params[i].help);
    int last = 0;
    while (last + 1 < SPFX_COMMAND_PARAMS && command->params[last + 1].name) last++;
    printf("\nAn argument can also be given by its name, such as %s=...\n", command->params[last].name);
  }
  if (*command->example) printf("\nExample:\n  spfx %s %s\n", command->name, command->example);
}

static int unknown(cli *state, const char *name) {
  report(state, &(spfx_diag){.code = "command.unknown",
                             .message = "There is no such command.",
                             .hint = "\"spfx help\" lists them."});
  fprintf(stderr, "  You typed \"%s\".\n", name);
  return EXIT_USAGE;
}

static int help(spfx_commands *commands, cli *state, const char *topic) {
  if (!topic) {
    help_all(commands);
    return EXIT_DONE;
  }
  if (strcmp(topic, "--markdown") == 0) {
    spfx_allocator allocator = {heap, NULL};
    char *text = spfx_commands_write_docs(commands, allocator);
    if (!text) return EXIT_FAILED;
    fputs(text, stdout);
    free(text);
    return EXIT_DONE;
  }
  const spfx_command *command = spfx_commands_find(commands, topic);
  if (!command) return unknown(state, topic);
  help_one(command);
  return EXIT_DONE;
}

// ---- Running ----

// The nearest folder, this one or one above it, that holds project.toml. NULL if none does.
static const char *find_project(char *path, size_t size) {
  size_t used = 0;
  for (int level = 0; level < 32; level++) {
    snprintf(path + used, size - used, "project.toml");
    FILE *file = fopen(path, "rb");
    if (file) {
      fclose(file);
      if (!used) return ".";
      path[used - 1] = 0;
      return path;
    }
    used += (size_t)snprintf(path + used, size - used, "../");
  }
  return NULL;
}

static int run(spfx_commands *commands, cli *state, const spfx_command *command, const char *root, int argc,
               const char *const *argv) {
  // These work anywhere.
  bool needs_project = strcmp(command->name, "new") != 0 && strcmp(command->name, "id") != 0 &&
                       strcmp(command->name, "licenses") != 0;
  spfx_command_context context = {.print = print};
  char above[256];
  bool edits = command->flags & SPFX_COMMAND_EDITS;
  if (needs_project) {
    if (!root) root = find_project(above, sizeof(above));
    if (!root) {
      fprintf(stderr, "Error: There is no project here.\n"
                      "  Run this in a project's folder, or give --project=<folder>.\n");
      return EXIT_FAILED;
    }
    context.project = spfx_project_open(
        &(spfx_project_desc){.root = root, .diag = {report, state}, .workers = -1, .read_only = !edits});
    if (!context.project) return EXIT_FAILED;
  } else {
    context.store = spfx_store_create(&(spfx_store_desc){.diag = {report, state}});
    if (!context.store) return EXIT_FAILED;
  }
  bool done = spfx_command_run_args(commands, &context, argc, argv);
  if (done && context.project && edits) done = spfx_project_save(context.project);
  spfx_project_close(context.project);
  spfx_store_destroy(context.store);
  if (done) return EXIT_DONE;
  // A wrong line inside a command file is that file failing.
  return state->misused && strcmp(command->name, "run") != 0 ? EXIT_USAGE : EXIT_FAILED;
}

static int start(spfx_commands *commands, int argc, const char *const *argv) {
  cli state = {0};
  const char *root = NULL;
  int at = 1;
  for (; at < argc && argv[at][0] == '-'; at++) {
    const char *option = argv[at];
    if (strncmp(option, "--project=", 10) == 0) {
      root = option + 10;
    } else if (strcmp(option, "-C") == 0 && at + 1 < argc) {
      root = argv[++at];
    } else if (strcmp(option, "--help") == 0 || strcmp(option, "-h") == 0) {
      return help(commands, &state, NULL);
    } else if (strcmp(option, "--version") == 0) {
      printf("spfx %d.%d.%d\n", SPFX_VERSION_MAJOR, SPFX_VERSION_MINOR, SPFX_VERSION_PATCH);
      return EXIT_DONE;
    } else {
      fprintf(stderr, "Error: spfx has no option \"%s\".\n  \"spfx help\" shows how to use it.\n", option);
      return EXIT_USAGE;
    }
  }
  if (at == argc) {
    help_all(commands);
    return EXIT_USAGE;
  }
  if (strcmp(argv[at], "help") == 0) return help(commands, &state, at + 1 < argc ? argv[at + 1] : NULL);
  const spfx_command *command = spfx_commands_find(commands, argv[at]);
  if (!command) return unknown(&state, argv[at]);
  if (at + 2 == argc && strcmp(argv[at + 1], "--help") == 0) {
    help_one(command);
    return EXIT_DONE;
  }
  if (command->flags & SPFX_COMMAND_WINDOW) {
    fprintf(stderr,
            "Error: %s works only in the editor window.\n  On the command line, use git to go back.\n",
            command->name);
    return EXIT_USAGE;
  }
  return run(commands, &state, command, root, argc - at, argv + at);
}

static int cli_main(int argc, const char *const *argv) {
  spfx_commands *commands = spfx_commands_create((spfx_allocator){0});
  if (!commands) return EXIT_FAILED;
  int status = start(commands, argc, argv);
  spfx_commands_destroy(commands);
  return status;
}

#ifdef _WIN32
// Windows hands main() its arguments in the code page of the system, which can't hold every name.
int wmain(int argc, wchar_t **wide) {
  SetConsoleOutputCP(CP_UTF8);
  // The same bytes on every system: Windows would otherwise write each newline as two.
  _setmode(_fileno(stdout), _O_BINARY);
  _setmode(_fileno(stderr), _O_BINARY);
  const char **argv = calloc((size_t)argc + 1, sizeof(*argv));
  if (!argv) return EXIT_FAILED;
  for (int i = 0; i < argc; i++) {
    int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
    char *text = size > 0 ? malloc((size_t)size) : NULL;
    if (!text) return EXIT_FAILED;
    WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, text, size, NULL, NULL);
    argv[i] = text;
  }
  int status = cli_main(argc, argv);
  for (int i = 0; i < argc; i++) free((void *)argv[i]);
  free(argv);
  return status;
}
#else
int main(int argc, char **argv) {
  return cli_main(argc, (const char *const *)argv);
}
#endif
