#include "script/shim.h"

#include <SDL3/SDL.h>

#define DEEP_STACK ((Sint64)8 << 20) // Only what is used takes memory.

typedef struct deep_work {
  void (*fn)(void *user);
  void *user;
} deep_work;

static int deep_main(void *data) {
  const deep_work *work = data;
  work->fn(work->user);
  return 0;
}

bool sct_on_deep_stack(void (*fn)(void *user), void *user) {
  deep_work work = {fn, user};
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)deep_main);
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, &work);
  SDL_SetStringProperty(props, SDL_PROP_THREAD_CREATE_NAME_STRING, "spfx script reader");
  SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, DEEP_STACK);
  SDL_Thread *thread = SDL_CreateThreadWithProperties(props);
  SDL_DestroyProperties(props);
  if (!thread) return false;
  SDL_WaitThread(thread, NULL);
  return true;
}
