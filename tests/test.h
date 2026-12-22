// A tiny test harness. Each TEST registers itself; tests/test_main.c runs them, or only those whose names
// contain the text given on the command line.
#ifndef SPFX_TEST_H
#define SPFX_TEST_H

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef struct test_case {
  const char *name;
  void (*run)(void);
  struct test_case *next;
} test_case;

void test_register(test_case *test);
void test_fail(const char *file, int line, const char *format, ...) __attribute__((format(printf, 3, 4)));

#define TEST(name)                                                                                           \
  static void test_##name(void);                                                                             \
  __attribute__((constructor)) static void register_##name(void) {                                           \
    static test_case self = {#name, test_##name, NULL};                                                      \
    test_register(&self);                                                                                    \
  }                                                                                                          \
  static void test_##name(void)

#define CHECK(cond) ((cond) ? (void)0 : test_fail(__FILE__, __LINE__, "%s", #cond))
#define CHECK_INT(actual, expected)                                                                          \
  do {                                                                                                       \
    long long a_ = (long long)(actual), e_ = (long long)(expected);                                          \
    if (a_ != e_) test_fail(__FILE__, __LINE__, "%s is %lld, expected %lld", #actual, a_, e_);               \
  } while (0)
#define CHECK_NEAR(actual, expected, tolerance)                                                              \
  do {                                                                                                       \
    double a_ = (double)(actual), e_ = (double)(expected);                                                   \
    if (!(fabs(a_ - e_) <= (double)(tolerance)))                                                             \
      test_fail(__FILE__, __LINE__, "%s is %g, expected %g", #actual, a_, e_);                               \
  } while (0)
#define CHECK_STR(actual, expected)                                                                          \
  do {                                                                                                       \
    const char *a_ = (actual), *e_ = (expected);                                                             \
    if (!a_ || strcmp(a_, e_) != 0)                                                                          \
      test_fail(__FILE__, __LINE__, "%s is \"%s\", expected \"%s\"", #actual, a_ ? a_ : "(null)", e_);       \
  } while (0)

#endif
