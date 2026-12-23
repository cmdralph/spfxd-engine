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

// "--part=2/3" runs the second third of the tests. 0 if that isn't what the argument says.
static int read_part(const char *arg, int *parts) {
  int part = 0, end = 0;
  *parts = 1;
  if (sscanf(arg, "--part=%d/%d%n", &part, parts, &end) != 2 || arg[end] || part < 1 || part > *parts)
    return 0;
  return part;
}

int main(int argc, char **argv) {
  int ran = 0, failed = 0, index = 0, part = 1, parts = 1;
  const char *wanted = argc > 1 ? argv[1] : NULL;
  if (wanted && !strncmp(wanted, "--part=", 7)) {
    part = read_part(wanted, &parts);
    if (!part) {
      fprintf(stderr, "\"%s\" is no part. Use --part=1/2, for example.\n", wanted);
      return EXIT_FAILURE;
    }
    wanted = NULL;
  }
  // On GitHub nobody can look at a crash with a debugger, so the output has to say which test it was.
  bool names = getenv("CI") != NULL;
  for (test_case *t = first; t; t = t->next) {
    if (wanted && !strstr(t->name, wanted)) continue;
    if (index++ % parts != part - 1) continue; // Neighbours in the alphabet often take equally long.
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
