// Shared by the files behind the named commands.
#ifndef CMD_CMD_H
#define CMD_CMD_H

#include "base/base.h"
#include "document/store.h"

#include <spfx/tools/command.h>
#include <spfx/tools/project.h>

enum {
  CMD_MAX_WORDS = 64,      // Words of one command line, the command's name included.
  CMD_MAX_LINE = 1 << 20,  // Bytes of one command line: no more than one object may hold.
  CMD_MAX_FILE = 16 << 20, // Bytes of a command file.
};

struct spfx_commands {
  spfx_allocator allocator;
  BAS_ARRAY(const spfx_command *) items; // In name order.
};

// One run of one command.
struct spfx_call {
  spfx_commands *commands;
  const spfx_command_context *context;
  const spfx_command *command;
  spfx_store *store;
  bas_arena arena;                       // Lives as long as the call.
  const char *text[SPFX_COMMAND_PARAMS]; // NULL: not given.
  spfx_id id[SPFX_COMMAND_PARAMS];       // DOC and ASSET arguments.
  spfx_at object[SPFX_COMMAND_PARAMS];   // OBJECT arguments.
  double number[SPFX_COMMAND_PARAMS];    // BOOL, INT and FLOAT arguments.
  bool selected;                         // An object argument was left out, so the selection stands for it.
};

// ---- line.c ----

// Splits a command line by the rules Windows programs use, on every system: blanks separate words, double
// quotes hold blanks, and backslashes are ordinary except before a quote, where two make one and an odd one
// makes the quote ordinary. False, with why, if a quote is left open or the line is too long.
bool cmd_split(bas_arena *arena, const char *line, int *argc, const char ***argv, const char **why);

// ---- command.c ----

// Reports through the store's diagnostics and returns false.
bool cmd_fail(const spfx_store *store, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);
// "spfx entity.add <doc> <name> [parent]", in the arena.
const char *cmd_usage(bas_arena *arena, const spfx_command *command);
// Number of parameters of a command.
int cmd_param_count(const spfx_command *command);
// spfx_command_run_args with a store that is known.
bool cmd_run(spfx_commands *commands, const spfx_command_context *context, spfx_store *store, int argc,
             const char *const *argv);

// The asset a path or "@id" names, loaded if it is a document, also one that is not saved yet. Zero if
// there is none.
spfx_id cmd_find_asset(spfx_call *call, const char *text);

// ---- The built-in commands ----

// ---- scene.c ----

// Puts a camera into an empty scene, and for a new project's first scene (starter) the ground and the square
// too. False if the store refused.
bool cmd_fill_scene(spfx_store *store, spfx_id scene, bool starter);
extern const spfx_command cmd_scene_new_command;

// The ones that change documents: builtin.c.
extern const spfx_command *const cmd_document_commands[];
extern const int cmd_document_command_count;
// The ones about a whole project or about commands themselves: build.c.
extern const spfx_command *const cmd_build_commands[];
extern const int cmd_build_command_count;

#endif
