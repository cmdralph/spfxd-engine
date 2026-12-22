// Runs a function on a thread with little stack, as a program that uses the engine may have: Windows gives
// the main thread of a program 1 MB. Without this a Mac, which gives 8, would not show code that needs too
// much.
#ifndef TEST_SMALL_STACK_H
#define TEST_SMALL_STACK_H

#include "test.h"

#include <SDL3/SDL.h>

#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define SMALL_STACK (1024 << 10) // The sanitizers make every frame larger.
#else
#define SMALL_STACK (512 << 10)
#endif

typedef struct small_stack_work {
  void (*fn)(void *user);
  void *user;
} small_stack_work;

static inline int small_stack_run(void *data) {
  const small_stack_work *work = data;
  work->fn(work->user);
  return 0;
}

static inline void on_small_stack(void (*fn)(void *user), void *user) {
  small_stack_work work = {fn, user};
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)small_stack_run);
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, &work);
  SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, SMALL_STACK);
  SDL_Thread *thread = SDL_CreateThreadWithProperties(props);
  SDL_DestroyProperties(props);
  if (!thread) test_fail(__FILE__, __LINE__, "no thread: %s", SDL_GetError());
  SDL_WaitThread(thread, NULL);
}

#endif
