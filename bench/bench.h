// What the programs of this folder share. Each measures its promise several times, reports the middle one
// beside the goal, and returns 1 from main if a report was above its limit.
#ifndef SPFX_BENCH_H
#define SPFX_BENCH_H

#include <SDL3/SDL_timer.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#define BENCH_ROUNDS 64

typedef struct bench_series {
  double values[BENCH_ROUNDS]; // The last ones.
  int count;
} bench_series;

static inline double bench_ms(void) {
  return (double)SDL_GetTicksNS() / 1e6;
}

static inline void bench_add(bench_series *s, double value) {
  s->values[s->count++ % BENCH_ROUNDS] = value;
}

static inline int bench_order(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

// The middle of the values kept, which it leaves sorted: values[0] is then the best and the last the worst.
static inline int bench_sort(bench_series *s) {
  int count = s->count < BENCH_ROUNDS ? s->count : BENCH_ROUNDS;
  qsort(s->values, (size_t)count, sizeof(double), bench_order);
  return count;
}

// Prints the middle, best and worst of a series and says whether the middle one is within the limit. The goal
// is what the plan promises; the limit is where the program fails.
static inline bool bench_report(const char *what, bench_series *s, const char *unit, double goal,
                                double limit) {
  int count = bench_sort(s);
  if (!count) {
    printf("%-52s nothing measured\n", what);
    return false;
  }
  double middle = s->values[count / 2];
  const char *verdict = middle <= goal ? "good" : middle <= limit ? "above the goal" : "TOO MUCH";
  printf("%-52s %9.3f %s  (%.3f to %.3f; goal %g, limit %g)  %s\n", what, middle, unit, s->values[0],
         s->values[count - 1], goal, limit, verdict);
  return middle <= limit;
}

// The same for a number the plan promises nothing about.
static inline void bench_info(const char *what, bench_series *s, const char *unit) {
  int count = bench_sort(s);
  if (!count)
    printf("%-52s nothing measured\n", what);
  else
    printf("%-52s %9.3f %s  (%.3f to %.3f)\n", what, s->values[count / 2], unit, s->values[0],
           s->values[count - 1]);
}

// Says how the program was built and how busy the machine is, without which its numbers mean little.
static inline void bench_machine(void) {
#ifdef NDEBUG
  printf("release build");
#else
  printf("development build");
#endif
#ifndef _WIN32
  double load[3];
  if (getloadavg(load, 3) == 3)
    printf("; load %.1f %.1f %.1f (1, 5 and 15 minutes)", load[0], load[1], load[2]);
#endif
  printf("\n");
}

#endif
