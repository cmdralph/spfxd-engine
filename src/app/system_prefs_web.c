#include "app/app.h"

// SDL knows whether the system is dark, and nothing else can be asked here.
void app_system_read(app_prefs *prefs) {
  (void)prefs;
}

void *app_system_watch(_Atomic bool *changed) {
  (void)changed;
  return NULL;
}

void app_system_unwatch(void *watch) {
  (void)watch;
}
