// How long a saved script takes to be what the running game does. docs/plan.md promises 100 ms.
//
// scripts/fox.luau of a copy of examples/lantern is saved twenty times while the plain C program's app plays
// it, and then once in each of a few fresh processes, where whatever is set up on first use is paid for. Run
// from the top of the repository: ./dev bench reload
#include "bench.h"

#include "../examples/lantern_c/lantern.c" // The app that `lantern` runs.

#include "project/project.h" // Only to see when the project has noticed a file.

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_stdinc.h>
#include <spfx/sprite.h>
#include <string.h>

#define SAVES      20
#define FIRSTS     5
#define GOAL       100
#define LIMIT      200
#define GIVE_UP_MS 5000
#define IDLE_FRAME "self.sprite.frame = math.floor(time.now * 2) % 2"

typedef enum part { NOTICE, READ, COOK, SWAP, TOTAL, PARTS } part;

static const char *const PART_NAMES[TOTAL] = {
    "noticing the file",
    "waiting for quiet and reading it",
    "compiling it",
    "swapping it in, up to the next tick",
};

typedef struct game {
  spfx_asset_source watched; // The project's source, with a look at what it names.
  const spfx_asset_source *real;
  spfx_id script;
  double named; // When the source named the script; 0: not since it was last saved.
  spfx_project *project;
  spfx_app *app;
  spfx_entity fox;
} game;

static spfx_load_state watched_get(void *user, spfx_id asset, const void **blob, size_t *size) {
  game *g = user;
  return g->real->get(g->real->user, asset, blob, size);
}

static spfx_id watched_find(void *user, const char *path) {
  game *g = user;
  return g->real->find(g->real->user, path);
}

static bool watched_changed(void *user, spfx_id *asset) {
  game *g = user;
  bool changed = g->real->changed(g->real->user, asset);
  if (changed && asset->value == g->script.value && g->named <= 0) g->named = bench_ms();
  return changed;
}

static void errors_only(void *user, const spfx_diag *diag) {
  (void)user;
  if (diag->severity == SPFX_ERROR)
    fprintf(stderr, "%s:%d: %s\n", diag->path ? diag->path : "", diag->line, diag->message);
}

static void update(game *g, double *last) {
  SDL_Delay(1);
  double now = bench_ms();
  spfx_app_update(g->app, (now - *last) / 1000);
  *last = now;
}

static void run_for(game *g, double ms) {
  double start = bench_ms(), last = start;
  while (bench_ms() - start < ms) update(g, &last);
}

static bool game_open(game *g, const char *root, const char *user) {
  *g = (game){0};
  g->project = spfx_project_open(&(spfx_project_desc){.root = root,
                                                      .diag = {errors_only, NULL},
                                                      .user_dir = user,
                                                      .workers = -1,
                                                      .read_only = true,
                                                      .watch = true});
  if (!g->project) return false;
  g->real = spfx_project_source(g->project);
  g->watched = (spfx_asset_source){g, watched_get, watched_find, watched_changed};
  spfx_app_desc desc = lantern_desc(g->project);
  desc.assets = &g->watched;
  desc.diag = (spfx_diag_sink){errors_only, NULL};
  desc.headless = true;
  g->app = spfx_app_create(&desc);
  if (!g->app) return false;
  g->script = spfx_find_script(g->app, "scripts/fox.luau");
  double start = bench_ms(), last = start;
  while (!spfx_current_scene(g->app).value && bench_ms() - start < 30000) update(g, &last);
  g->fox = spfx_find(spfx_app_world(g->app), (spfx_entity){0}, "Fox");
  run_for(g, 500); // The watcher needs a moment before it reports what happens to a folder.
  return g->script.value && g->fox.id;
}

static void game_shut(game *g) {
  spfx_app_destroy(g->app);
  spfx_project_close(g->project);
}

// Saves the script so that the fox shows `frame`, and measures until it does. Every save is new text, so that
// nothing comes out of the cache.
static bool measure(game *g, const char *root, const char *original, uint32_t frame, double out[PARTS]) {
  const char *at = strstr(original, IDLE_FRAME);
  if (!at) return false;
  char path[1200];
  snprintf(path, sizeof(path), "%s/scripts/fox.luau", root);
  char *text = NULL;
  int length =
      SDL_asprintf(&text, "%.*sself.sprite.frame = %u%s\n-- save %llu\n", (int)(at - original), original,
                   (unsigned)frame, at + strlen(IDLE_FRAME), (unsigned long long)SDL_GetPerformanceCounter());
  if (length < 0) return false;

  spfx_world *world = spfx_app_world(g->app);
  g->named = 0;
  double start = bench_ms(), last = start, noticed = 0, read = 0;
  bool saved = SDL_SaveFile(path, text, (size_t)length), shown = false;
  SDL_free(text);
  while (saved && !shown && bench_ms() - start < GIVE_UP_MS) {
    update(g, &last);
    double now = bench_ms();
    if (noticed <= 0 && g->project->hinted) noticed = now;
    if (noticed > 0 && read <= 0 && !g->project->hinted) read = now;
    const spfx_sprite *sprite = spfx_sprite_get(world, g->fox);
    shown = sprite && sprite->frame == frame;
  }
  double end = bench_ms();
  if (!shown || g->named <= 0 || read <= 0) {
    fprintf(stderr, "the saved script did not run within %d ms\n", GIVE_UP_MS);
    return false;
  }
  // The source may name it in the same update that read the file.
  if (read > g->named) read = g->named;
  out[NOTICE] = noticed - start;
  out[READ] = read - noticed;
  out[COOK] = g->named - read;
  out[SWAP] = end - g->named;
  out[TOTAL] = end - start;
  return true;
}

static bool report(const char *what, bench_series series[PARTS]) {
  bool within = bench_report(what, &series[TOTAL], "ms", GOAL, LIMIT);
  for (int p = 0; p < TOTAL; p++) {
    int count = series[p].count;
    if (!count) continue;
    qsort(series[p].values, (size_t)count, sizeof(double), bench_order);
    printf("  %-50s %9.3f ms  (%.3f to %.3f)\n", PART_NAMES[p], series[p].values[count / 2],
           series[p].values[0], series[p].values[count - 1]);
  }
  return within;
}

// ---- The first save of a process ----

// `--first ROOT USER`: one save, printed for the process that started this one.
static int first_save(const char *root, const char *user) {
  char path[1200];
  snprintf(path, sizeof(path), "%s/scripts/fox.luau", root);
  char *original = SDL_LoadFile(path, NULL);
  game g;
  double out[PARTS];
  bool done = original && game_open(&g, root, user) && measure(&g, root, original, 5, out);
  if (done) printf("first %f %f %f %f %f\n", out[NOTICE], out[READ], out[COOK], out[SWAP], out[TOTAL]);
  // What the next process finds, and has cooked already.
  if (original) SDL_SaveFile(path, original, strlen(original));
  if (done) game_shut(&g);
  SDL_free(original);
  return done ? 0 : 1;
}

static bool first_in_a_new_process(const char *self, const char *root, const char *user,
                                   bench_series series[PARTS]) {
  const char *args[] = {self, "--first", root, user, NULL};
  SDL_Process *process = SDL_CreateProcess(args, true);
  if (!process) return false;
  int status = -1;
  char *printed = SDL_ReadProcess(process, NULL, &status);
  const char *line = printed ? strstr(printed, "first ") : NULL;
  double v[PARTS];
  bool read = status == 0 && line &&
              SDL_sscanf(line, "first %lf %lf %lf %lf %lf", &v[0], &v[1], &v[2], &v[3], &v[4]) == PARTS;
  for (int p = 0; read && p < PARTS; p++) bench_add(&series[p], v[p]);
  SDL_free(printed);
  SDL_DestroyProcess(process);
  return read;
}

// ---- A copy of the sample ----

static bool copy_sample(const char *to) {
  int count = 0;
  char **entries = SDL_GlobDirectory("examples/lantern", NULL, 0, &count);
  bool done = entries && count && SDL_CreateDirectory(to);
  for (int i = 0; done && i < count; i++) {
    if (!strncmp(entries[i], ".spfx", 5) || !strncmp(entries[i], "export", 6)) continue;
    char from[1200], into[1200];
    snprintf(from, sizeof(from), "examples/lantern/%s", entries[i]);
    snprintf(into, sizeof(into), "%s/%s", to, entries[i]);
    SDL_PathInfo info;
    done = SDL_GetPathInfo(from, &info) &&
           (info.type == SDL_PATHTYPE_DIRECTORY ? SDL_CreateDirectory(into) : SDL_CopyFile(from, into));
  }
  SDL_free(entries);
  return done;
}

int main(int argc, char **argv) {
  if (argc == 4 && !strcmp(argv[1], "--first")) return first_save(argv[2], argv[3]);

  char *here = SDL_GetCurrentDirectory();
  char root[1100], user[1100];
  snprintf(root, sizeof(root), "%sbuild/bench-reload/lantern", here ? here : "");
  snprintf(user, sizeof(user), "%sbuild/bench-reload/user", here ? here : "");
  SDL_free(here);
  if (!copy_sample(root) || !SDL_CreateDirectory(user)) {
    fprintf(stderr, "Run this from the top of the repository: examples/lantern could not be copied.\n");
    return 1;
  }
  char path[1200];
  snprintf(path, sizeof(path), "%s/scripts/fox.luau", root);
  char *original = SDL_LoadFile(path, NULL);

  static bench_series warm[PARTS], first[PARTS];
  game g;
  double out[PARTS];
  if (!original || !game_open(&g, root, user) || !measure(&g, root, original, 4, out)) return 1;
  for (int i = 0; i < SAVES; i++) {
    run_for(&g, 100);
    if (!measure(&g, root, original, i % 2 ? 4 : 5, out)) return 1;
    for (int p = 0; p < PARTS; p++) bench_add(&warm[p], out[p]);
  }
  game_shut(&g);
  if (!SDL_SaveFile(path, original, strlen(original))) return 1;
  SDL_free(original);
  // Cooks the original again, so that the new processes open with everything in the cache.
  if (!game_open(&g, root, user)) return 1;
  game_shut(&g);

  for (int i = 0; i < FIRSTS; i++)
    if (!first_in_a_new_process(argv[0], root, user, first)) return 1;

  bool within = report("a saved script runs", warm);
  within &= report("the first save after opening the project", first);
  return within ? 0 : 1;
}
