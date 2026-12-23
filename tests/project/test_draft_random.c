// Random sequences of what people, other programs, failing disks and crashes do to a project that is open in
// up to three windows, while its folder is renamed, replaced or mounted elsewhere. Whatever happens, each
// value that a person typed is afterwards in its file, shown as unsaved, taken back or in the backup folder.
// None is covered by an older one and none that was taken back returns without a word. And no list of unsaved
// edits goes or is named as dealt with before that is true of what is in it.
#include "document/model.h"
#include "document/store.h"
#include "project/draft.h"
#include "project/draft_fixture.h"

#include <stdarg.h>

enum { WINDOWS = 3, SCENES = 2, KEYS = 2, SLOTS = SCENES * KEYS, STEPS = 40, RUNS = 96, MOST = 3 * STEPS };
enum { MOUNTS = 2, DEVICE = 1000, STRANGER = 5000 };

// A slot is one key of one scene.
static const char *const paths[SCENES] = {ONE, TWO}, *const ids[SCENES] = {SCENE_ID, TWO_ID};
static const char *const heads[SCENES] = {HEAD, TWO_HEAD}, *const keys[KEYS] = {"speed", "size"};
static const char *const mounts[MOUNTS] = {"a", "b"}, *const names[2] = {"game", "mine"};

// Each number is typed only once, so it tells where it came from.
typedef struct value {
  bool wanted;     // Someone typed it or another program wrote it, and nobody who saw it has replaced it.
  bool typed_over; // Someone who saw it has replaced it at some time, though it may have come again by undo.
  int turn;        // When a person chose it last. The one with the lower turn is the older one.
  int over_by;     // The window in which that was done, plus one, until that is written down.
  bool may_go;     // It was unsaved in a window that crashed,
  bool may_return; // or what replaced it was.
  bool may_land;   // A save that a crash ended had written it beside the file.
} value;

typedef struct model model;

// The system as one window has it.
typedef struct sight {
  model *m;
  int computer;   // Each gives a disk another number.
  int dies_after; // So many changes to files; zero if the program doesn't crash.
  bool dead;
  uint64_t folder, device; // As its window had them at the open.
} sight;

// A list of unsaved edits, as it was last seen.
typedef struct seen_list {
  uint64_t number;
  bool dealt_with; // Named by another one.
  uint64_t folder; // By which number the window that wrote it knew that.
  prj_draft draft;
} seen_list;

struct model {
  uint64_t seed;
  fixture window[WINDOWS];
  sight sights[WINDOWS];
  int shown[WINDOWS][SLOTS]; // What each window showed when it was last looked at.
  int disk[SLOTS];
  int next, turns;
  value values[MOST];
  BAS_ARRAY(seen_list) lists;
  // Where the project is. All its files lie in one real folder, whatever its path and number are.
  char files[1024];
  bool mounted[MOUNTS], strange[MOUNTS]; // Or another disk has that name.
  int name;
  uint64_t number, device;
  bool changes_id, other_id;

  // Failures. All windows have the same.
  tls_os inner;
  bool no_lists, no_locks, no_backup, no_removing, no_writing, no_replacing;
  int blind; // A mount that can't be looked at, plus one.
  uint64_t clock_ns;
  char trail[8192], heard[1 << 15]; // What was said in this step.
  bool bad;
};

// ---- Where the folder is ----

// Whether a root is a folder on one of the mounts, or with `name` -1 a mount itself.
static bool is_place(const char *root, int mount, int name) {
  char end[32];
  snprintf(end, sizeof(end), name < 0 ? "/%s" : "/%s/%s", mounts[mount], name < 0 ? "" : names[name]);
  return odd_os_means(end, root);
}

static bool find_place(const char *root, int *mount, int *name) {
  for (*mount = 0; *mount < MOUNTS; ++*mount)
    for (*name = -1; *name < 2; ++*name)
      if (is_place(root, *mount, *name)) return true;
  return false;
}

// The real folder for a root. NULL if nothing with files is there.
static const char *files_at(const model *m, const char *root) {
  int mount, name;
  if (!find_place(root, &mount, &name)) return root;
  return m->mounted[mount] && name == m->name ? m->files : NULL;
}

static bool is_list(const char *path) {
  return strstr(path, "drafts/") && !strstr(path, ".lock") && !strstr(path, TLS_TEMP_SUFFIX);
}

// Whether a call that changes files comes too late.
static bool is_dead(sight *s) {
  if (s->dies_after && !--s->dies_after) s->dead = true;
  return s->dead;
}

static tls_os_status info_there(void *user, const char *root, const char *path, tls_os_info *out) {
  const sight *s = user;
  const model *m = s->m;
  int mount, name;
  const char *files = files_at(m, root);
  if (*path || !find_place(root, &mount, &name))
    return files ? m->inner.info(NULL, files, path, out) : TLS_OS_NOT_FOUND;
  if (m->blind == mount + 1) return TLS_OS_DENIED;
  bool there = files || (m->mounted[mount] && name < 0) || (m->strange[mount] && name <= 0);
  if (!there) return TLS_OS_NOT_FOUND;
  tls_os_status status = m->inner.info(NULL, m->files, "", out);
  out->device = (m->mounted[mount] ? DEVICE + m->device : STRANGER) + 100000 * (uint64_t)s->computer;
  out->file = name < 0 ? 1 : m->number; // On the strange disk too, as if both were the top of theirs.
  return status;
}

static tls_os_status list_there(void *user, const char *root, const char *path, const tls_os_list_desc *desc,
                                spfx_allocator a, tls_os_list *out) {
  const sight *s = user;
  const char *files = files_at(s->m, root);
  if (files) return s->m->inner.list(NULL, files, path, desc, a, out);
  *out = (tls_os_list){0};
  return TLS_OS_NOT_FOUND;
}

static tls_os_status read_there(void *user, const char *root, const char *path, size_t max_size,
                                spfx_allocator a, tls_os_data *out) {
  const sight *s = user;
  const char *files = files_at(s->m, root);
  bool fails = s->m->no_lists && is_list(path);
  if (files && !fails) return s->m->inner.read_file(NULL, files, path, max_size, a, out);
  *out = (tls_os_data){0};
  return fails ? TLS_OS_BUSY : TLS_OS_NOT_FOUND;
}

static tls_os_status folders_there(void *user, const char *root, const char *path) {
  sight *s = user;
  const char *files = files_at(s->m, root);
  if (is_dead(s)) return TLS_OS_FAILED;
  return files ? s->m->inner.make_folders(NULL, files, path) : TLS_OS_DENIED;
}

static tls_os_status write_there(void *user, const char *root, const char *path, const void *data,
                                 size_t size) {
  sight *s = user;
  const model *m = s->m;
  const char *files = files_at(m, root);
  if (is_dead(s)) return TLS_OS_FAILED;
  if (!files) return TLS_OS_NOT_FOUND;
  bool fails =
      (m->no_backup && strstr(path, PRJ_BACKUP_FOLDER)) || (m->no_writing && strstr(path, "drafts/"));
  return fails ? TLS_OS_DENIED : m->inner.write_file(NULL, files, path, data, size);
}

static tls_os_status rename_there(void *user, const char *root, const char *from, const char *to) {
  sight *s = user;
  const model *m = s->m;
  const char *files = files_at(m, root);
  if (is_dead(s)) return TLS_OS_FAILED;
  if (!files) return TLS_OS_NOT_FOUND;
  return m->no_replacing && !strcmp(to, ONE) ? TLS_OS_BUSY : m->inner.rename_file(NULL, files, from, to);
}

static tls_os_status remove_there(void *user, const char *root, const char *path) {
  sight *s = user;
  const model *m = s->m;
  const char *files = files_at(m, root);
  if (is_dead(s)) return TLS_OS_FAILED;
  if (!files) return TLS_OS_NOT_FOUND;
  return m->no_removing && is_list(path) ? TLS_OS_BUSY : m->inner.remove_path(NULL, files, path);
}

static tls_os_status sync_there(void *user, const char *root, const char *path) {
  const sight *s = user;
  const char *files = files_at(s->m, root);
  return files ? s->m->inner.sync_folder(NULL, files, path) : TLS_OS_NOT_FOUND;
}

static tls_os_status lock_there(void *user, const char *root, const char *path, tls_os_lock **out) {
  const sight *s = user;
  const char *files = files_at(s->m, root);
  *out = NULL;
  if (!files) return TLS_OS_NOT_FOUND;
  bool fails = s->m->no_locks && strstr(path, "drafts/");
  return fails ? TLS_OS_DENIED : s->m->inner.lock(NULL, files, path, out);
}

static uint64_t clock_of(void *user) {
  const sight *s = user;
  return s->m->inner.clock_ns(NULL) + s->m->clock_ns;
}

static tls_os os_of(sight *s) {
  tls_os os = s->m->inner;
  os.info = info_there;
  os.list = list_there;
  os.read_file = read_there;
  os.make_folders = folders_there;
  os.write_file = write_there;
  os.rename_file = rename_there;
  os.remove_path = remove_there;
  os.sync_folder = sync_there;
  os.lock = lock_there;
  os.clock_ns = clock_of;
  os.user = s;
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
  const sight *s = user;
  model *m = s->m;
  size_t used = strlen(m->heard);
  if (s->dead) return;
  snprintf(m->heard + used, sizeof(m->heard) - used, "%s: %s %s\n", diag->path ? diag->path : "",
           diag->message, diag->hint ? diag->hint : "");
}

static int number_in(const char *text, int slot) {
  char words[16];
  snprintf(words, sizeof(words), "%s = ", keys[slot % KEYS]);
  const char *at = strstr(text, words);
  return at ? (int)strtol(at + strlen(words), NULL, 10) : -1;
}

static bool is_below(const model *m, const char *folder, int slot, int number) {
  char words[32];
  bool found = false;
  snprintf(words, sizeof(words), "%s = %d\n", keys[slot % KEYS], number);
  files_in(m->files, folder, words, &found);
  return found;
}

static void choose(model *m, int number) {
  m->values[number].wanted = true;
  m->values[number].turn = ++m->turns;
}

static bool is_open(const model *m, int w) {
  return m->window[w].project != NULL;
}

// What the file said when a window last read it.
static int read_in(model *m, int w, int slot) {
  spfx_id doc = id_of(ids[slot / KEYS]);
  const doc_file *open = doc_file_find(spfx_project_store(m->window[w].project), doc);
  return open && open->saved ? number_in((const char *)open->saved, slot) : -1;
}

static bool holds(const prj_draft *draft, int slot, int number) {
  for (int i = 0; i < draft->items.count; i++) {
    const prj_draft_item *item = &draft->items.items[i];
    if (item->doc.value == id_of(ids[slot / KEYS]).value &&
        number_in((const char *)item->mine.bytes, slot) == number)
      return true;
  }
  return false;
}

// Whether a window has dealt with a list, so that its next one says so.
static bool took_in(const model *m, int w, uint64_t list) {
  const prj_draft_state *state = prj_draft_state_of(m->window[w].project);
  if (!state->lock) return false;
  bool found = state->list.path[0] && state->list.number == list;
  for (int i = 0; i < state->old.count; i++) found |= state->old.items[i].number == list;
  for (int i = 0; i < state->borrowed.count; i++) found |= state->borrowed.items[i].number == list;
  return found;
}

static void type_over(model *m, int w, int slot) {
  int number = m->shown[w][slot];
  value *v = &m->values[number];
  // Shown only because this window has not read the file again. If someone chose it since, that stands.
  if (number == read_in(m, w, slot) && number != m->disk[slot]) return;
  v->wanted = false;
  v->typed_over = true;
  v->over_by = w + 1;
  // Windows that know the folder by different numbers or IDs may take in the same list. Each has its edits
  // then.
  v->may_return = m->changes_id || !prj_in_place(m->window[w].project);
  for (int i = 0; i < WINDOWS; i++)
    if (i != w && is_open(m, i) && m->shown[i][slot] == m->shown[w][slot]) v->may_return = true;
  for (int i = 0; i < m->lists.count; i++) { // So may one that has closed since.
    const seen_list *list = &m->lists.items[i];
    if (!list->dealt_with && !took_in(m, w, list->number) && holds(&list->draft, slot, number))
      v->may_return = true;
  }
}

// What was typed over in a window is written down now, or never will be.
static void settle(model *m, int w, bool written) {
  for (int i = 0; i < m->next; i++) {
    value *v = &m->values[i];
    if (v->over_by != w + 1) continue;
    v->over_by = 0;
    v->may_return |= !written;
  }
}

// A window that knows the folder or its disk by another number has a claim of its own. If it takes in the
// lists now, it can't know what others replaced but haven't written down.
static void share(model *m, int w) {
  for (int i = 0; i < m->next; i++) {
    value *v = &m->values[i];
    if (!v->over_by || !is_open(m, v->over_by - 1)) continue;
    const sight *by = &m->sights[v->over_by - 1], *here = &m->sights[w];
    if (by->device != here->device || by->folder != here->folder) v->may_return = true;
  }
}

static void fail(model *m, const char *format, ...) {
  char why[256];
  va_list args;
  va_start(args, format);
  vsnprintf(why, sizeof(why), format, args);
  va_end(args);
  if (!m->bad) test_fail(__FILE__, __LINE__, "%s after:%s\nHeard:\n%s", why, m->trail, m->heard);
  m->bad = true;
}

static int value_at(model *m, int w, int slot) {
  return (int)value_in(&m->window[w], ids[slot / KEYS], keys[slot % KEYS]);
}

// Whether a value is where a person finds it.
static bool is_safe(const model *m, int slot, int number) {
  const value *v = &m->values[number];
  if (!v->wanted || v->may_go || m->disk[slot] == number) return true;
  for (int w = 0; w < WINDOWS; w++)
    if (is_open(m, w) && m->shown[w][slot] == number) return true;
  return is_below(m, PRJ_BACKUP_FOLDER, slot, number);
}

static void read_disk(model *m) {
  for (int slot = 0; slot < SLOTS; slot++) {
    int before = m->disk[slot], now = number_in(text_in(m->files, paths[slot / KEYS]), slot);
    m->disk[slot] = now;
    if (now == before) continue;
    // The edit was made to a file that said the same, so nobody can tell that it had changed in between.
    if (m->values[before].typed_over) m->values[before].wanted = false;
    if (!m->values[now].wanted && !m->values[now].may_return && !m->values[now].may_land)
      fail(m, "%d was taken back and is in the file", now);
  }
}

// ---- The lists ----

static bool has_named(const seen_list *by, const seen_list *list) {
  for (int i = 0; i < by->draft.taken.count; i++)
    if (by->draft.taken.items[i] == list->number) return true;
  return false;
}

static bool same_root(const char *a, const char *b) {
  int mount, name, mount_b, name_b;
  return a && b && find_place(a, &mount, &name) && find_place(b, &mount_b, &name_b) && mount == mount_b &&
         name == name_b;
}

// Whether a list was written for the folder that a window has open now, as far as that can be told: if its
// disk had another name then, the folder may as well have been a copy.
static bool is_of_this(const model *m, int w, const seen_list *list) {
  int mount, name;
  return same_root(list->draft.root, m->window[w].root) ||
         (list->folder == m->sights[w].folder && list->draft.root &&
          find_place(list->draft.root, &mount, &name) && m->mounted[mount]);
}

// Whether a list holds a value that a window may still put back though it was taken back somewhere: if no
// list says that it was dealt with, and it is said whose it is or who had dealt with it. One of this folder
// may also be named by another one, since that may have been a copy. Anything else must not return, whatever
// is said.
static bool may_come(const model *m, int w, int slot, int number, bool said) {
  for (int i = 0; i < m->lists.count; i++) {
    const seen_list *list = &m->lists.items[i];
    bool ours = is_of_this(m, w, list), named = false, settled = false;
    if (!holds(&list->draft, slot, number)) continue;
    for (int k = 0; k < m->lists.count; k++) {
      const seen_list *by = &m->lists.items[k];
      if (!has_named(by, list)) continue;
      named = true;
      settled |= !ours || is_of_this(m, w, by);
    }
    if (!settled && (named || said)) return true;
  }
  return false;
}

// Compares what a window shows with what it showed before, or with the file if it was just opened. A value
// may only give way to an older one if that is what the file says, or if something is said about it.
static void look(model *m, int w, bool opened) {
  read_disk(m);
  share(m, w);
  bool lent = strstr(m->heard, "were put back here."), dealt = strstr(m->heard, "had been dealt with in");
  for (int slot = 0; slot < SLOTS; slot++) {
    int now = value_at(m, w, slot), before = opened ? m->disk[slot] : m->shown[w][slot];
    bool silent = now != m->disk[slot] && !lent && !dealt && !strstr(m->heard, paths[slot / KEYS]);
    m->shown[w][slot] = now;
    if (now == before) continue;
    note(m, "(%d->%d%s)", before, now, now != m->disk[slot] ? "*" : "");
    // The file went away from this number and back to it. An edit made to it the first time still fits.
    bool again = m->values[before].typed_over && before == m->disk[slot];
    if (silent && !again && m->values[now].turn < m->values[before].turn)
      fail(m, "window %d shows %d in slot %d, and nothing was said of %d", w, now, slot, before);
    bool returns = now != m->disk[slot] && !m->values[now].wanted && !m->values[now].may_return;
    if (returns && (silent || !may_come(m, w, slot, now, lent || dealt)))
      fail(m, "window %d shows %d in slot %d, which was taken back", w, now, slot);
    m->values[now].may_return = true; // The person was told, and may well save it.
  }
}

static void check_dealt_with(model *m, const seen_list *list, const char *what) {
  for (int i = 0; i < list->draft.items.count; i++) {
    const prj_draft_item *item = &list->draft.items.items[i];
    for (int key = 0; key < KEYS; key++) {
      int slot = (item->doc.value == id_of(ids[1]).value ? KEYS : 0) + key;
      int mine = number_in((const char *)item->mine.bytes, slot),
          base = item->base.size ? number_in((const char *)item->base.bytes, slot) : -1;
      bool kept = mine == base || mine < 0 || is_safe(m, slot, mine);
      for (int k = 0; k < m->lists.count && !kept; k++)
        kept = !m->lists.items[k].dealt_with && holds(&m->lists.items[k].draft, slot, mine);
      if (!kept) fail(m, "a list with %d in slot %d %s", mine, slot, what);
    }
  }
}

static void free_lists(model *m) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  for (int i = 0; i < m->lists.count; i++) prj_draft_free(heap, &m->lists.items[i].draft);
  BAS_ARRAY_FREE(heap, &m->lists);
}

// Reads which lists there are after what window `w` did. Whatever is in one that went or is named now must be
// somewhere else.
static void check_lists(model *m, int w) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  model old = {.lists = {m->lists.items, m->lists.count, m->lists.capacity}};
  tls_os_list found;
  memset(&m->lists, 0, sizeof(m->lists));
  if (m->inner.list(NULL, m->window[0].user, "drafts", NULL, heap, &found) == TLS_OS_OK)
    for (int i = 0; i < found.count; i++) {
      const char *path = found.items[i].path;
      if (!is_list(path)) continue;
      seen_list list = {.number = strtoull(strrchr(path, '-') + 1, NULL, 16), .folder = m->sights[w].folder};
      for (int k = 0; k < old.lists.count; k++)
        if (old.lists.items[k].number == list.number) list.folder = old.lists.items[k].folder;
      tls_os_data data;
      CHECK_INT(m->inner.read_file(NULL, m->window[0].user, path, PRJ_DRAFT_LIMIT, heap, &data), TLS_OS_OK);
      CHECK(prj_draft_decode(heap, data.bytes, data.size, &list.draft));
      tls_os_data_free(heap, &data);
      BAS_PUSH(heap, &m->lists, list);
    }
  tls_os_list_free(&found);
  for (int i = 0; i < m->lists.count; i++)
    for (int n = 0; n < m->lists.count; n++)
      m->lists.items[n].dealt_with |= has_named(&m->lists.items[i], &m->lists.items[n]);
  for (int i = 0; i < old.lists.count; i++) {
    const seen_list *before = &old.lists.items[i], *now = NULL;
    for (int k = 0; k < m->lists.count; k++)
      if (m->lists.items[k].number == before->number) now = &m->lists.items[k];
    if (!before->dealt_with && (!now || now->dealt_with))
      check_dealt_with(m, before, now ? "is named" : "is gone");
  }
  free_lists(&old);
}

// ---- Steps ----

static void open_window(model *m, int w) {
  int mount = pick(m, MOUNTS);
  if (!m->mounted[mount] || m->blind == mount + 1) mount = !mount;
  if (!m->mounted[mount]) mount = !mount;
  if (m->blind == mount + 1) m->blind = 0;
  snprintf(m->window[w].root, sizeof(m->window[w].root), "%s/%s/%s", m->window[w].base, mounts[mount],
           names[m->name]);
  spfx_project_desc desc = {.root = m->window[w].root,
                            .user_dir = m->window[w].user,
                            .diag = {hear, &m->sights[w]},
                            .keep_unsaved = true};
  note(m, " open%d%s", w, mounts[mount]);
  m->window[w].project = prj_open_on(&desc, &m->window[w].os);
  if (m->window[w].project) {
    m->sights[w].folder = m->window[w].project->number;
    m->sights[w].device = m->window[w].project->device;
  }
  if (!m->window[w].project)
    fail(m, "window %d doesn't open", w);
  else if (!m->sights[w].dead)
    look(m, w, true);
}

static void set_value(model *m, int w, int slot) {
  int number = m->next++;
  note(m, " %d:slot%d=%d", w, slot, number);
  set_in(&m->window[w], ids[slot / KEYS], keys[slot % KEYS], number);
  type_over(m, w, slot);
  choose(m, number);
  m->shown[w][slot] = number;
}

// Undoes the last step, or throws away what is unsaved.
static void take_back(model *m, int w, int scene, bool undo) {
  fixture *f = &m->window[w];
  if (undo ? !spfx_doc_undo(spfx_project_store(f->project), (spfx_id){0})
           : !spfx_project_revert(f->project, id_of(ids[scene]), "Take back"))
    return;
  note(m, undo ? " %d:undo" : " %d:back%d", w, scene);
  for (int i = 0; i < SLOTS; i++) {
    int now = value_at(m, w, i);
    if (now == m->shown[w][i]) continue;
    type_over(m, w, i);
    if (now != read_in(m, w, i)) choose(m, now); // Else it is only what the file said.
    note(m, "(%d->%d)", m->shown[w][i], now);
    m->shown[w][i] = now;
  }
}

static void save(model *m, int w) {
  note(m, " %d:save", w);
  bool saved = spfx_project_save(m->window[w].project);
  if (!saved) note(m, "(failed)");
  if (m->sights[w].dead) return;
  if (saved && !m->no_writing) settle(m, w, true);
  look(m, w, false);
}

static void change_outside(model *m, int scene) {
  char text[256];
  int first = scene * KEYS, slot = first + pick(m, KEYS);
  m->values[m->disk[slot]].wanted = false;
  m->values[m->disk[slot]].typed_over = true;
  m->disk[slot] = m->next++;
  choose(m, m->disk[slot]);
  note(m, " outside%d=%d", slot, m->disk[slot]);
  snprintf(text, sizeof(text), "%sspeed = %d\nsize = %d\n", heads[scene], m->disk[first], m->disk[first + 1]);
  put_bytes(m->files, paths[scene], text, strlen(text));
}

static void update(model *m, int w) {
  note(m, " %d:update", w);
  if (pick(m, 2)) prj_sync(m->window[w].project, (const char *const[]){""}, 1);
  spfx_project_update(m->window[w].project);
  if (!m->sights[w].dead) look(m, w, false);
}

// What only this window has is lost, and nobody can do anything about it.
static void lose_unsaved(model *m, int w) {
  for (int slot = 0; slot < SLOTS; slot++)
    if (m->shown[w][slot] != m->disk[slot]) m->values[m->shown[w][slot]].may_go = true;
}

static void close_window(model *m, int w) {
  note(m, " close%d", w);
  share(m, w);
  // The user folder can't be written, and its project folder isn't there for copies any more.
  if (m->no_writing && !prj_in_place(m->window[w].project)) lose_unsaved(m, w);
  spfx_project_close(m->window[w].project);
  m->window[w].project = NULL;
  if (m->sights[w].dead)
    lose_unsaved(m, w);
  else
    settle(m, w, !m->no_writing);
}

// The program ended without a word, perhaps in the middle of a step. What only it had is lost.
static void crash(model *m, int w) {
  note(m, " crash%d", w);
  m->sights[w].dead = true;
  read_disk(m);
  // The next open finishes a save that got far enough, whatever was typed since.
  for (int slot = 0; slot < SLOTS; slot++)
    if (m->shown[w][slot] != m->disk[slot] && is_below(m, "scenes", slot, m->shown[w][slot]))
      m->values[m->shown[w][slot]].may_land = true;
  settle(m, w, false);
  if (is_open(m, w)) close_window(m, w);
  m->sights[w].dead = false;
  m->sights[w].dies_after = 0;
}

static void change_failures(model *m) {
  m->no_lists = !pick(m, 4);
  m->no_locks = !pick(m, 6);
  m->no_backup = !pick(m, 3);
  m->no_removing = !pick(m, 3);
  m->no_writing = !m->no_backup && !pick(m, 4); // With both there is nowhere left to keep anything.
  m->no_replacing = !pick(m, 4);
  m->blind = pick(m, 3) ? 0 : 1 + pick(m, MOUNTS);
  m->clock_ns += (uint64_t)pick(m, 3) * 1000000000;
  note(m, " [%s%s%s%s%s%s%s]", m->no_lists ? "lists " : "", m->no_locks ? "locks " : "",
       m->no_backup ? "backup " : "", m->no_removing ? "removing " : "", m->no_writing ? "writing " : "",
       m->no_replacing ? "replacing " : "", m->blind ? "blind " : "");
}

// Something happens to the folder or its disk, whether it is open or not.
static void travel(model *m) {
  int mount = pick(m, MOUNTS);
  bool back = !pick(m, 3);
  switch (pick(m, 6)) {
  case 0: m->name = !m->name; break;
  case 1: // Replaced by a copy, which may get a number that was free.
    m->number = 7 + (uint64_t)pick(m, 3);
    break;
  case 2: m->device++; break;
  case 3:
  case 4: // Moved to another disk, or back from there.
    m->device = back ? 0 : m->device + 1;
    m->number = back ? 7 : m->number + 1;
    m->mounted[mount] = true;
    m->mounted[!mount] = m->strange[mount] = false;
    m->strange[!mount] = pick(m, 2);
    break;
  default:
    m->mounted[mount] = true;
    m->mounted[!mount] = !pick(m, 3);
    m->strange[!mount] = !m->mounted[!mount] && pick(m, 2);
    m->strange[mount] = false;
    break;
  }
  note(m, " <%s%s%s%s as %s, folder %d of disk %d>", m->mounted[0] ? "a" : "", m->mounted[1] ? "b" : "",
       m->strange[0] ? " strange a" : "", m->strange[1] ? " strange b" : "", names[m->name], (int)m->number,
       (int)m->device);
}

static void change_id(model *m) {
  char text[256];
  m->other_id = !m->other_id;
  note(m, " <id %d>", m->other_id);
  snprintf(text, sizeof(text), "spfx = \"project 1\"\nid = \"%s\"\nname = \"Test\"\n",
           m->other_id ? "1fv4dk79q9g9" : PROJECT_ID);
  put_bytes(m->files, PRJ_FILE, text, strlen(text));
}

// What happens in a run.
typedef struct theme {
  bool fails, travels, crashes;
} theme;

static void act(model *m, int w) {
  int slot = pick(m, SLOTS);
  if (!is_open(m, w)) {
    open_window(m, w);
    return;
  }
  switch (pick(m, 10)) {
  case 0:
  case 1:
  case 2: set_value(m, w, slot); break;
  case 3: take_back(m, w, slot / KEYS, pick(m, 2)); break;
  case 4: save(m, w); break;
  case 5: change_outside(m, slot / KEYS); break;
  case 6:
  case 7: update(m, w); break;
  default: close_window(m, w); break;
  }
}

static void step(model *m, const theme *t) {
  int w = pick(m, WINDOWS);
  m->heard[0] = 0;
  if (t->fails && !pick(m, 5)) change_failures(m);
  if (t->travels && !pick(m, 6)) travel(m);
  if (m->changes_id && !pick(m, 8)) change_id(m);
  if (!pick(m, 3)) m->clock_ns += 1500000000;
  bool crashes = t->crashes && !pick(m, 8);
  if (crashes) m->sights[w].dies_after = 1 + pick(m, 14);
  act(m, w);
  if (crashes) crash(m, w);
  read_disk(m);
  check_lists(m, w);
  // What was written before the save may say that this is unsaved, until a window sees that the file has it.
  for (int slot = 0; slot < SLOTS && crashes; slot++)
    for (int i = 0; i < m->lists.count; i++)
      if (!m->lists.items[i].dealt_with && holds(&m->lists.items[i].draft, slot, m->disk[slot]))
        m->values[m->disk[slot]].may_return = true;
}

// What became of every value, once nothing fails any more and one window has the claim.
static void check_all(model *m, const theme *t) {
  for (int w = 0; w < WINDOWS; w++)
    if (is_open(m, w)) {
      close_window(m, w);
      check_lists(m, w);
    }
  m->no_lists = m->no_locks = m->no_backup = m->no_removing = m->no_writing = m->no_replacing = false;
  m->blind = 0;
  m->heard[0] = 0;
  note(m, " |");
  open_window(m, 0);
  if (m->bad) return;
  for (int i = 1; i < m->next; i++) {
    bool safe = false;
    for (int slot = 0; slot < SLOTS; slot++) safe |= is_safe(m, slot, i);
    if (!safe) fail(m, "%d is gone", i);
  }
  save(m, 0);
  close_window(m, 0);
  m->heard[0] = 0;
  open_window(m, 0);
  for (int s = 0; s < SCENES; s++)
    if (dirty_in(&m->window[0], ids[s])) fail(m, "scene %d is unsaved after the last save", s);
  if (*m->heard) fail(m, "something is said again");
  close_window(m, 0);
  check_lists(m, 0);
  if (!t->travels && !m->changes_id && m->lists.count) // Else those of other folders stay.
    fail(m, "%d lists are left", m->lists.count);
}

static bool run(uint64_t seed) {
  theme t = {.fails = seed & 1, .travels = seed & 2, .crashes = seed & 4};
  model *m = calloc(1, sizeof(*m));
  CHECK(m != NULL);
  fixture *first = &m->window[0];
  fixture_new(first, "random");
  snprintf(m->files, sizeof(m->files), "%s", first->root);
  m->inner = tls_os_system();
  m->changes_id = !t.travels && (seed & 8); // With another number too nothing says whose lists they are.
  m->number = 7;
  m->mounted[0] = true;
  m->next = 1;
  for (int slot = 0; slot < SLOTS; slot++) choose(m, m->disk[slot] = m->next++);
  for (int s = 0; s < SCENES; s++) {
    char text[256];
    snprintf(text, sizeof(text), "%sspeed = %d\nsize = %d\n", heads[s], m->disk[s * KEYS],
             m->disk[s * KEYS + 1]);
    put_bytes(m->files, paths[s], text, strlen(text));
  }
  for (int i = 0; i < MOUNTS; i++) // So that the system can tell what their full paths are.
    for (int k = 0; k < 2; k++) {
      char place[16];
      snprintf(place, sizeof(place), "%s/%s", mounts[i], names[k]);
      CHECK_INT(m->inner.make_folders(NULL, first->base, place), TLS_OS_OK);
    }
  for (int w = 0; w < WINDOWS; w++) {
    if (w) m->window[w] = *first;
    m->sights[w] = (sight){.m = m, .computer = t.travels && (seed & 8) && w == WINDOWS - 1};
  }
  for (int w = 0; w < WINDOWS; w++) m->window[w].os = os_of(&m->sights[w]);
  m->seed = seed * 7919 + 13;
  for (int i = 0; i < STEPS && !m->bad; i++) step(m, &t);
  if (!m->bad) check_all(m, &t);
  bool good = !m->bad;
  if (!good) printf("seed %llu\n", (unsigned long long)seed);
  for (int w = 0; w < WINDOWS; w++) {
    spfx_project_close(m->window[w].project);
    m->window[w].project = NULL;
  }
  free_lists(m);
  fixture_end(first);
  free(m);
  return good;
}

// Three tests, because they take the longest and the parts of the program (test_main.c) run side by side:
// their names follow each other, so each is in another part. If SPFX_TEST_SEEDS, SPFX_TEST_FROM or
// SPFX_TEST_SEED says how many to play, from which on or which one, the first does that and the others
// nothing.
static void play(int third) {
  const char *many = getenv("SPFX_TEST_SEEDS"), *from = getenv("SPFX_TEST_FROM"),
             *one = getenv("SPFX_TEST_SEED");
  bool chosen = many || from || one;
  int first = one ? atoi(one) : from ? atoi(from) : chosen ? 0 : third * (RUNS / 3);
  int runs = one ? 1 : many ? atoi(many) : chosen ? RUNS : RUNS / 3;
  for (int i = first; i < first + runs && (!chosen || !third); i++)
    if (!run((uint64_t)i)) break;
}

TEST(random_windows_never_lose_a_value_1) {
  play(0);
}

TEST(random_windows_never_lose_a_value_2) {
  play(1);
}

TEST(random_windows_never_lose_a_value_3) {
  play(2);
}
