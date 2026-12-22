// The job system. It splits loops across cores and runs slow work in the background. With zero workers, as on
// the web, the same calls run everything on the calling thread.
#ifndef PLT_JOBS_H
#define PLT_JOBS_H

#include "base/base.h"

typedef struct plt_jobs plt_jobs;

#define PLT_JOBS_AUTO (-1)

// Starts the worker threads: PLT_JOBS_AUTO picks a number for this machine, 0 means none. If the system
// refuses to start some threads, the rest carry on without them. The allocator is only used on the thread
// that owns the job system; what other threads need comes from the C heap.
plt_jobs *plt_jobs_create(spfx_allocator a, int workers);

// Finishes every background job, delivers their results, then stops the threads.
void plt_jobs_destroy(plt_jobs *jobs);

// How many different lane numbers a loop body can see: the workers plus the caller.
int plt_jobs_lanes(const plt_jobs *jobs);

// Handles items [begin, end). Two calls running at once never share a lane, so per-lane scratch needs no
// locks.
typedef void (*plt_loop_fn)(void *user, int begin, int end, int lane);

// Calls fn over 0..count in chunks of at most `chunk` items and returns when all are done. Chunks run in any
// order. Only the thread that owns the job system may call this, and not from inside a loop body. A
// development build stops at either mistake. In a release build a loop inside a loop runs on its caller
// alone, and one from a thread that isn't the job system's does nothing.
void plt_jobs_for(plt_jobs *jobs, int count, int chunk, plt_loop_fn fn, void *user);

// Runs work(user) in the background, then done(user) on the owning thread during a later plt_jobs_pump. done
// may be NULL. May be called from any thread, also from inside work and done.
void plt_jobs_background(plt_jobs *jobs, void (*work)(void *user), void (*done)(void *user), void *user);

// Delivers finished background jobs, in the order they finished. Without workers it also runs waiting jobs,
// starting no new one after budget_ms has passed. Returns how many jobs it delivered.
int plt_jobs_pump(plt_jobs *jobs, double budget_ms);

// True while a background job is waiting, running or undelivered.
bool plt_jobs_busy(plt_jobs *jobs);

#endif
