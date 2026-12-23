// What a release build does about mistakes that stop a development build. The job system is compiled here a
// second time, without its checks and under other names.
#define NDEBUG
#define plt_jobs_create     release_jobs_create
#define plt_jobs_destroy    release_jobs_destroy
#define plt_jobs_lanes      release_jobs_lanes
#define plt_jobs_for        release_jobs_for
#define plt_jobs_background release_jobs_background
#define plt_jobs_pump       release_jobs_pump
#define plt_jobs_busy       release_jobs_busy

#include "../../src/platform/jobs.c" // NOLINT(bugprone-suspicious-include)

#include "test.h"

enum { OUTER = 1000, INNER = 100 };

typedef struct {
  plt_jobs *jobs;
  atomic_int outer, inner, foreign_lane;
  int from_lane; // The lane that starts a loop inside the loop.
} nest_state;

typedef struct {
  nest_state *nest;
  SDL_ThreadID thread;
  int lane;
} inner_state;

static void inner_body(void *user, int begin, int end, int lane) {
  inner_state *s = user;
  // It runs where it was started, so what that lane keeps to itself stays its own.
  if (lane != s->lane || SDL_GetCurrentThreadID() != s->thread) atomic_fetch_add(&s->nest->foreign_lane, 1);
  atomic_fetch_add(&s->nest->inner, end - begin);
}

static void outer_body(void *user, int begin, int end, int lane) {
  nest_state *s = user;
  if (lane == s->from_lane) {
    inner_state inner = {s, SDL_GetCurrentThreadID(), lane};
    release_jobs_for(s->jobs, INNER, 7, inner_body, &inner);
  }
  // Long enough that other lanes get their share.
  SDL_DelayNS(20000);
  atomic_fetch_add(&s->outer, end - begin);
}

TEST(a_loop_inside_a_loop_loses_nothing_and_ends) {
  plt_jobs *jobs = release_jobs_create((spfx_allocator){0}, 4);
  for (int round = 0; round < 40; round++) {
    nest_state s = {.jobs = jobs, .from_lane = round % 5};
    release_jobs_for(jobs, OUTER, 4, outer_body, &s);
    CHECK_INT(atomic_load(&s.outer), OUTER);
    CHECK_INT(atomic_load(&s.inner) % INNER, 0);
    CHECK_INT(atomic_load(&s.foreign_lane), 0);
    if (s.from_lane == 0) CHECK(atomic_load(&s.inner) > 0);
  }
  release_jobs_destroy(jobs);
}

static void loop_from_the_background(void *user) {
  inner_state s = {user, SDL_GetCurrentThreadID(), 1};
  release_jobs_for(((nest_state *)user)->jobs, INNER, 7, inner_body, &s);
}

TEST(a_loop_started_by_a_background_job_runs_on_its_thread) {
  nest_state s = {.jobs = release_jobs_create((spfx_allocator){0}, 1)};
  release_jobs_background(s.jobs, loop_from_the_background, NULL, &s);
  release_jobs_destroy(s.jobs);
  CHECK_INT(atomic_load(&s.inner), INNER);
  CHECK_INT(atomic_load(&s.foreign_lane), 0);
}

static int SDLCALL loop_from_a_stranger(void *user) {
  inner_state s = {user, SDL_GetCurrentThreadID(), 0};
  release_jobs_for(((nest_state *)user)->jobs, INNER, 7, inner_body, &s);
  return 0;
}

TEST(a_loop_from_a_thread_with_no_lane_is_left_out) {
  nest_state s = {.jobs = release_jobs_create((spfx_allocator){0}, 2)};
  SDL_Thread *thread = SDL_CreateThread(loop_from_a_stranger, "stranger", &s);
  CHECK(thread != NULL);
  SDL_WaitThread(thread, NULL);
  CHECK_INT(atomic_load(&s.inner), 0);
  // The job system is as usable as before.
  inner_state after = {&s, SDL_GetCurrentThreadID(), 0};
  release_jobs_for(s.jobs, INNER, INNER, inner_body, &after);
  CHECK_INT(atomic_load(&s.inner), INNER);
  CHECK_INT(atomic_load(&s.foreign_lane), 0);
  release_jobs_destroy(s.jobs);
}
