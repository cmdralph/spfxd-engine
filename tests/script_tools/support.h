// An environment over the engine's own types plus a few of the test's, and everything it reports.
#ifndef TEST_SCRIPT_TOOLS_SUPPORT_H
#define TEST_SCRIPT_TOOLS_SUPPORT_H

#include "script/shim.h"
#include "test.h"

#define SCRIPT_ID ((spfx_id){0x123456789abull})

typedef struct seen_diag {
  spfx_severity severity;
  int line, column;
  char code[48], message[320], hint[320], path[64];
  spfx_id asset;
} seen_diag;

typedef struct fixture {
  spfx_registry *registry;
  spfx_script_env *env;
  seen_diag seen[128];
  int count; // May be more than there's room for.
} fixture;

fixture *fixture_open(void);
void fixture_close(fixture *f);
void fixture_forget(fixture *f); // Starts a new list of diagnostics.
spfx_diag_sink fixture_sink(fixture *f);

// Sets the script and compiles it, giving the payload or nothing.
spfx_bytes fixture_compile(fixture *f, const char *source);
// Sets the script and checks its types, giving the number of errors.
size_t fixture_check(fixture *f, const char *source);
const spfx_script_declaration *fixture_declare(fixture *f, const char *source);

// Fails unless the first diagnostic is at this line and its message contains the text.
void expect_first(const char *file, int line, const fixture *f, const char *source, int at,
                  const char *message);
#define EXPECT_FIRST(f, source, at, message) expect_first(__FILE__, __LINE__, f, source, at, message)

// A file under tests/script_tools, NUL-terminated. Free it with SDL_free.
char *load_file(const char *name, size_t *size);

// For lines of Luau: LUA("a", "b") is two lines.
#define FIELDS(body)                                                                                         \
  "local fields = spfx.fields({\n" body "\n})\nlocal M = { fields = fields }\nreturn M\n"

#endif
