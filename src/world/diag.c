#include "world/wld_internal.h"

#include <stdio.h>

#define DIAG_MAX_SEEN  4096u // Different problems told before the world stops; a flood of them helps nobody.
#define DIAG_MAX_PATHS 8192u
#define DIAG_MAX_PATH  1024u // Bytes kept of a path.
#define DIAG_DEAD      256u  // Despawns remembered.
#define DIAG_RECENT    64u

typedef struct diag_death {
  spfx_entity entity;
  char name[40];
  const char *path;
  int line;
} diag_death;

struct wld_diag {
  spfx_diag_sink sink;
  spfx_author author; // Its path is one of `paths`.
  bas_map seen;       // Hash of code, path and line.
  bool full;
  bas_arena texts;
  bas_map paths; // Hash -> the copy of a path.
  struct {
    const char *given, *kept;
  } recent[DIAG_RECENT]; // __FILE__ is the same pointer every time, so most look-ups end here.
  diag_death *deaths;    // A ring.
  uint32_t death_count;
};

void wld_diag_create(spfx_world *w, spfx_diag_sink sink) {
  w->diag = BAS_NEW(w->allocator, wld_diag);
  w->diag->sink = sink;
  bas_map_init(&w->diag->seen, w->allocator);
  bas_map_init(&w->diag->paths, w->allocator);
  bas_arena_init(&w->diag->texts, w->allocator, 4096);
}

void wld_diag_destroy(spfx_world *w) {
  wld_diag *d = w->diag;
  bas_map_free(&d->seen);
  bas_map_free(&d->paths);
  bas_arena_free(&d->texts);
  BAS_FREE_ARRAY(w->allocator, d->deaths, DIAG_DEAD);
  BAS_DELETE(w->allocator, d);
  w->diag = NULL;
}

// The longest start of a text that fits in `max` bytes without splitting a character.
static size_t cut(const char *text, size_t length, size_t max) {
  if (length <= max) return length;
  while (max && ((unsigned char)text[max] & 0xc0) == 0x80) max--;
  return max;
}

static void put_text(char *out, size_t size, const char *text) {
  size_t length = cut(text, strlen(text), size - 1);
  memcpy(out, text, length);
  out[length] = 0;
}

// ---- Authors ----

// The world's own copy of a path. The given one may belong to code that is unloaded later.
static const char *keep_path(wld_diag *d, const char *path) {
  if (!path) return NULL;
  uint32_t at = (uint32_t)bas_hash_u64((uint64_t)(uintptr_t)path) % DIAG_RECENT;
  if (d->recent[at].given == path && strcmp(d->recent[at].kept, path) == 0) return d->recent[at].kept;
  spfx_str text = {path, cut(path, strlen(path), DIAG_MAX_PATH)};
  uint64_t key = bas_hash_str(text), found = 0;
  for (;; key++) {
    if (!key) continue;
    if (!bas_map_get(&d->paths, key, &found)) break;
    if (bas_str_eq(bas_str((const char *)(uintptr_t)found), text)) break;
    found = 0;
  }
  if (!found) {
    if (d->paths.count >= DIAG_MAX_PATHS) return NULL;
    found = (uint64_t)(uintptr_t)bas_arena_strdup(&d->texts, text);
    bas_map_set(&d->paths, key, found);
  }
  d->recent[at].given = path;
  return d->recent[at].kept = (const char *)(uintptr_t)found;
}

spfx_author spfx_author_begin(spfx_world *w, spfx_author author) {
  spfx_author previous = w->diag->author;
  author.path = keep_path(w->diag, author.path);
  w->diag->author = author;
  return previous;
}

void spfx_author_end(spfx_world *w, spfx_author previous) {
  w->diag->author = previous;
}

void wld_site(const spfx_world *w, const char **file, int *line) {
  const spfx_author *author = &w->diag->author;
  if (author->kind == SPFX_AUTHOR_NONE) {
    *file = keep_path(w->diag, *file);
  } else {
    *file = author->path;
    *line = author->line;
  }
}

static wld_site_label site_label(const char *path, int line) {
  wld_site_label label = {"Something"};
  if (!path) return label;
  const char *name = path;
  for (const char *c = path; *c; c++)
    if ((*c == '/' || *c == '\\') && c[1]) name = c + 1;
  put_text(label.text, sizeof(label.text) - 12, name); // Room for a colon and any line number.
  size_t used = strlen(label.text);
  if (line > 0) snprintf(label.text + used, sizeof(label.text) - used, ":%d", line);
  return label;
}

wld_site_label wld_site_text(const spfx_world *w, const char *file, int line) {
  static const char *const names[] = {
      [SPFX_AUTHOR_SCRIPT] = "A script",        [SPFX_AUTHOR_SHEET] = "An event sheet",
      [SPFX_AUTHOR_BEHAVIOR] = "A behavior",    [SPFX_AUTHOR_PHYSICS] = "Physics",
      [SPFX_AUTHOR_ANIMATION] = "An animation", [SPFX_AUTHOR_LOAD] = "Loading",
      [SPFX_AUTHOR_NETWORK] = "The network",    [SPFX_AUTHOR_EDITOR] = "The editor"};
  wld_site(w, &file, &line);
  wld_site_label label = site_label(file, line);
  uint32_t kind = (uint32_t)w->diag->author.kind;
  if (!file && kind < sizeof(names) / sizeof(names[0]) && names[kind])
    put_text(label.text, sizeof(label.text), names[kind]);
  return label;
}

wld_site_label wld_entity_text(const spfx_world *w, uint32_t slot) {
  wld_site_label label = {"an unnamed entity"};
  const char *name = wld_name_at(w, slot);
  if (!*name) return label;
  label.text[0] = '"';
  put_text(label.text + 1, sizeof(label.text) - 2, name);
  size_t used = strlen(label.text);
  label.text[used] = '"';
  label.text[used + 1] = 0;
  return label;
}

// ---- Reports ----

// True the first time. Which problems were told is kept as hashes only, and up to a limit. Without a line to
// tell two mistakes apart, what the message is about does.
static bool first_time(wld_diag *d, const char *code, const char *path, int line, const char *message) {
  uint64_t key = bas_hash_str(bas_str(path));
  if (!path || line <= 0) key = bas_hash(message, strlen(message), key);
  key = bas_hash(&line, sizeof(line), key);
  key = bas_hash(code, strlen(code), key);
  if (!key) key = 1;
  if (bas_map_get(&d->seen, key, NULL)) return false;
  if (d->seen.count < DIAG_MAX_SEEN) {
    bas_map_set(&d->seen, key, 1);
    return true;
  }
  if (d->full) return false;
  d->full = true;
  bas_report(d->sink,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "world.too-many-problems",
                         .hint = "Fix the problems listed so far first."},
             "The world has found %u different problems and won't list more.", DIAG_MAX_SEEN);
  return false;
}

static void deliver(const spfx_world *w, const char *code, spfx_entity entity, const char *path, int line,
                    const char *hint, const char *message) {
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = code,
                    .hint = hint,
                    .path = path,
                    .object = w->diag->author.object,
                    .entity = entity,
                    .line = path ? line : 0};
  uint32_t slot;
  if (!diag.object.value && wld_find(w, entity, &slot)) diag.object = wld_record_at(w, slot)->stable_id;
  bas_report(w->diag->sink, diag, "%s", message);
}

void wld_report(const spfx_world *w, const char *code, spfx_entity entity, const char *file, int line,
                const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  wld_site(w, &file, &line);
  if (first_time(w->diag, code, file, line, message)) deliver(w, code, entity, file, line, hint, message);
}

void wld_report_always(const spfx_world *w, const char *code, spfx_entity entity, const char *file, int line,
                       const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  wld_site(w, &file, &line);
  deliver(w, code, entity, file, line, hint, message);
}

// ---- The dead ----

void wld_despawn_note(spfx_world *w, uint32_t slot, const char *file, int line) {
  wld_diag *d = w->diag;
  if (!d->deaths) d->deaths = BAS_NEW_ARRAY(w->allocator, diag_death, DIAG_DEAD);
  diag_death *death = &d->deaths[d->death_count++ % DIAG_DEAD];
  wld_site(w, &file, &line);
  death->entity = wld_handle_at(w, slot);
  death->path = file;
  death->line = line;
  put_text(death->name, sizeof(death->name), wld_name_at(w, slot));
}

static const diag_death *find_death(const wld_diag *d, spfx_entity e) {
  for (uint32_t i = 0; d->deaths && i < DIAG_DEAD; i++)
    if (d->deaths[i].entity.id == e.id) return &d->deaths[i];
  return NULL;
}

void wld_dead_write(const spfx_world *w, spfx_entity e, const char *file, int line, const char *doing) {
  wld_site_label who = wld_site_text(w, file, line);
  if (!e.id) {
    wld_report(w, "world.no-entity", e, file, line,
               "Keep the handle that spawning or finding returned, and check that it isn't zero.",
               "%s %s no entity: the handle is zero.", who.text, doing);
    return;
  }
  if ((e.id & WLD_SERIAL_BITS) != (uint64_t)w->serial << WLD_SERIAL_SHIFT) {
    wld_report(w, "world.other-world", e, file, line, "Use a handle only with the world that gave it out.",
               "%s %s an entity of another world.", who.text, doing);
    return;
  }
  const char *hint = "Check spfx_alive first.";
  const diag_death *death = find_death(w->diag, e);
  if (!death) {
    wld_report(w, "world.dead-entity", e, file, line, hint, "%s %s an entity that no longer exists.",
               who.text, doing);
    return;
  }
  const char *quote = death->name[0] ? "\"" : "";
  wld_report(w, "world.dead-entity", e, file, line, hint, "%s %s %s%s%s, which %s despawned.", who.text,
             doing, quote, death->name[0] ? death->name : "an entity", quote,
             site_label(death->path, death->line).text);
}
