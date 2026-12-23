// Random sequences of what people, other programs and failing disks do to a project that is open in up to
// three windows. Whatever happens, each value that a person typed is afterwards in its file, shown as
// unsaved, taken back or in the backup folder, and none is covered by an older one without a word.
#include "project/draft_fixture.h"

#include <stdarg.h>

enum { WINDOWS = 3, SCENES = 2, STEPS = 40, RUNS = 120, MOST = STEPS + 8 };

static const char *const paths[SCENES] = {ONE, TWO}, *const ids[SCENES] = {SCENE_ID, TWO_ID};
static const char *const heads[SCENES] = {HEAD, TWO_HEAD};

// Each number is typed only once, so it tells where it came from.
typedef struct value {
  bool wanted;     // Someone typed it or another program wrote it, and nobody who saw it has replaced it.
  bool typed_over; // Someone who saw it has replaced it at some time, though it may have come again by undo.
  int turn;        // When a person chose it last. The one with the lower turn is the older one.
} value;

typedef struct model {
  uint64_t seed;
  fixture window[WINDOWS];
  int shown[WINDOWS][SCENES]; // What each window showed when it was last looked at.
  int disk[SCENES];
  int next, turns;
  value values[SCENES][MOST];
  // Failures. All windows use the same system.
  tls_os inner;
  bool no_lists, no_locks, no_backup, no_removing;
  uint64_t clock_ns;
  char trail[4096], heard[1 << 15]; // What was said in this step.
  bool bad;
} model;

// ---- A system that fails on demand ----

static bool is_list(const char *path) {
  return strstr(path, "drafts/") && !strstr(path, ".lock") && !strstr(path, TLS_TEMP_SUFFIX);
}

static tls_os_status read_or_fail(void *user, const char *root, const char *path, size_t max_size,
                                  spfx_allocator a, tls_os_data *out) {
  model *m = user;
  if (!m->no_lists || !is_list(path)) return m->inner.read_file(NULL, root, path, max_size, a, out);
  *out = (tls_os_data){0};
  return TLS_OS_BUSY;
}

static tls_os_status write_or_fail(void *user, const char *root, const char *path, const void *data,
                                   size_t size) {
  model *m = user;
  bool fails = m->no_backup && strstr(path, PRJ_BACKUP_FOLDER);
  return fails ? TLS_OS_DENIED : m->inner.write_file(NULL, root, path, data, size);
}

static tls_os_status remove_or_fail(void *user, const char *root, const char *path) {
  model *m = user;
  return m->no_removing && is_list(path) ? TLS_OS_BUSY : m->inner.remove_path(NULL, root, path);
}

static tls_os_status lock_or_fail(void *user, const char *root, const char *path, tls_os_lock **out) {
  model *m = user;
  *out = NULL;
  return m->no_locks && strstr(path, "drafts/") ? TLS_OS_DENIED : m->inner.lock(NULL, root, path, out);
}

static uint64_t clock_of(void *user) {
  model *m = user;
  return m->inner.clock_ns(NULL) + m->clock_ns;
}

static tls_os failing_os(model *m) {
  m->inner = tls_os_system();
  tls_os os = m->inner;
  os.read_file = read_or_fail;
  os.write_file = write_or_fail;
  os.remove_path = remove_or_fail;
  os.lock = lock_or_fail;
  os.clock_ns = clock_of;
  os.user = m;
  return os;
}

// ---- The model ----

static int pick(model *m, int count) {
  m->seed = m->seed * 6364136223846793005u + 1442695040888963407u;
  return (int)((m->seed >> 33) % (uint64_t)count);
}

static void note(model *m, const char *format, ...) {
  va_list args;
  size_t used = strlen(m->trail);
  va_start(args, format);
  vsnprintf(m->trail + used, sizeof(m->trail) - used, format, args);
  va_end(args);
}

static void hear(void *user, const spfx_diag *diag) {
  model *m = user;
  size_t used = strlen(m->heard);
  snprintf(m->heard + used, sizeof(m->heard) - used, "%s: %s %s\n", diag->path ? diag->path : "",
           diag->message, diag->hint ? diag->hint : "");
}

static int number_in(const char *text) {
  const char *at = strstr(text, "speed = ");
  return at ? (int)strtol(at + 8, NULL, 10) : -1;
}

static bool is_copied(const model *m, int number) {
  char words[32];
  bool found = false;
  snprintf(words, sizeof(words), "speed = %d\n", number);
  files_in(m->window[0].root, PRJ_BACKUP_FOLDER, words, &found);
  return found;
}

static void choose(model *m, int s, int number) {
  m->values[s][number].wanted = true;
  m->values[s][number].turn = ++m->turns;
}

static void type_over(model *m, int s, int number) {
  m->values[s][number].wanted = false;
  m->values[s][number].typed_over = true;
}

static bool is_open(const model *m, int w) {
  return m->window[w].project != NULL;
}

static void fail(model *m, const char *format, ...) {
  char why[256];
  va_list args;
  va_start(args, format);
  vsnprintf(why, sizeof(why), format, args);
  va_end(args);
  if (!m->bad) test_fail(__FILE__, __LINE__, "%s after:%s", why, m->trail);
  m->bad = true;
}

// Compares what a window shows with what it showed before, or with the file if it was just opened. A value
// may only give way to an older one if that is what the file says, or if something is said about it.
static void look(model *m, int w, bool opened) {
  for (int s = 0; s < SCENES; s++) {
    int now = (int)value_in(&m->window[w], ids[s], "speed"), before = opened ? m->disk[s] : m->shown[w][s];
    bool older = m->values[s][now].turn < m->values[s][before].turn;
    // The file went away from this number and back to it. An edit made to it the first time still fits.
    bool again = m->values[s][before].typed_over && before == m->disk[s];
    if (older && !again && dirty_in(&m->window[w], ids[s]) && !strstr(m->heard, paths[s]))
      fail(m, "window %d shows %d in scene %d, and nothing was said of %d", w, now, s, before);
    m->shown[w][s] = now;
    if (now != before) note(m, "(%d->%d%s)", before, now, dirty_in(&m->window[w], ids[s]) ? "*" : "");
  }
}

static void open_window(model *m, int w) {
  spfx_project_desc desc = {
      .root = m->window[w].root, .user_dir = m->window[w].user, .diag = {hear, m}, .keep_unsaved = true};
  note(m, " open%d", w);
  m->window[w].project = prj_open_on(&desc, &m->window[w].os);
  CHECK(m->window[w].project != NULL);
  look(m, w, true);
}

static void set_value(model *m, int w, int s) {
  int number = m->next++;
  note(m, " %d:scene%d=%d", w, s, number);
  set_in(&m->window[w], ids[s], "speed", number);
  type_over(m, s, m->shown[w][s]);
  choose(m, s, number);
  m->shown[w][s] = number;
}

// Undoes the last step, or throws away what is unsaved.
static void take_back(model *m, int w, int s, bool undo) {
  fixture *f = &m->window[w];
  if (undo ? !spfx_doc_undo(spfx_project_store(f->project), (spfx_id){0})
           : !spfx_project_revert(f->project, id_of(ids[s]), "Take back"))
    return;
  note(m, undo ? " %d:undo" : " %d:back%d", w, s);
  for (int i = 0; i < SCENES; i++) {
    int now = (int)value_in(f, ids[i], "speed");
    if (now == m->shown[w][i]) continue;
    type_over(m, i, m->shown[w][i]);
    if (dirty_in(f, ids[i])) choose(m, i, now); // Else it is only what the file says.
    note(m, "(%d->%d)", m->shown[w][i], now);
    m->shown[w][i] = now;
  }
}

static void save(model *m, int w) {
  note(m, " %d:save", w);
  if (!spfx_project_save(m->window[w].project)) note(m, "(failed)");
  for (int s = 0; s < SCENES; s++) {
    int before = m->disk[s];
    m->disk[s] = number_in(text_of(&m->window[0], paths[s]));
    // The edit was made to a file that said the same, so nobody can tell that it had changed in between.
    if (m->disk[s] != before && m->values[s][before].typed_over) type_over(m, s, before);
  }
  look(m, w, false);
}

static void change_outside(model *m, int s) {
  char text[256];
  type_over(m, s, m->disk[s]);
  m->disk[s] = m->next++;
  choose(m, s, m->disk[s]);
  note(m, " outside%d=%d", s, m->disk[s]);
  snprintf(text, sizeof(text), "%sspeed = %d\n", heads[s], m->disk[s]);
  put(&m->window[0], paths[s], text);
}

static void update(model *m, int w) {
  note(m, " %d:update", w);
  if (pick(m, 2)) prj_sync(m->window[w].project, (const char *const[]){""}, 1);
  spfx_project_update(m->window[w].project);
  look(m, w, false);
}

static void close_window(model *m, int w) {
  note(m, " close%d", w);
  spfx_project_close(m->window[w].project);
  m->window[w].project = NULL;
}

static void change_failures(model *m) {
  m->no_lists = !pick(m, 4);
  m->no_locks = !pick(m, 6);
  m->no_backup = !pick(m, 3);
  m->no_removing = !pick(m, 3);
  m->clock_ns += (uint64_t)pick(m, 3) * 1000000000;
  note(m, " [%s%s%s%s]", m->no_lists ? "lists " : "", m->no_locks ? "locks " : "",
       m->no_backup ? "backup " : "", m->no_removing ? "removing " : "");
}

static void step(model *m, bool failing) {
  int w = pick(m, WINDOWS), s = pick(m, SCENES);
  m->heard[0] = 0;
  if (failing && !pick(m, 5)) change_failures(m);
  if (!pick(m, 3)) m->clock_ns += 1500000000;
  if (!is_open(m, w)) {
    open_window(m, w);
    return;
  }
  switch (pick(m, 10)) {
  case 0:
  case 1:
  case 2: set_value(m, w, s); break;
  case 3: take_back(m, w, s, pick(m, 2)); break;
  case 4: save(m, w); break;
  case 5: change_outside(m, s); break;
  case 6:
  case 7: update(m, w); break;
  default: close_window(m, w); break;
  }
}

// What became of every value, once nothing fails any more and one window has the claim.
static void check_all(model *m) {
  for (int w = 0; w < WINDOWS; w++)
    if (is_open(m, w)) close_window(m, w);
  m->no_lists = m->no_locks = m->no_backup = m->no_removing = false;
  m->heard[0] = 0;
  note(m, " |");
  open_window(m, 0);
  for (int s = 0; s < SCENES; s++)
    for (int i = 1; i < m->next; i++)
      if (m->values[s][i].wanted && i != m->shown[0][s] && i != m->disk[s] && !is_copied(m, i))
        fail(m, "%d is gone from scene %d", i, s);
  save(m, 0);
  close_window(m, 0);
  m->heard[0] = 0;
  open_window(m, 0);
  for (int s = 0; s < SCENES; s++)
    if (dirty_in(&m->window[0], ids[s])) fail(m, "scene %d is unsaved after the last save", s);
  close_window(m, 0);
  if (drafts(&m->window[0])) fail(m, "%d lists are left", drafts(&m->window[0]));
}

static bool run(uint64_t seed, bool failing) {
  model *m = calloc(1, sizeof(*m));
  CHECK(m != NULL);
  fixture_new(&m->window[0], "random");
  put(&m->window[0], TWO, TWO_HEAD "speed = 1\n");
  m->window[0].os = failing_os(m);
  for (int w = 1; w < WINDOWS; w++) m->window[w] = m->window[0];
  m->seed = seed * 7919 + 13;
  m->next = 2;
  for (int s = 0; s < SCENES; s++) m->disk[s] = 1;
  for (int i = 0; i < STEPS && !m->bad; i++) step(m, failing);
  if (!m->bad) check_all(m);
  bool good = !m->bad;
  if (!good) printf("seed %llu%s\n", (unsigned long long)seed, failing ? " with failures" : "");
  for (int w = 1; w < WINDOWS; w++) spfx_project_close(m->window[w].project);
  fixture_end(&m->window[0]);
  free(m);
  return good;
}

TEST(random_windows_never_lose_a_value) {
  const char *more = getenv("SPFX_TEST_SEEDS");
  int runs = more ? atoi(more) : RUNS;
  for (int i = 0; i < runs; i++)
    if (!run((uint64_t)i, i % 2)) break;
}
