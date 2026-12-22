// The named operations of the editor and the command line.
//
// One descriptor per command drives the palette, menus, shortcuts, `spfx <name> ...`, the reference docs
// and a test. A command changes a project only through document edits, so it is undoable, journaled and
// applied to live worlds without doing anything for it.
#ifndef SPFX_TOOLS_COMMAND_H
#define SPFX_TOOLS_COMMAND_H

#include <spfx/tools/document.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_project spfx_project; // spfx/tools/project.h

typedef enum spfx_param_type {
  SPFX_PARAM_NONE = 0,
  SPFX_PARAM_BOOL,
  SPFX_PARAM_INT,
  SPFX_PARAM_FLOAT,
  SPFX_PARAM_STRING,
  SPFX_PARAM_DOC,    // project path or "@id"; taken from the focused document when absent
  SPFX_PARAM_OBJECT, // name path or "#id"; taken from the selection when absent
  SPFX_PARAM_KEY,    // a field key
  SPFX_PARAM_VALUE,  // TOML value text
  SPFX_PARAM_ASSET,  // project path or "@id"
  SPFX_PARAM_FILE    // any path, also outside the project (import source)
} spfx_param_type;

typedef struct spfx_param {
  const char *name;
  spfx_param_type type;
  bool optional; // zero: required
  const char *help;
} spfx_param;

#define SPFX_COMMAND_PARAMS 8

typedef enum spfx_command_flags {
  SPFX_COMMAND_EDITS = 1u << 0,  // runs inside one step labelled with its title
  SPFX_COMMAND_DISK = 1u << 1,   // writes outside documents (export, upgrade): not undoable, asks first
  SPFX_COMMAND_WINDOW = 1u << 2, // needs the editor window: absent from the command line
  SPFX_COMMAND_HIDDEN = 1u << 3  // not listed in the palette
} spfx_command_flags;

typedef struct spfx_call spfx_call;

typedef struct spfx_command {
  const char *name;                       // "entity.add": stable, part of the command-line interface
  const char *title;                      // "Add Entity"
  const char *summary;                    // one sentence
  const char *shortcut;                   // "mod+shift+n"; NULL: none. mod is Cmd on macOS, Ctrl elsewhere
  const char *example;                    // arguments that succeed on the test fixture project; required
  spfx_param params[SPFX_COMMAND_PARAMS]; // ends at the first NULL name
  uint32_t flags;                         // spfx_command_flags
  bool (*enabled)(const spfx_call *call); // NULL: always
  bool (*run)(spfx_call *call);           // false rolls the step back; report why with spfx_call_fail
  void *user;
} spfx_command;

typedef struct spfx_commands spfx_commands;

typedef struct spfx_command_context {
  spfx_project *project; // NULL only in tests that run on a bare store
  spfx_store *store;     // NULL: the project's store
  spfx_id focus;         // zero: none
  const spfx_id *selection;
  size_t selection_count;
  void (*print)(void *user, const char *line); // result lines; NULL: dropped
  void *print_user;
} spfx_command_context;

// A registry holding the built-in commands; NULL if memory runs out.
SPFX_API spfx_commands *spfx_commands_create(spfx_allocator allocator);
// NULL is ignored.
SPFX_API void spfx_commands_destroy(spfx_commands *commands);
// Adds a command; the pointer is kept. False for a taken name, or a missing example or run function.
SPFX_API bool spfx_commands_add(spfx_commands *commands, const spfx_command *command);
// NULL if there is no such command.
SPFX_API const spfx_command *spfx_commands_find(const spfx_commands *commands, const char *name);
// Number of commands.
SPFX_API size_t spfx_commands_count(const spfx_commands *commands);
// In name order; NULL if out of range.
SPFX_API const spfx_command *spfx_commands_at(const spfx_commands *commands, size_t index);

// Runs "name arg arg key=value", with double quotes around arguments that hold spaces. Unknown, missing or
// malformed arguments change nothing and report the correct usage.
SPFX_API bool spfx_command_run(spfx_commands *commands, const spfx_command_context *context,
                               const char *line);
// Same from already split words; argv[0] is the command name.
SPFX_API bool spfx_command_run_args(spfx_commands *commands, const spfx_command_context *context, int argc,
                                    const char *const *argv);
// False for an unknown command or when its enabled check refuses.
SPFX_API bool spfx_command_enabled(spfx_commands *commands, const spfx_command_context *context,
                                   const char *name);
// Markdown reference of every command, freed with allocator. NULL if memory runs out.
SPFX_API char *spfx_commands_write_docs(const spfx_commands *commands, spfx_allocator allocator);

// ---- For command implementations ----

// The project, or NULL in a bare-store test.
SPFX_API spfx_project *spfx_call_project(const spfx_call *call);
// The store to edit. Never NULL.
SPFX_API spfx_store *spfx_call_store(const spfx_call *call);
// The argument's text; NULL if an optional argument was not given.
SPFX_API const char *spfx_call_string(const spfx_call *call, const char *name);
// The document an SPFX_PARAM_DOC or ASSET argument names; zero if absent.
SPFX_API spfx_id spfx_call_id(const spfx_call *call, const char *name);
// The object an SPFX_PARAM_OBJECT argument names; a zero object if absent.
SPFX_API spfx_at spfx_call_object(const spfx_call *call, const char *name);
// The parsed number; fallback if absent.
SPFX_API double spfx_call_number(const spfx_call *call, const char *name, double fallback);
// Adds a line to the result.
SPFX_API void spfx_call_print(spfx_call *call, const char *line);
// Reports what went wrong and what to do, and returns false for `return spfx_call_fail(...)`.
SPFX_API bool spfx_call_fail(spfx_call *call, const char *message, const char *hint);

#ifdef __cplusplus
}
#endif
#endif
