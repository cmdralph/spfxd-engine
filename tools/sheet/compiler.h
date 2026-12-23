// Shared by the two halves of the sheet compiler: rows.c reads and checks rows, compile.c writes their Luau.
#ifndef SHT_COMPILER_H
#define SHT_COMPILER_H

#include "sheet/sheet.h"

typedef enum sht_busy { SHT_BUSY_IGNORE, SHT_BUSY_RESTART, SHT_BUSY_PARALLEL } sht_busy;

typedef struct sht_id_list {
  spfx_id *items;
  size_t count;
} sht_id_list;

typedef struct sht_row {
  spfx_at at;
  char id[SPFX_ID_TEXT_SIZE];
  sht_op on;
  bool once, waits;
  sht_busy busy;
  sht_id_list variables, conditions, actions;
  struct sht_row **rows;
  size_t row_count;
} sht_row;

// A part of the output, put together at the end.
typedef struct sht_output {
  BAS_ARRAY(char) text;
  BAS_ARRAY(sct_line) lines;
} sht_output;

typedef struct sht_compiler {
  const sht_job *job;
  spfx_allocator a;
  bas_arena *arena;
  sht_names names;
  sht_output *out;
  int depth;
  sct_line origin;       // Of the lines being written, without a block.
  const sht_row *inside; // The row whose sequence the lines are in, or NULL.
  int errors, reports;
  bool too_long;
  bool actions_known; // The names below were read.
  sht_name_list input_actions;
  sct_field_id *ids; // Of the sheet's variables, so that a renamed one is still known.
  size_t id_count;
} sht_compiler;

typedef struct sht_sheet {
  sht_row **rows;
  size_t row_count;
} sht_sheet;

// ---- rows.c ----

// Reports something about an object, with the sentence of the row being read in front.
void sht_report(sht_compiler *c, spfx_severity severity, const char *code, spfx_id object, const char *hint,
                const char *format, ...) SPFX_PRINTF(6, 7);
// Reports what reading a value found, if anything, and returns ok.
bool sht_take_problem(sht_compiler *c, spfx_id object, bool ok);
// "Did you mean `x`?", or NULL if nothing is like the word.
const char *sht_nearest_hint(sht_compiler *c, const sht_name_list *list, const char *word);
// A word from the document, made short and safe for a message.
const char *sht_shown(sht_compiler *c, const char *text);

sht_id_list sht_children(sht_compiler *c, spfx_at at);
// What rows.c does to the children of a row, for those of the sheet itself.
void sht_check_parts(sht_compiler *c, const sht_id_list *all);
sht_id_list sht_of_kind(sht_compiler *c, const sht_id_list *all, const char *wanted);
// Refuses a setting nobody would act on: a sheet that ignores part of a row does something else than it says.
// known ends with NULL; the parameters of verb, which may be NULL, are known too.
void sht_check_keys(sht_compiler *c, spfx_at at, const char *what, const char *const *known,
                    const spfx_sheet_verb *verb);
extern const char *const sht_variable_keys[];
// Finds the word of a trigger, condition or action. NULL, reported, if there's none like that.
const sht_verb *sht_find_word(sht_compiler *c, spfx_at at, spfx_sheet_role role, const char *key);
// A row and all that is in it. depth is 1 for a row of the sheet itself.
sht_row *sht_read_row(sht_compiler *c, spfx_id id, int depth);
// Checks and completes what doesn't depend on where a row stands. Its sentence is c->origin by then.
void sht_check_row(sht_compiler *c, sht_row *row);
// Makes an object the origin of lines and reports. Returns the one before, to be put back afterwards.
sct_line sht_enter(sht_compiler *c, spfx_at at);
// False, reported, if the job's document is no sheet that can be read.
bool sht_check_document(sht_compiler *c);

#endif
