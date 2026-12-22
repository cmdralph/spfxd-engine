// Threads with room for what recurses as deep as a script or sheet is nested.
#ifndef TOOLS_SCRIPT_DEEP_H
#define TOOLS_SCRIPT_DEEP_H

#include <SDL3/SDL.h>

// Starts a thread with a large stack. NULL if the system gives none. Wait for it with SDL_WaitThread.
SDL_Thread *sct_deep_thread(int(SDLCALL *fn)(void *data), const char *name, void *data);

#endif
