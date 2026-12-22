#include "script/deep.h"

#include "script/shim.h"

#define DEEP_STACK ((Sint64)8 << 20) // Only what is used takes memory.

typedef struct deep_work {
  void (*fn)(void *user);
  void *user;
} deep_work;

static int SDLCALL deep_main(void *data) {
  const deep_work *work = data;
  work->fn(work->user);
  return 0;
}

SDL_Thread *sct_deep_thread(int(SDLCALL *fn)(void *data), const char *name, void *data) {
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)fn);
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, data);
  SDL_SetStringProperty(props, SDL_PROP_THREAD_CREATE_NAME_STRING, name);
  SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, DEEP_STACK);
  SDL_Thread *thread = SDL_CreateThreadWithProperties(props);
  SDL_DestroyProperties(props);
  return thread;
}

bool sct_on_deep_stack(void (*fn)(void *user), void *user) {
  deep_work work = {fn, user};
  SDL_Thread *thread = sct_deep_thread(deep_main, "spfx script reader", &work);
  if (!thread) return false;
  SDL_WaitThread(thread, NULL);
  return true;
}
