// What the programs of this folder share. Each measures its promise several times, reports the middle one
// beside the goal, and returns 1 from main if a report was above its limit.
#ifndef SPFX_BENCH_H
#define SPFX_BENCH_H

#include <SDL3/SDL_timer.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef __APPLE__
#include <libproc.h>
#include <pthread/qos.h>
#include <unistd.h>
#endif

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

// ---- Work: time, and the cycles and instructions behind it ----
//
// Other programs stretch the time of a round and push it onto slow cores, but add little to the cycles it
// spends on a fast one. So where the system counts them, the cycles of the rounds on fast cores decide.

#define BENCH_WORK_ROUNDS 512

typedef struct bench_moment {
  double before, after;                     // Milliseconds, on either side of reading the counters.
  double cycles, fast_cycles, instructions; // Of this process. Zero where the system doesn't count them.
} bench_moment;

typedef struct bench_round {
  double ms, cycles, instructions;
  bool fast; // Spent on a fast core from beginning to end.
} bench_round;

typedef struct bench_work {
  bench_round rounds[BENCH_WORK_ROUNDS]; // The first ones.
  int count;
} bench_work;

static inline bench_moment bench_now(void) {
  bench_moment now = {.before = bench_ms()};
#ifdef __APPLE__
  struct rusage_info_v6 used;
  if (proc_pid_rusage(getpid(), RUSAGE_INFO_V6, (rusage_info_t *)&used) == 0) {
    now.cycles = (double)used.ri_cycles;
    now.fast_cycles = (double)used.ri_pcycles;
    now.instructions = (double)used.ri_instructions;
  }
#endif
  now.after = bench_ms();
  return now;
}

static inline void bench_work_add(bench_work *work, bench_moment from, bench_moment to) {
  if (work->count == BENCH_WORK_ROUNDS) return;
  double cycles = to.cycles - from.cycles;
  work->rounds[work->count++] =
      (bench_round){.ms = to.before - from.after,
                    .cycles = cycles,
                    .instructions = to.instructions - from.instructions,
                    .fast = cycles > 0 && to.fast_cycles - from.fast_cycles > 0.98 * cycles};
}

static inline int bench_order_rounds(const void *a, const void *b) {
  const bench_round *x = a, *y = b;
  if (x->fast != y->fast) return x->fast ? -1 : 1;
  if (x->cycles != y->cycles) return x->cycles > y->cycles ? 1 : -1;
  return (x->ms > y->ms) - (x->ms < y->ms);
}

// Prints the middle round of some work on `items` things: its time, or where cycles are counted the time they
// take at the clock the core reached. The best round follows as the clock on the wall saw it, then the cost
// of one thing. With a goal it also says whether the middle is within the limit.
static inline bool bench_report_work(const char *what, bench_work *work, uint32_t items, double goal,
                                     double limit) {
  bench_round *rounds = work->rounds;
  int count = work->count, fast = 0;
  if (!count) {
    printf("%-46s nothing measured\n", what);
    return false;
  }
  qsort(rounds, (size_t)count, sizeof(*rounds), bench_order_rounds);
  while (fast < count && rounds[fast].fast) fast++;
  if (fast >= 5) count = fast;
  double best = rounds[0].ms, clock = 0;
  for (int i = 0; i < count; i++) {
    if (rounds[i].ms < best) best = rounds[i].ms;
    if (rounds[i].ms > 0 && rounds[i].cycles / rounds[i].ms > clock) clock = rounds[i].cycles / rounds[i].ms;
  }
  bench_round middle = rounds[count / 2];
  double ms = clock > 0 ? middle.cycles / clock : middle.ms;
  printf("%-46s %7.3f ms  (best round %.3f", what, ms, best);
  if (goal > 0) printf("; goal %g, limit %g", goal, limit);
  printf(")");
  if (clock > 0)
    printf("  each %.1f cycles, %.0f instructions; %d rounds on %s cores at %.1f GHz", middle.cycles / items,
           middle.instructions / items, count, fast >= 5 ? "fast" : "mixed", clock / 1e6);
  if (goal > 0) printf("  %s", ms <= goal ? "good" : ms <= limit ? "above the goal" : "TOO MUCH");
  printf("\n");
  return goal <= 0 || ms <= limit;
}

// Says how the program was built and how busy the machine is, without which its numbers mean little. On macOS
// it also asks for the cores that a game's main thread gets.
static inline void bench_machine(void) {
#ifdef __APPLE__
  pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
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
