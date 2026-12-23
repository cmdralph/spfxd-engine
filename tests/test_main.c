#include "test.h"

#include <stdarg.h>
#include <stdlib.h>

static test_case *first;
static int failures;

void test_register(test_case *test) {
  test_case **at = &first;
  while (*at && strcmp((*at)->name, test->name) < 0) at = &(*at)->next;
  test->next = *at;
  *at = test;
}

void test_fail(const char *file, int line, const char *format, ...) {
  va_list args;
  va_start(args, format);
  fprintf(stderr, "%s:%d: ", file, line);
  vfprintf(stderr, format, args);
  fputc('\n', stderr);
  va_end(args);
  failures++;
}

int main(int argc, char **argv) {
  int ran = 0, failed = 0;
  // On GitHub nobody can look at a crash with a debugger, so the output has to say which test it was.
  bool names = getenv("CI") != NULL;
  for (test_case *t = first; t; t = t->next) {
    if (argc > 1 && !strstr(t->name, argv[1])) continue;
    int before = failures;
    if (names) fprintf(stderr, "%s\n", t->name);
    t->run();
    ran++;
    if (failures > before) {
      fprintf(stderr, "FAILED %s\n", t->name);
      failed++;
    }
  }
  if (!ran)
    fprintf(stderr, "No test matches \"%s\".\n", argc > 1 ? argv[1] : "");
  else
    printf("%d of %d tests passed\n", ran - failed, ran);
  return failed || !ran ? EXIT_FAILURE : EXIT_SUCCESS;
}
