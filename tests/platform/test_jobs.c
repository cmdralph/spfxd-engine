#include "platform/jobs.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <stdatomic.h>
#include <stdlib.h>

enum { ITEMS = 10000 };

typedef struct {
  atomic_int hits[ITEMS];
  atomic_int lane_busy[64];
  atomic_int shared_lanes;
  int lanes;
} loop_state;

static void count_items(void *user, int begin, int end, int lane) {
  loop_state *s = user;
  if (lane < 0 || lane >= s->lanes || atomic_fetch_add(&s->lane_busy[lane], 1))
    atomic_fetch_add(&s->shared_lanes, 1);
  for (int i = begin; i < end; i++) atomic_fetch_add(&s->hits[i], 1);
  atomic_fetch_sub(&s->lane_busy[lane], 1);
}

static void check_loops(int workers) {
  static loop_state s;
  plt_jobs *jobs = plt_jobs_create((spfx_allocator){0}, workers);
  static const int counts[] = {0, 1, 7, 64, 65, 1000, ITEMS};
  static const int chunks[] = {0, 1, 64, 5000};
  for (int round = 0; round < 40; round++) {
    int count = counts[round % BAS_COUNT(counts)], chunk = chunks[round % BAS_COUNT(chunks)];
    memset(&s, 0, sizeof(s));
    s.lanes = plt_jobs_lanes(jobs);
    plt_jobs_for(jobs, count, chunk, count_items, &s);
    int wrong = 0;
    for (int i = 0; i < ITEMS; i++) wrong += atomic_load(&s.hits[i]) != (i < count);
    CHECK_INT(wrong, 0);
    CHECK_INT(atomic_load(&s.shared_lanes), 0);
  }
  plt_jobs_destroy(jobs);
}

TEST(loop_visits_every_item_once_without_workers) {
  check_loops(0);
}
TEST(loop_visits_every_item_once_with_one_worker) {
  check_loops(1);
}
TEST(loop_visits_every_item_once_with_many_workers) {
  check_loops(8);
}

typedef struct {
  plt_jobs *jobs;
  SDL_ThreadID main;
  atomic_int worked;
  int done, wrong_thread, chained;
} background_state;

static void background_work(void *user) {
  atomic_fetch_add(&((background_state *)user)->worked, 1);
}
static void background_done(void *user) {
  background_state *s = user;
  s->wrong_thread += SDL_GetCurrentThreadID() != s->main;
  s->done++;
  if (s->chained > 0) {
    s->chained--;
    plt_jobs_background(s->jobs, background_work, background_done, s);
  }
}

static void check_background(int workers) {
  background_state s = {
      .jobs = plt_jobs_create((spfx_allocator){0}, workers), .main = SDL_GetCurrentThreadID(), .chained = 20};
  for (int i = 0; i < 100; i++) plt_jobs_background(s.jobs, background_work, background_done, &s);
  CHECK_INT(s.done, 0);
  // Loops must keep working while background jobs run.
  static loop_state loop;
  memset(&loop, 0, sizeof(loop));
  loop.lanes = plt_jobs_lanes(s.jobs);
  plt_jobs_for(s.jobs, ITEMS, 16, count_items, &loop);
  CHECK_INT(atomic_load(&loop.shared_lanes), 0);
  for (int i = 0; i < 2000 && plt_jobs_busy(s.jobs); i++) {
    if (!plt_jobs_pump(s.jobs, 1.0)) SDL_Delay(1);
  }
  CHECK_INT(s.done, 120);
  CHECK_INT(atomic_load(&s.worked), 120);
  CHECK_INT(s.wrong_thread, 0);
  plt_jobs_destroy(s.jobs);
}

TEST(background_jobs_finish_on_the_owner_without_workers) {
  check_background(0);
}
TEST(background_jobs_finish_on_the_owner_with_one_worker) {
  check_background(1);
}
TEST(background_jobs_finish_on_the_owner_with_many_workers) {
  check_background(6);
}

TEST(destroy_delivers_what_is_still_waiting) {
  for (int workers = 0; workers < 4; workers++) {
    background_state s = {.jobs = plt_jobs_create((spfx_allocator){0}, workers),
                          .main = SDL_GetCurrentThreadID()};
    for (int i = 0; i < 10; i++) plt_jobs_background(s.jobs, background_work, background_done, &s);
    plt_jobs_destroy(s.jobs);
    CHECK_INT(s.done, 10);
  }
}

// Uses about 1 KB of stack per level. The result depends on every level, so none is optimised away.
static int descend(int level) {
  volatile char room[1000];
  room[level % 1000] = (char)level;
  return level == 0 ? 0 : descend(level - 1) + (room[level % 1000] == (char)level);
}

static void go_deep(void *user) {
  *(int *)user = descend(2000);
}

static void went_deep(void *user) {
  (void)user;
}

TEST(background_jobs_have_room_for_deep_recursion) {
  // The script parser follows its input 1,000 levels deep. macOS would give a thread only 512 KB for that.
  int levels = 0;
  plt_jobs *jobs = plt_jobs_create((spfx_allocator){0}, 1);
  plt_jobs_background(jobs, go_deep, went_deep, &levels);
  while (plt_jobs_busy(jobs)) {
    plt_jobs_pump(jobs, 1);
    SDL_Delay(1);
  }
  plt_jobs_destroy(jobs);
  CHECK_INT(levels, 2000);
}

// An allocator of the program's own need not be safe on several threads, so it mustn't be asked from any but
// the owner's.
typedef struct {
  SDL_ThreadID owner;
  atomic_int foreign;
} owned_heap;

static void *owned_fn(void *user, void *ptr, size_t old_size, size_t new_size) {
  owned_heap *h = user;
  (void)old_size;
  if (SDL_GetCurrentThreadID() != h->owner) atomic_fetch_add(&h->foreign, 1);
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  return realloc(ptr, new_size);
}

typedef struct {
  plt_jobs *jobs;
  atomic_int worked;
} follow_state;

static void count_follow_up(void *user) {
  atomic_fetch_add(&((follow_state *)user)->worked, 1);
}

static void queue_follow_ups(void *user) {
  follow_state *s = user;
  for (int i = 0; i < 50; i++) plt_jobs_background(s->jobs, count_follow_up, NULL, s);
}

TEST(jobs_queued_by_workers_leave_the_allocator_alone) {
  owned_heap heap = {.owner = SDL_GetCurrentThreadID()};
  follow_state s = {.jobs = plt_jobs_create((spfx_allocator){owned_fn, &heap}, 4)};
  for (int i = 0; i < 20; i++) plt_jobs_background(s.jobs, queue_follow_ups, NULL, &s);
  plt_jobs_destroy(s.jobs);
  CHECK_INT(atomic_load(&s.worked), 1000);
  CHECK_INT(atomic_load(&heap.foreign), 0);
}
