#include "platform/jobs.h"

#include <SDL3/SDL.h>
#include <stdatomic.h>

enum {
  MAX_WORKERS = 31,
  SPINS = 2000,
  // Parsers of scripts and models follow their input deep. Systems give a thread as little as 512 KB, and
  // this is only reserved until it's used.
  WORKER_STACK = 4 << 20
};

typedef struct job {
  struct job *next;
  void (*work)(void *user);
  void (*done)(void *user);
  void *user;
} job;

typedef struct {
  job *first, *last;
} job_queue;

typedef struct {
  plt_jobs *jobs;
  int lane;
} worker_start;

struct plt_jobs {
  spfx_allocator allocator;
  SDL_ThreadID owner;
  int workers;
  SDL_Thread *threads[MAX_WORKERS];
  worker_start starts[MAX_WORKERS];

  // The loop being run. Its description changes only while no worker is inside it: `inside` guards that.
  plt_loop_fn fn;
  void *user;
  int count, chunk;
  atomic_int next;        // First item nobody has taken.
  atomic_int left;        // Items not finished yet.
  atomic_int inside;      // Workers that may still read the description.
  atomic_uint generation; // Odd while a loop is open for workers to join.

  SDL_Mutex *mutex; // Guards everything below, and sleeping.
  SDL_Condition *wake;
  job_queue waiting, finished;
  int background; // Jobs waiting, running or undelivered.
  int long_running;
  bool quit;
};

static void push(job_queue *q, job *j) {
  j->next = NULL;
  if (q->last)
    q->last->next = j;
  else
    q->first = j;
  q->last = j;
}

static job *pop(job_queue *q) {
  job *j = q->first;
  if (!j) return NULL;
  q->first = j->next;
  if (!q->first) q->last = NULL;
  return j;
}

static void work_on_loop(plt_jobs *jobs, int lane) {
  int count = jobs->count, chunk = jobs->chunk;
  for (;;) {
    int begin = atomic_fetch_add_explicit(&jobs->next, chunk, memory_order_relaxed);
    if (begin >= count) return;
    int end = BAS_MIN(begin + chunk, count);
    jobs->fn(jobs->user, begin, end, lane);
    atomic_fetch_sub_explicit(&jobs->left, end - begin, memory_order_release);
  }
}

// Job records come from the C heap: any thread may queue a job, and the program's own allocator need not be
// safe to call from more than one.
static spfx_allocator record_heap(void) {
  return bas_allocator_or_default((spfx_allocator){0});
}

// The lane of the calling thread: 0 for the owner, -1 for a thread that isn't the job system's.
static int own_lane(const plt_jobs *jobs) {
  SDL_ThreadID id = SDL_GetCurrentThreadID();
  if (id == jobs->owner) return 0;
  for (int i = 0; i < jobs->workers; i++)
    if (SDL_GetThreadID(jobs->threads[i]) == id) return i + 1;
  return -1;
}

static void run_here(int count, int chunk, plt_loop_fn fn, void *user, int lane) {
  for (int begin = 0; begin < count;) {
    int end = count - begin > chunk ? begin + chunk : count;
    fn(user, begin, end, lane);
    begin = end;
  }
}

// Joins the open loop, if there is one. The order matters: announce first, then check that it's still open,
// so the owner can't replace the description between the two.
static void try_loop(plt_jobs *jobs, int lane, unsigned *seen) {
  unsigned generation = atomic_load(&jobs->generation);
  if (!(generation & 1) || generation == *seen) return;
  atomic_fetch_add(&jobs->inside, 1);
  if (atomic_load(&jobs->generation) == generation) {
    *seen = generation;
    work_on_loop(jobs, lane);
  }
  atomic_fetch_sub(&jobs->inside, 1);
}

static bool loop_open(plt_jobs *jobs, unsigned seen) {
  unsigned generation = atomic_load(&jobs->generation);
  return (generation & 1) && generation != seen;
}

static int SDLCALL worker_main(void *data) {
  worker_start *start = data;
  plt_jobs *jobs = start->jobs;
  unsigned seen = 0;
  for (;;) {
    try_loop(jobs, start->lane, &seen);
    // Loops often come back to back within a frame, so look around briefly before sleeping.
    bool open = false;
    for (int i = 0; i < SPINS && !(open = loop_open(jobs, seen)); i++) SDL_CPUPauseInstruction();
    if (open) continue;

    SDL_LockMutex(jobs->mutex);
    // One worker always stays free for loops, so a long import can't slow the game down to one core.
    bool may_take = jobs->long_running < BAS_MAX(jobs->workers - 1, 1);
    while (!jobs->quit && !loop_open(jobs, seen) && !(jobs->waiting.first && may_take)) {
      SDL_WaitCondition(jobs->wake, jobs->mutex);
      may_take = jobs->long_running < BAS_MAX(jobs->workers - 1, 1);
    }
    job *j = !loop_open(jobs, seen) && may_take ? pop(&jobs->waiting) : NULL;
    bool quit = jobs->quit && !j;
    if (j) jobs->long_running++;
    SDL_UnlockMutex(jobs->mutex);

    if (j) {
      j->work(j->user);
      SDL_LockMutex(jobs->mutex);
      push(&jobs->finished, j);
      jobs->long_running--;
      SDL_BroadcastCondition(jobs->wake);
      SDL_UnlockMutex(jobs->mutex);
    } else if (quit) {
      return 0;
    }
  }
}

// NULL if the system has no thread left.
static SDL_Thread *start_worker(worker_start *start) {
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)worker_main);
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, start);
  SDL_SetStringProperty(props, SDL_PROP_THREAD_CREATE_NAME_STRING, "spfx worker");
  SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, WORKER_STACK);
  SDL_Thread *thread = SDL_CreateThreadWithProperties(props);
  SDL_DestroyProperties(props);
  return thread;
}

plt_jobs *plt_jobs_create(spfx_allocator a, int workers) {
  a = bas_allocator_or_default(a);
  plt_jobs *jobs = BAS_NEW(a, plt_jobs);
  jobs->allocator = a;
  jobs->owner = SDL_GetCurrentThreadID();
  jobs->mutex = SDL_CreateMutex();
  jobs->wake = SDL_CreateCondition();
  if (workers < 0) workers = BAS_MIN(SDL_GetNumLogicalCPUCores() - 1, 8);
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
  workers = 0;
#endif
  workers = BAS_MAX(0, BAS_MIN(workers, MAX_WORKERS));
  SDL_LockMutex(jobs->mutex); // Workers read `workers` under this lock, once it has its final value.
  for (int i = 0; i < workers; i++) {
    int slot = jobs->workers;
    jobs->starts[slot] = (worker_start){jobs, slot + 1};
    jobs->threads[slot] = start_worker(&jobs->starts[slot]);
    if (jobs->threads[slot]) jobs->workers++;
  }
  SDL_UnlockMutex(jobs->mutex);
  return jobs;
}

int plt_jobs_lanes(const plt_jobs *jobs) {
  return jobs->workers + 1;
}

void plt_jobs_for(plt_jobs *jobs, int count, int chunk, plt_loop_fn fn, void *user) {
  BAS_ASSERT(SDL_GetCurrentThreadID() == jobs->owner, "Only the owning thread may start a parallel loop.");
  BAS_ASSERT(!(atomic_load(&jobs->generation) & 1), "A parallel loop can't start another one.");
  if (count <= 0) return;
  chunk = BAS_MAX(chunk, 1);
  // Both mistakes above are ignored safely in a release build. Sharing the work out would overwrite the loop
  // being run, or wait for the caller itself, so a worker or the owner does it right here, on its own lane.
  // Any other thread has no lane, and borrowing one would share what that lane keeps to itself with whoever
  // holds it, so its loop is left out.
  if (SDL_GetCurrentThreadID() != jobs->owner || (atomic_load(&jobs->generation) & 1)) {
    int lane = own_lane(jobs);
    if (lane >= 0) run_here(count, chunk, fn, user, lane);
    return;
  }
  if (!jobs->workers || count <= chunk) {
    run_here(count, chunk, fn, user, 0);
    return;
  }

  while (atomic_load(&jobs->inside)) SDL_CPUPauseInstruction();
  jobs->fn = fn;
  jobs->user = user;
  jobs->count = count;
  // Every lane may step past the end once, so the counter must not be able to overflow.
  jobs->chunk = BAS_MIN(chunk, (INT32_MAX - count) / (jobs->workers + 2));
  if (jobs->chunk < 1) jobs->chunk = 1;
  atomic_store(&jobs->next, 0);
  atomic_store(&jobs->left, count);
  atomic_fetch_add(&jobs->generation, 1);
  SDL_LockMutex(jobs->mutex);
  SDL_BroadcastCondition(jobs->wake);
  SDL_UnlockMutex(jobs->mutex);

  work_on_loop(jobs, 0);
  while (atomic_load_explicit(&jobs->left, memory_order_acquire) > 0) SDL_CPUPauseInstruction();
  atomic_fetch_add(&jobs->generation, 1);
}

void plt_jobs_background(plt_jobs *jobs, void (*work)(void *), void (*done)(void *), void *user) {
  job *j = BAS_NEW(record_heap(), job);
  SDL_LockMutex(jobs->mutex);
  *j = (job){NULL, work, done, user};
  push(&jobs->waiting, j);
  jobs->background++;
  SDL_BroadcastCondition(jobs->wake);
  SDL_UnlockMutex(jobs->mutex);
}

int plt_jobs_pump(plt_jobs *jobs, double budget_ms) {
  BAS_ASSERT(SDL_GetCurrentThreadID() == jobs->owner, "Only the owning thread may collect background jobs.");
  Uint64 start = SDL_GetTicksNS();
  int delivered = 0;
  for (;;) {
    SDL_LockMutex(jobs->mutex);
    job *j = pop(&jobs->finished);
    bool run = false;
    if (!j && !jobs->workers && (delivered == 0 || (double)(SDL_GetTicksNS() - start) < budget_ms * 1e6)) {
      j = pop(&jobs->waiting);
      run = j != NULL;
    }
    SDL_UnlockMutex(jobs->mutex);
    if (!j) return delivered;
    if (run) j->work(j->user);
    if (j->done) j->done(j->user);
    BAS_DELETE(record_heap(), j);
    SDL_LockMutex(jobs->mutex);
    jobs->background--;
    SDL_UnlockMutex(jobs->mutex);
    delivered++;
  }
}

bool plt_jobs_busy(plt_jobs *jobs) {
  SDL_LockMutex(jobs->mutex);
  bool busy = jobs->background > 0;
  SDL_UnlockMutex(jobs->mutex);
  return busy;
}

void plt_jobs_destroy(plt_jobs *jobs) {
  if (!jobs) return;
  while (plt_jobs_busy(jobs)) {
    if (plt_jobs_pump(jobs, 1000.0)) continue;
    SDL_LockMutex(jobs->mutex);
    if (!jobs->finished.first && jobs->background) SDL_WaitConditionTimeout(jobs->wake, jobs->mutex, 50);
    SDL_UnlockMutex(jobs->mutex);
  }
  SDL_LockMutex(jobs->mutex);
  jobs->quit = true;
  SDL_BroadcastCondition(jobs->wake);
  SDL_UnlockMutex(jobs->mutex);
  for (int i = 0; i < jobs->workers; i++) SDL_WaitThread(jobs->threads[i], NULL);
  SDL_DestroyCondition(jobs->wake);
  SDL_DestroyMutex(jobs->mutex);
  BAS_DELETE(jobs->allocator, jobs);
}
