// A project in a folder of its own, for tests/project and tests/cook.
#ifndef PROJECT_FIXTURE_H
#define PROJECT_FIXTURE_H

#include "project/project.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define PROJECT_ID "59s346q3d25v"
#define SCENE_ID   "2f5kznwj47ta"

typedef struct fixture {
  char base[900];
  char root[1024], user[1024];  // The project and the user folder.
  char said[4096];              // Codes of all diagnostics since the last clear, each between spaces.
  char message[512], hint[256]; // Of the last one.
  spfx_project *project;
  tls_os os;
  int workers;
  bool watch, read_only;
} fixture;

static inline void fixture_hear(void *user, const spfx_diag *diag) {
  fixture *f = user;
  if (diag->code && !strcmp(diag->code, "gfx.software-driver")) return; // Tells about the computer.
  size_t used = strlen(f->said);
  snprintf(f->said + used, sizeof(f->said) - used, " %s ", diag->code ? diag->code : "?");
  snprintf(f->message, sizeof(f->message), "%s", diag->message);
  snprintf(f->hint, sizeof(f->hint), "%s", diag->hint ? diag->hint : "");
  if (getenv("SPFX_TEST_SAY"))
    printf("  %s:%d: %s: %s (%s)\n", diag->path ? diag->path : "", diag->line, diag->code, diag->message,
           diag->hint ? diag->hint : "");
}

static inline spfx_diag_sink fixture_sink(fixture *f) {
  return (spfx_diag_sink){fixture_hear, f};
}

static inline bool said(const fixture *f, const char *code) {
  char text[128];
  snprintf(text, sizeof(text), " %s ", code);
  return strstr(f->said, text) != NULL;
}

static inline void put_bytes(const char *root, const char *path, const void *data, size_t size) {
  tls_os os = tls_os_system();
  char folder[TLS_PATH_BUFFER];
  snprintf(folder, sizeof(folder), "%s", path);
  char *slash = strrchr(folder, '/');
  if (slash) *slash = 0;
  if (slash) CHECK_INT(os.make_folders(os.user, root, folder), TLS_OS_OK);
  tls_os_status status = os.write_file(os.user, root, path, data, size);
  if (status != TLS_OS_OK) test_fail(__FILE__, __LINE__, "writing %s: %s", path, tls_os_explain(status));
}

static inline void put(const fixture *f, const char *path, const char *text) {
  put_bytes(f->root, path, text, strlen(text));
}

// The text of a file, or "" if there is none. Good for a while: eight texts are kept.
static inline const char *text_in(const char *root, const char *path) {
  static char kept[8][16384];
  static int next;
  char *out = kept[next++ % 8];
  tls_os os = tls_os_system();
  tls_os_data data;
  out[0] = 0;
  if (os.read_file(os.user, root, path, sizeof(kept[0]) - 1, (spfx_allocator){0}, &data) == TLS_OS_OK)
    memcpy(out, data.bytes, data.size + 1);
  tls_os_data_free((spfx_allocator){0}, &data);
  return out;
}

static inline const char *text_of(const fixture *f, const char *path) {
  return text_in(f->root, path);
}

static inline bool there(const fixture *f, const char *path) {
  tls_os os = tls_os_system();
  tls_os_info info;
  return os.info(os.user, f->root, path, &info) == TLS_OS_OK;
}

static inline void move(const fixture *f, const char *from, const char *to) {
  tls_os os = tls_os_system();
  char folder[TLS_PATH_BUFFER];
  snprintf(folder, sizeof(folder), "%s", to);
  char *slash = strrchr(folder, '/');
  if (slash) *slash = 0;
  if (slash) CHECK_INT(os.make_folders(os.user, f->root, folder), TLS_OS_OK);
  CHECK_INT(os.rename_file(os.user, f->root, from, to), TLS_OS_OK);
}

static inline void drop(const fixture *f, const char *path) {
  tls_os os = tls_os_system();
  CHECK_INT(os.remove_path(os.user, f->root, path), TLS_OS_OK);
}

static inline spfx_id id_of(const char *text) {
  spfx_id id = spfx_id_parse(text);
  CHECK(id.value != 0);
  return id;
}

// An empty folder, without a project in it.
static inline void fixture_empty(fixture *f, const char *name) {
  *f = (fixture){.os = tls_os_system()};
  const char *base = getenv("SPFX_TEST_OUTPUT");
  uint64_t number = 0;
  CHECK_INT(f->os.random_u64(f->os.user, &number), TLS_OS_OK);
  snprintf(f->base, sizeof(f->base), "%s/project-%s-%016llx", base ? base : ".", name,
           (unsigned long long)number);
  snprintf(f->root, sizeof(f->root), "%s/game", f->base);
  snprintf(f->user, sizeof(f->user), "%s/user", f->base);
  CHECK_INT(f->os.make_folders(f->os.user, f->root, ""), TLS_OS_OK);
  CHECK_INT(f->os.make_folders(f->os.user, f->user, ""), TLS_OS_OK);
}

static inline void fixture_new(fixture *f, const char *name) {
  fixture_empty(f, name);
  put(f, "project.toml",
      "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"Test\"\n"
      "start_scene = \"@" SCENE_ID " scenes/one.scene.toml\"\n");
  put(f, "scenes/one.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 1\n");
}

static inline spfx_project *fixture_open(fixture *f) {
  spfx_project_desc desc = {.root = f->root,
                            .user_dir = f->user,
                            .diag = fixture_sink(f),
                            .workers = f->workers,
                            .watch = f->watch,
                            .read_only = f->read_only};
  f->project = prj_open_on(&desc, &f->os);
  CHECK(f->project != NULL);
  return f->project;
}

static inline void fixture_close(fixture *f) {
  spfx_project_close(f->project);
  f->project = NULL;
}

static inline void fixture_end(fixture *f) {
  fixture_close(f);
  tls_os os = tls_os_system();
  tls_os_list list;
  if (os.list(os.user, f->base, "", NULL, (spfx_allocator){0}, &list) == TLS_OS_OK)
    // Sorted by path, so from the end each folder is empty when its turn comes.
    for (int i = list.count - 1; i >= 0; i--) os.remove_path(os.user, f->base, list.items[i].path);
  tls_os_list_free(&list);
#ifdef _WIN32
  RemoveDirectoryA(f->base);
#else
  rmdir(f->base);
#endif
}

// Whether an event of this type came for the asset. Takes all events there are.
static inline bool heard(fixture *f, spfx_project_event_type type, spfx_id asset) {
  spfx_project_event event;
  bool found = false;
  while (spfx_project_next_event(f->project, &event))
    found |= event.type == type && event.asset.value == asset.value;
  return found;
}

// Updates until the event comes, for at most ten seconds.
static inline bool wait_for(fixture *f, spfx_project_event_type type, spfx_id asset) {
  Uint64 end = SDL_GetTicks() + 10000;
  while (SDL_GetTicks() < end) {
    spfx_project_update(f->project);
    if (heard(f, type, asset)) return true;
    SDL_Delay(1);
  }
  return false;
}

// Looks at the whole folder again, as after an event for it.
static inline void look_again(fixture *f) {
  prj_sync(f->project, (const char *const[]){""}, 1);
  spfx_project_update(f->project);
}

#endif
