// A store, the engine's components with a few functions of the test's, and everything that is reported.
#ifndef TEST_SHEET_SUPPORT_H
#define TEST_SHEET_SUPPORT_H

#include "sheet/sheet.h"
#include "test.h"

#define SHEET_ID "5s9vfeb62khg"
#define ROW_ID   "1111111111r1"
#define HEAD     "spfx = \"sheet 1\"\nid = \"" SHEET_ID "\"\n"

// Pieces of a document. `fields` are lines of TOML; '...' quotes a text there without backslashes.
#define VARIABLE(n, fields) "[variable.000000000v0" n "]\n" fields "\n"
#define ROW(fields)         "[row." ROW_ID "]\n" fields "\n"
#define ROW_N(n, fields)    "[row.11111111110" n "]\n" fields "\n"
#define IF(n, fields)       "[if.222222222c0" n "]\nparent = \"" ROW_ID "\"\n" fields "\n"
#define DO(n, fields)       "[do.222222222a0" n "]\nparent = \"" ROW_ID "\"\n" fields "\n"
#define SCORE               VARIABLE("1", "name = 'score'\nvalue = 0")

typedef struct seen_diag {
  spfx_severity severity;
  char code[48], message[640], hint[320];
  spfx_id asset, object;
} seen_diag;

typedef struct bench {
  spfx_registry *registry;
  const spfx_meta *metas[32]; // The environment keeps a pointer to them.
  spfx_script_env *env;
  const spfx_doc_schema *schema;
  spfx_store *store;
  uint64_t next_id;
  seen_diag seen[64];
  int count;  // May be more than there's room for.
  char *luau; // Of the last sheet that compiled, else NULL.
  spfx_bytes payload;
} bench;

bench *bench_open(void);
void bench_close(bench *b);
void bench_forget(bench *b); // Starts a new list of diagnostics.
void bench_show(const bench *b);
// Loads a sheet from its text without the head, in place of the last one. False if the store refuses it.
bool bench_load(bench *b, const char *body);
bool bench_compile(bench *b, const char *body);
const char *bench_sentence(const bench *b, const char *object); // Good for a while.

// Fails unless the sheet compiles without a report, the type checker says nothing, and it holds the lines.
void expect_code(const char *file, int line, bench *b, const char *body, const char *part);
#define EXPECT_CODE(b, body, part) expect_code(__FILE__, __LINE__, b, body, part)
// Fails unless the sheet is refused, and this is the first thing said about it.
void expect_error(const char *file, int line, bench *b, const char *body, const char *object,
                  const char *message, const char *hint);
#define EXPECT_ERROR(b, body, object, message, hint)                                                         \
  expect_error(__FILE__, __LINE__, b, body, object, message, hint)

// A file under tests/sheet, NUL-terminated. Free it with SDL_free.
char *load_file(const char *name);

#endif
