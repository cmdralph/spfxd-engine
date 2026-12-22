// An open copy of the sample project with the command registry over it.
#ifndef TEST_COMMAND_RIG_H
#define TEST_COMMAND_RIG_H

#include "project_fixture.h"
#include <spfx/tools/command.h>

typedef struct rig {
  char root[1024];
  seen seen;
  spfx_project *project;
  spfx_store *store;
  spfx_commands *commands;
  spfx_id scene;
  spfx_command_context context;
} rig;

static inline void rig_start(rig *r, const char *name) {
  memset(r, 0, sizeof(*r));
  fresh_project(name, r->root);
  // "new" opens the project it makes with the user's own folder, which in a test must not be the real one.
  char user[1100];
  snprintf(user, sizeof(user), "%s/../user", r->root);
  SDL_setenv_unsafe("SPFX_USER_DIR", user, 1);
  r->project = open_project(r->root, &r->seen);
  CHECK(r->project != NULL);
  r->store = spfx_project_store(r->project);
  r->commands = spfx_commands_create((spfx_allocator){0});
  r->scene = spfx_project_find(r->project, "scenes/level1.scene.toml");
  CHECK(r->scene.value != 0);
  r->context = (spfx_command_context){.project = r->project, .print = seen_line, .print_user = &r->seen};
}

static inline void rig_stop(rig *r) {
  spfx_commands_destroy(r->commands);
  spfx_project_close(r->project);
}

static inline bool run(rig *r, const char *line) {
  seen_clear(&r->seen);
  return spfx_command_run(r->commands, &r->context, line);
}

// The text a document would be saved as, to free with SDL_free.
static inline char *text_of(rig *r, spfx_id doc) {
  size_t size;
  char *written = spfx_store_write(r->store, doc, &size);
  CHECK(written != NULL);
  char *copy = SDL_strdup(written ? written : "");
  spfx_store_free(r->store, written);
  return copy;
}

static inline spfx_at at(rig *r, const char *path) {
  spfx_at found = spfx_doc_find(r->store, r->scene, path);
  CHECK(found.object.value != 0);
  return found;
}

static inline const char *value_of(rig *r, const char *path, const char *key) {
  const char *value = spfx_doc_get(r->store, at(r, path), key);
  return value ? value : "(unset)";
}

#endif
