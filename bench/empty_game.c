// Promise (docs/plan.md, "Budgets"): an empty game takes 15 MB on disk and 80 MB of memory. Also measured,
// with no promise: how long it takes to show its first picture and what it costs while nothing happens.
//
// The game is what `spfx new` makes, exported for macOS. Size and one launch time are the real player's. The
// player has no option to hide its window and keep running, so for memory and processor time a second export
// holds this program in the player's place. It runs the player's own main loop, hidden, which draws every
// tick into a texture, and asks for the first picture only to say when it is there. Memory is measured twice:
// as the game is, and with its square moving in every tick, because drivers hold more once data is copied to
// the graphics card in every frame. The promise is only about the first.
#include "bench.h"

#include <SDL3/SDL.h>
#include <spfx/app.h>
#include <spfx/math.h>
#include <string.h>

#ifdef __APPLE__
#include <spfx/tools/export.h>
#include <spfx/tools/project.h>

#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/stat.h>
#include <unistd.h>

#define STAND_IN    "--as-player"
#define MOVING      "--moving"
#define DRAWN       "drawn"
#define LAUNCHES    6 // The first is reported apart: the system has never seen the program before.
#define WAIT_MS     20000.0
#define SETTLE_MS   3000
#define IDLE_MS     10000
#define MEGABYTE    1e6
#define PATH_LENGTH 2048

// ---- The stand-in player ----

static void drawn(void *user, const uint8_t *rgba, int width, int height) {
  (void)user;
  if (!rgba) return;
  printf("%s %d %d\n", DRAWN, width, height);
  fflush(stdout);
}

static void ask_for_a_picture(spfx_app *app, void *state) {
  (void)state;
  spfx_app_capture(app, drawn, NULL);
}

static void move_the_square(spfx_app *app, void *state, float dt) {
  (void)state, (void)dt;
  spfx_world *world = spfx_app_world(app);
  float turn = (float)(SDL_GetTicks() % 4000) / 4000.0f * 6.2831853f;
  spfx_teleport(world, spfx_find(world, (spfx_entity){0}, "Square"), SPFX_VEC3(SDL_cosf(turn) * 3, -1, 0));
}

static int stand_in(int argc, char **argv) {
  bool moving = argc > 2 && strcmp(argv[2], MOVING) == 0;
  return spfx_run(argc, argv,
                  &(spfx_app_desc){.needs_pack = true,
                                   .hidden = true,
                                   .start = ask_for_a_picture,
                                   .tick = moving ? move_the_square : NULL});
}

// ---- Folders ----

static SDL_EnumerationResult SDLCALL remove_entry(void *user, const char *folder, const char *name);

// Only ever called on the folder this run made.
static void remove_tree(const char *path) {
  SDL_EnumerateDirectory(path, remove_entry, NULL);
  SDL_RemovePath(path);
}

static SDL_EnumerationResult SDLCALL remove_entry(void *user, const char *folder, const char *name) {
  (void)user;
  char path[PATH_LENGTH];
  snprintf(path, sizeof(path), "%s%s", folder, name);
  struct stat info;
  if (lstat(path, &info) == 0 && S_ISDIR(info.st_mode))
    remove_tree(path);
  else
    SDL_RemovePath(path);
  return SDL_ENUM_CONTINUE;
}

typedef struct size_sum {
  double bytes, on_disk;
} size_sum;

static SDL_EnumerationResult SDLCALL add_size(void *user, const char *folder, const char *name) {
  size_sum *sum = user;
  char path[PATH_LENGTH];
  snprintf(path, sizeof(path), "%s%s", folder, name);
  struct stat info;
  if (lstat(path, &info) != 0) return SDL_ENUM_FAILURE;
  if (S_ISDIR(info.st_mode))
    return SDL_EnumerateDirectory(path, add_size, sum) ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
  sum->bytes += (double)info.st_size;
  sum->on_disk += (double)info.st_blocks * 512.0;
  return SDL_ENUM_CONTINUE;
}

static double file_size(const char *path) {
  SDL_PathInfo info;
  return SDL_GetPathInfo(path, &info) ? (double)info.size : 0.0;
}

// ---- Making the game ----

static void quiet(void *user, const char *line) {
  (void)user, (void)line;
}

// What `spfx new` does.
static bool new_project(const char *folder) {
  spfx_commands *commands = spfx_commands_create((spfx_allocator){0});
  spfx_store *store = spfx_store_create(&(spfx_store_desc){0});
  const char *words[] = {"new", folder, "Empty"};
  bool done =
      commands && store &&
      spfx_command_run_args(commands, &(spfx_command_context){.store = store, .print = quiet}, 3, words);
  spfx_store_destroy(store);
  spfx_commands_destroy(commands);
  return done;
}

// Exports the project into work/<out> with a player and gives the path of the app's program.
static bool export_game(const char *work, const char *out, const char *player, char program[PATH_LENGTH]) {
  char root[PATH_LENGTH], user[PATH_LENGTH], into[PATH_LENGTH];
  snprintf(root, sizeof(root), "%s/project", work);
  snprintf(user, sizeof(user), "%s/user", work);
  snprintf(into, sizeof(into), "%s/%s", work, out);
  spfx_project *project =
      spfx_project_open(&(spfx_project_desc){.root = root, .user_dir = user, .workers = -1});
  bool done = project && spfx_export_macos(project, &(spfx_export_desc){.out_dir = into, .player = player});
  spfx_project_close(project);
  snprintf(program, PATH_LENGTH, "%s/Empty.app/Contents/MacOS/Empty", into);
  return done;
}

// ---- Running it ----

static void stop(SDL_Process *process) {
  if (!process) return;
  int code;
  SDL_KillProcess(process, false); // SDL turns the signal into a quit, as for any game.
  double start = bench_ms();
  while (!SDL_WaitProcess(process, false, &code)) {
    if (bench_ms() - start > 5000) {
      SDL_KillProcess(process, true);
      SDL_WaitProcess(process, true, &code);
      break;
    }
    SDL_Delay(5);
  }
  SDL_DestroyProcess(process);
}

// Starts the stand-in and returns when it has drawn its first picture; NULL if it never did.
static SDL_Process *start_drawn(const char *program, bool moving, double *ms, int *width, int *height) {
  const char *args[] = {program, STAND_IN, moving ? MOVING : NULL, NULL};
  double start = bench_ms();
  SDL_Process *process = SDL_CreateProcess(args, true);
  if (!process) return NULL;
  SDL_IOStream *output = SDL_GetProcessOutput(process);
  char text[256] = "";
  size_t used = 0;
  while (output && bench_ms() - start < WAIT_MS) {
    size_t got = SDL_ReadIO(output, text + used, sizeof(text) - 1 - used);
    if (got) {
      used += got;
      text[used] = 0;
      if (strchr(text, '\n') && sscanf(text, DRAWN " %d %d", width, height) == 2) {
        *ms = bench_ms() - start;
        return process;
      }
    } else if (SDL_GetIOStatus(output) != SDL_IO_STATUS_NOT_READY) {
      break; // It ended.
    } else {
      SDL_DelayNS(200000);
    }
  }
  stop(process);
  return NULL;
}

// The real player, asked for a picture of its first moment: it starts, draws, saves the file and quits.
static bool capture_once(const char *program, const char *picture, double *ms) {
  char option[PATH_LENGTH];
  snprintf(option, sizeof(option), "--capture=%s", picture);
  const char *args[] = {program, option, "--ticks=0", NULL};
  double start = bench_ms();
  SDL_Process *process = SDL_CreateProcess(args, false);
  if (!process) return false;
  int code = -1;
  bool ended;
  while (!(ended = SDL_WaitProcess(process, false, &code)) && bench_ms() - start < WAIT_MS)
    SDL_DelayNS(200000);
  *ms = bench_ms() - start;
  if (!ended) stop(process);
  if (ended) SDL_DestroyProcess(process);
  bool saved = ended && code == 0 && file_size(picture) > 0;
  SDL_RemovePath(picture);
  return saved;
}

typedef struct usage {
  double footprint, resident; // Bytes.
  double cpu_ms;
  double wakeups;
} usage;

static bool read_usage(int pid, usage *out) {
  struct rusage_info_v4 info;
  mach_timebase_info_data_t base;
  if (proc_pid_rusage(pid, RUSAGE_INFO_V4, (rusage_info_t *)&info) != 0 || mach_timebase_info(&base) != 0)
    return false;
  // Times are in the clock's own units, which on Apple silicon are not nanoseconds.
  double ns = (double)(info.ri_user_time + info.ri_system_time) * base.numer / base.denom;
  *out = (usage){.footprint = (double)info.ri_phys_footprint,
                 .resident = (double)info.ri_resident_size,
                 .cpu_ms = ns / 1e6,
                 .wakeups = (double)(info.ri_interrupt_wkups)};
  return true;
}

// ---- The measurements ----

static bool measure_size(const char *work) {
  char app[PATH_LENGTH], part[PATH_LENGTH];
  snprintf(app, sizeof(app), "%s/real/Empty.app", work);
  size_sum sum = {0};
  if (!SDL_EnumerateDirectory(app, add_size, &sum)) return false;
  bench_series size = {0};
  bench_add(&size, sum.bytes / MEGABYTE);
  bool ok = bench_report("size on disk of the exported app", &size, "MB", 15, 15);
  snprintf(part, sizeof(part), "%s/Contents/MacOS/Empty", app);
  double program = file_size(part);
  snprintf(part, sizeof(part), "%s/Contents/Resources/game.spfxpack", app);
  printf("  player %.3f MB, pack %.3f MB, the rest %.3f MB; %.3f MB of disk blocks\n", program / MEGABYTE,
         file_size(part) / MEGABYTE, (sum.bytes - program - file_size(part)) / MEGABYTE,
         sum.on_disk / MEGABYTE);
  return ok;
}

static bool measure_first_picture(const char *real, const char *stand, const char *work) {
  char picture[PATH_LENGTH];
  snprintf(picture, sizeof(picture), "%s/first.bmp", work);
  bench_series whole = {0}, first = {0};
  double ms = 0, cold_whole = 0, cold_first = 0;
  int width = 0, height = 0;
  for (int i = 0; i < LAUNCHES; i++) {
    if (!capture_once(real, picture, &ms)) return false;
    if (i)
      bench_add(&whole, ms);
    else
      cold_whole = ms;
    SDL_Process *process = start_drawn(stand, false, &ms, &width, &height);
    if (!process) return false;
    stop(process);
    if (i)
      bench_add(&first, ms);
    else
      cold_first = ms;
  }
  printf("first picture, %d x %d, drawn into a texture as the window is hidden\n", width, height);
  bench_info("start to first picture drawn (stand-in)", &first, "ms");
  bench_info("real player: start, picture saved, exit", &whole, "ms");
  printf("  first launch of a new export: %.0f ms drawn, %.0f ms for the real player\n", cold_first,
         cold_whole);
  return true;
}

// False if the game could not be measured. within says whether its memory is within the limit.
static bool measure_idle(const char *stand, bool *within) {
  double ms;
  int width, height;
  SDL_Process *process = start_drawn(stand, false, &ms, &width, &height);
  if (!process) return false;
  int pid = (int)SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0);
  SDL_Delay(SETTLE_MS);
  usage before = {0}, after = {0};
  bool ok = read_usage(pid, &before);
  double start = bench_ms();
  SDL_Delay(IDLE_MS);
  double seconds = (bench_ms() - start) / 1000.0;
  ok = ok && read_usage(pid, &after);
  stop(process);
  if (!ok) return false;

  bench_series memory = {0}, resident = {0}, cpu = {0}, share = {0}, wakeups = {0};
  bench_add(&memory, before.footprint / MEGABYTE);
  bench_add(&resident, before.resident / MEGABYTE);
  bench_add(&cpu, after.cpu_ms - before.cpu_ms);
  bench_add(&share, (after.cpu_ms - before.cpu_ms) / (seconds * 10.0));
  bench_add(&wakeups, (after.wakeups - before.wakeups) / seconds);
  *within = bench_report("memory after 3 s (footprint, hidden window)", &memory, "MB", 80, 100);
  bench_info("  resident, with code shared with other programs", &resident, "MB");
  bench_info("processor time in 10 idle s (still drawn each tick)", &cpu, "ms");
  bench_info("  share of one core", &share, "%");
  bench_info("  wake-ups", &wakeups, "/s");
  return true;
}

static bool measure_moving(const char *stand) {
  double ms;
  int width, height;
  SDL_Process *process = start_drawn(stand, true, &ms, &width, &height);
  if (!process) return false;
  int pid = (int)SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0);
  SDL_Delay(SETTLE_MS);
  usage now = {0};
  bool ok = read_usage(pid, &now);
  stop(process);
  if (!ok) return false;
  bench_series memory = {0};
  bench_add(&memory, now.footprint / MEGABYTE);
  bench_info("memory after 3 s with one sprite always moving", &memory, "MB");
  return true;
}

static int measure(void) {
  const char *base = SDL_GetBasePath(), *temp = SDL_getenv("TMPDIR");
  char player[PATH_LENGTH], self[PATH_LENGTH], work[PATH_LENGTH], project[PATH_LENGTH];
  char real[PATH_LENGTH], stand[PATH_LENGTH];
  snprintf(player, sizeof(player), "%splayer", base ? base : "");
  snprintf(self, sizeof(self), "%sbench_empty_game", base ? base : "");
  if (file_size(player) <= 0) {
    printf("There is no player beside this program. Build it with: ./dev release program_player\n");
    return 1;
  }
  if (!temp || !*temp) temp = "/tmp";
  int length = (int)strlen(temp);
  while (length > 1 && temp[length - 1] == '/') length--;
  snprintf(work, sizeof(work), "%.*s/spfx-bench-empty-%d", length, temp, (int)getpid());
  if (mkdir(work, 0700) != 0) {
    printf("The folder %s can't be made.\n", work);
    return 1;
  }
  snprintf(project, sizeof(project), "%s/project", work);

  bool made = new_project(project) && export_game(work, "real", player, real) &&
              export_game(work, "stand-in", self, stand);
  bool ok = made;
  if (!made) printf("The empty game could not be made; the reason is above.\n");
  if (made) {
    ok = measure_size(work) && ok;
    bool within = false;
    bool launched =
        measure_first_picture(real, stand, work) && measure_idle(stand, &within) && measure_moving(stand);
    if (!launched) printf("The game did not start, draw or stay running, so it was not measured.\n");
    ok = launched && within && ok;
  }
  remove_tree(work);
  printf("not measured: a visible window (the screen's own buffers add memory, and showing a picture costs "
         "time), the size of a web build (promise: 5 MB compressed)\n");
  return ok ? 0 : 1;
}
#endif

int main(int argc, char **argv) {
#ifdef __APPLE__
  if (argc > 1 && strcmp(argv[1], STAND_IN) == 0) return stand_in(argc, argv);
  bench_machine();
  return measure();
#else
  (void)argc, (void)argv;
  bench_machine();
  printf("Nothing measured. This system can't measure size on disk (export is macOS only), time to the first "
         "picture, memory or idle processor time yet.\n");
  return 0;
#endif
}
