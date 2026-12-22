// The parser, the compiler and the type checker go through a script by recursion. However deeply its code is
// nested, they must not use up the stack of the program that reads it.
#include "script_run/small_stack.h"
#include "script_tools/support.h"

typedef struct deep_source {
  const char *before, *open, *middle, *close, *after;
} deep_source;

static const deep_source shapes[] = {
    {"local x = ", "(", "1", ")", " return {}"},
    {"local x = ", "{", "1", "}", " return {}"},
    {"local x: any = ", "{a = ", "1", "}", " return {}"},
    {"local x = ", "function() return ", "1", " end", " return {}"},
    {"local x = ", "not ", "1", "", " return {}"},
    {"local x = 1", " + 1", "", "", " return {}"},
    {"local x = 'a'", " .. 'a'", "", "", " return {}"},
    {"local x = 1", " and 1", "", "", " return {}"},
    {"local x = ", "if true then 1 else ", "1", "", " return {}"},
    {"local x = ", "`{", "1", "}`", " return {}"},
    {"local f: any = 1 local x = f", "()", "", "", " return {}"},
    {"local f: any = 1 local x = f", ".a", "", "", " return {}"},
    {"local f: any = 1 local x = f", ":a()", "", "", " return {}"},
    {"", "do ", "", " end", " return {}"},
    {"", "while true do ", "", " end", " return {}"},
    {"if true then ", "elseif true then ", "", "", " end return {}"},
    {"type X = ", "{", "number", "}", " return {}"},
    {"type X = ", "(", "number", ")?", " return {}"},
    {"type X = ", "(number) -> ", "number", "", " return {}"},
    // Not nested in the text, but every line makes a type around the one before.
    {"local x: any = 1 local a = {x = 1}", "\na = {x = a}", "", "", " return {}"},
    {"local a = {x = 1}", "\nlocal a = {x = a}", "", "", " return {}"},
    {"local function a() return 1 end", "\nlocal function a() return a end", "", "", " return {}"},
};

typedef struct deep_work {
  fixture *f;
  const char *source;
} deep_work;

static void read_source(void *user) {
  const deep_work *work = user;
  spfx_bytes code = fixture_compile(work->f, work->source);
  (void)code;
  fixture_check(work->f, work->source);
}

TEST(deep_code_spares_the_stack) {
  fixture *f = fixture_open();
  static const int levels[] = {60, 150, 990, 5000};
  for (int i = 0; i < BAS_COUNT(shapes); i++) {
    for (int k = 0; k < BAS_COUNT(levels); k++) {
      const deep_source *s = &shapes[i];
      size_t size = strlen(s->before) + strlen(s->middle) + strlen(s->after) + 1 +
                    (strlen(s->open) + strlen(s->close)) * (size_t)levels[k];
      char *source = SDL_malloc(size), *at = source;
      at += SDL_strlcpy(at, s->before, size);
      for (int n = 0; n < levels[k]; n++) at += SDL_strlcpy(at, s->open, size - (size_t)(at - source));
      at += SDL_strlcpy(at, s->middle, size - (size_t)(at - source));
      for (int n = 0; n < levels[k]; n++) at += SDL_strlcpy(at, s->close, size - (size_t)(at - source));
      SDL_strlcpy(at, s->after, size - (size_t)(at - source));
      on_small_stack(read_source, &(deep_work){f, source});
      SDL_free(source);
      fixture_forget(f);
    }
  }
  fixture_close(f);
}
