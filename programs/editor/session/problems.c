// What went wrong and what scripts print, one line for each thing however often it happens.
#include "internal.h"

#include <spfx/app.h>
#include <stdarg.h>

#define MOST_PROBLEMS 1000

static uint64_t mix(uint64_t sum, const void *data, size_t size) {
  for (const unsigned char *c = data, *end = c + size; c < end; c++) sum = (sum ^ *c) * 0x100000001b3u;
  return sum;
}

static uint64_t mix_text(uint64_t sum, const char *text) {
  return text ? mix(sum, text, strlen(text) + 1) : mix(sum, "", 1);
}

static void free_fix(ses_session *ses, ses_known *p) {
  ses_copy_free(ses->allocator, p->fix);
  ses_copy_free(ses->allocator, p->fix_key);
  ses_copy_free(ses->allocator, p->fix_name);
  p->fix = p->fix_key = p->fix_name = NULL;
  p->fix_known = false;
}

static void free_problem(ses_session *ses, ses_known *p) {
  ses_copy_free(ses->allocator, p->code);
  ses_copy_free(ses->allocator, p->what);
  ses_copy_free(ses->allocator, p->hint);
  ses_copy_free(ses->allocator, p->path);
  free_fix(ses, p);
}

static void drop(ses_session *ses, size_t i) {
  free_problem(ses, &ses->problems.items[i]);
  memmove(&ses->problems.items[i], &ses->problems.items[i + 1],
          (ses->problems.count - i - 1) * sizeof(ses_known));
  ses->problems.count--;
  ses->outline++;
}

static void replace(ses_session *ses, char **at, const char *text) {
  if (*at && text && !strcmp(*at, text)) return;
  char *copy = ses_copy(ses->allocator, text);
  ses_copy_free(ses->allocator, *at);
  *at = copy;
}

// The script runtime tells what goes wrong in every tick once, and then how often it did, once a second.
static int repeats_of(const spfx_diag *d) {
  int more = 0;
  return d->message && sscanf(d->message, "The same thing happened %d more time", &more) == 1 ? more : 0;
}

// The first quoted words of a sentence, with their quotes.
static size_t quote_in(const char *text, const char **out) {
  const char *from = text ? strchr(text, '"') : NULL, *to = from ? strchr(from + 1, '"') : NULL;
  *out = from;
  return to ? (size_t)(to - from) + 1 : 0;
}

// A bad value is noticed twice: when the document is read, which knows the line, and when it is made into a
// scene.
static bool said_with_line(const ses_session *ses, const spfx_diag *d) {
  if (!d->message || !d->code ||
      (strcmp(d->code, "import.scene-value") != 0 && strcmp(d->code, "import.scene-tag") != 0))
    return false;
  for (size_t i = 0; i < ses->problems.count; i++) {
    const ses_known *p = &ses->problems.items[i];
    const char *key;
    if (p->object.value != d->object.value || !p->code || strcmp(p->code, "document.value") != 0) continue;
    size_t size = quote_in(p->what, &key);
    if (!size) continue;
    for (const char *at = d->message; (at = strchr(at, '"')); at++)
      if (!strncmp(at, key, size)) return true;
  }
  return false;
}

void ses_problem_add(ses_session *ses, ses_origin origin, const spfx_diag *d) {
  if (origin == SES_FROM_PROJECT && said_with_line(ses, d)) return;
  bool printed = d->severity == SPFX_NOTE;
  uint64_t key = mix(0xcbf29ce484222325u, &origin, sizeof(origin));
  key = mix(key, &d->severity, sizeof(d->severity));
  key = mix(key, &d->asset, sizeof(d->asset));
  key = mix(key, &d->object, sizeof(d->object));
  key = mix(key, &d->line, sizeof(d->line));
  key = mix_text(mix_text(key, d->code), d->path);
  // The same line fails with other numbers in its message every time, and for every enemy that runs it.
  if (!d->line || printed) key = mix_text(key, d->message);

  size_t i = 0;
  while (i < ses->problems.count && ses->problems.items[i].key != key) i++;
  int more = origin == SES_FROM_GAME && !printed ? repeats_of(d) : 0;
  if (more > 0) { // About something the person may have cleared away since.
    if (i < ses->problems.count)
      ses->problems.items[i].count += more < INT32_MAX - ses->problems.items[i].count ? more : 0;
    return;
  }
  if (i == ses->problems.count) {
    if (i >= MOST_PROBLEMS) { // What was printed goes first, then the oldest.
      size_t old = 0;
      while (old < i && ses->problems.items[old].severity != SPFX_NOTE) old++;
      drop(ses, old < i ? old : 0);
      i--;
    }
    SES_PUSH(ses->allocator, &ses->problems,
             (ses_known){.key = key, .origin = origin, .severity = d->severity});
    ses->outline++;
  }
  ses_known *p = &ses->problems.items[i];
  // The project says the same thing again each time it looks. Only in a game does it happen again.
  p->count = origin == SES_FROM_GAME ? p->count + (p->count < INT32_MAX) : 1;
  p->time = origin == SES_FROM_GAME && ses->app ? spfx_time(ses->app) - ses->game.started : 0;
  if (!(p->time > 0)) p->time = 0;
  p->seen = ses->events;
  p->line = d->line;
  p->file = d->asset;
  p->object = d->object;
  replace(ses, &p->code, d->code);
  replace(ses, &p->what, d->message ? d->message : "Something went wrong.");
  replace(ses, &p->hint, d->hint);
  replace(ses, &p->path, d->path);
  if (d->entity.id && origin == SES_FROM_GAME && ses_running(ses))
    p->item = ses_item_of(ses, d->entity);
  else if (d->object.value && d->asset.value == ses->scene.value)
    p->item = (ses_item){.id = d->object};
}

void ses_say(ses_session *ses, spfx_severity severity, const char *code, const char *hint, const char *format,
             ...) {
  char message[512];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  ses_problem_add(ses, SES_FROM_PROJECT,
                  &(spfx_diag){.severity = severity, .code = code, .message = message, .hint = hint});
}

// An error is followed by one note, with its code, for each place it was called from. Nobody printed those.
static bool follows_error(const ses_session *ses, const spfx_diag *diag) {
  if (diag->severity != SPFX_NOTE || !diag->code) return false;
  for (size_t i = 0; i < ses->problems.count; i++) {
    const ses_known *p = &ses->problems.items[i];
    if (p->severity != SPFX_NOTE && p->code && !strcmp(p->code, diag->code)) return true;
  }
  return false;
}

static void game_diag(void *user, const spfx_diag *diag) {
  if (!follows_error(user, diag)) ses_problem_add(user, SES_FROM_GAME, diag);
}

spfx_diag_sink ses_diag(ses_session *ses) {
  return (spfx_diag_sink){game_diag, ses};
}

void ses_problems_clear(ses_session *ses, ses_origin origin) {
  for (size_t i = ses->problems.count; i-- > 0;)
    if (ses->problems.items[i].origin == origin) drop(ses, i);
}

// Whether what was said about an object is looked at again when this key changes. What isn't has to stay.
static bool is_about(const ses_known *p, const char *key) {
  const char *code = p->code ? p->code : "";
  if (!strcmp(code, "import.scene-name")) return !strcmp(key, "name");
  if (!strcmp(code, "import.scene-tag")) return !strcmp(key, "tags");
  if (!strcmp(code, "import.scene-script")) return !strncmp(key, "script.", 7);
  bool component = !strcmp(code, "import.scene-unknown-component");
  if (!component && strcmp(code, "import.scene-value") != 0 && strcmp(code, "document.value") != 0 &&
      strcmp(code, "import.scene-unknown-field") != 0)
    return true;
  // The others quote a key. An edit may be about all of a component, and so may the sentence.
  size_t size = strlen(key);
  if (!size) return false; // A comment changed, and no sentence is about that.
  for (const char *at = p->what; (at = strchr(at, '"')); at++) {
    const char *word = at + 1;
    if (!strncmp(word, key, size) && (word[size] == '"' || word[size] == '.')) return true;
    size_t quoted = strcspn(word, "\"");
    if (component && !strncmp(word, key, quoted) && key[quoted] == '.') return true;
  }
  return false;
}

void ses_problems_forget(ses_session *ses, const spfx_doc_edit *edit) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    if (p->origin == SES_FROM_PROJECT && p->file.value == edit->at.doc.value &&
        p->object.value == edit->at.object.value &&
        (edit->kind != SPFX_DOC_EDIT_SET || is_about(p, edit->key)))
      drop(ses, i);
  }
}

void ses_problems_forget_file(ses_session *ses, spfx_id file) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    if (p->origin == SES_FROM_PROJECT && p->file.value == file.value && p->seen < ses->events) drop(ses, i);
  }
}

void ses_problems_forget_code(ses_session *ses, const char *code) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    if (p->origin == SES_FROM_PROJECT && p->code && !strcmp(p->code, code)) drop(ses, i);
  }
}

// Those of a scene that was still being opened didn't belong to a thing yet.
void ses_problems_place(ses_session *ses) {
  for (size_t i = 0; i < ses->problems.count; i++) {
    ses_known *p = &ses->problems.items[i];
    if (p->origin == SES_FROM_PROJECT && p->object.value && p->file.value == ses->scene.value)
      p->item = (ses_item){.id = p->object};
  }
  ses->outline++;
}

void ses_problems_refresh(ses_session *ses) {
  for (size_t i = 0; i < ses->problems.count; i++) free_fix(ses, &ses->problems.items[i]);
}

void ses_problems_free(ses_session *ses) {
  for (size_t i = 0; i < ses->problems.count; i++) free_problem(ses, &ses->problems.items[i]);
  SES_FREE(ses->allocator, &ses->problems);
}

int ses_problems_of(const ses_session *ses, ses_item item) {
  int count = 0;
  if (!item.id.value && !item.entity.id) return 0;
  for (size_t i = 0; i < ses->problems.count; i++) {
    const ses_known *p = &ses->problems.items[i];
    count += p->severity != SPFX_NOTE && ses_same(p->item, item);
  }
  return count;
}

// ---- A likely replacement for a file that is missing ----

static size_t smaller(size_t a, size_t b) {
  return a < b ? a : b;
}

// How many letters have to change to turn one word into another.
static size_t apart(const char *a, const char *b) {
  size_t row[64], n = strlen(b);
  if (n >= 64 || strlen(a) >= 64) return SIZE_MAX;
  for (size_t k = 0; k <= n; k++) row[k] = k;
  for (size_t i = 1; a[i - 1]; i++) {
    size_t corner = row[0];
    row[0] = i;
    for (size_t k = 1; k <= n; k++) {
      size_t above = row[k];
      row[k] = smaller(smaller(above, row[k - 1]) + 1, corner + (a[i - 1] != b[k - 1]));
      corner = above;
    }
  }
  return row[n];
}

static const char *file_name(const char *path) {
  const char *slash = strrchr(path, '/');
  return slash ? slash + 1 : path;
}

static bool closest_file(const ses_session *ses, const char *wanted, spfx_asset_info *best) {
  const char *name = file_name(wanted), *ending = strrchr(name, '.');
  if (!ending) return false;
  const char *stem = ses_file_stem(ses, name);
  size_t files = spfx_project_assets(ses->project, NULL, 0), least = SIZE_MAX;
  spfx_id *ids = ses_arena_alloc(ses->frame, files * sizeof(*ids));
  files = spfx_project_assets(ses->project, ids, files);
  for (size_t i = 0; i < files; i++) {
    spfx_asset_info info;
    if (!spfx_project_asset(ses->project, ids[i], &info) || info.missing) continue;
    const char *other = file_name(info.path), *dot = strrchr(other, '.');
    if (!dot || strcmp(dot, ending) != 0) continue;
    const char *other_stem = ses_file_stem(ses, other);
    size_t score = apart(stem, other_stem);
    if (!strcmp(other, name))
      score = 0; // The same file somewhere else.
    else if (strlen(stem) >= 3 && strstr(other_stem, stem))
      score = 1;
    else if (score > strlen(stem) / 3)
      continue;
    if (score >= least) continue;
    least = score;
    *best = info;
  }
  return least != SIZE_MAX;
}

// The field of a component that a word nobody knows was most likely meant to be. One that has a value already
// can't be meant.
static void find_field(ses_session *ses, ses_known *p, spfx_at at) {
  // The sentence names the thing too, so the key is the one of its keys that is quoted.
  size_t count = spfx_doc_keys(ses->store, at, NULL, 0);
  const char **keys = ses_arena_alloc(ses->frame, count * sizeof(*keys)), *key = NULL;
  spfx_doc_keys(ses->store, at, keys, count);
  for (size_t i = 0; i < count && !key; i++)
    if (strstr(p->what, ses_text(ses->frame, "\"%s\"", keys[i]))) key = ses_text(ses->frame, "%s", keys[i]);
  const char *dot = key ? strrchr(key, '.') : NULL;
  if (!dot) return;
  const char *component = ses_text(ses->frame, "%.*s", (int)(dot - key), key);
  spfx_type id = spfx_registry_find(ses->registry, component);
  const spfx_type_info *type = id ? spfx_registry_type(ses->registry, id) : NULL;
  const char *best = NULL;
  size_t least = strlen(dot + 1) / 3 + 1;
  for (uint32_t i = 0; type && i < type->field_count; i++) {
    const spfx_field_info *field = &type->fields[i];
    size_t score = apart(dot + 1, field->name);
    if (field->flags & SPFX_FIELD_TRANSIENT || score >= least ||
        spfx_doc_get(ses->store, at, ses_text(ses->frame, "%s.%s", component, field->name)))
      continue;
    least = score;
    best = field->name;
  }
  if (!best) return;
  p->fix = ses_copy(ses->allocator, ses_text(ses->frame, "Use %s", best));
  p->fix_key = ses_copy(ses->allocator, key);
  p->fix_name = ses_copy(ses->allocator, ses_text(ses->frame, "%s.%s", component, best));
}

static void find_fix(ses_session *ses, ses_known *p) {
  p->fix_known = true;
  if (p->origin != SES_FROM_PROJECT || !p->file.value || !spfx_store_type(ses->store, p->file)) return;
  spfx_at at = {p->file, p->object};
  if (p->code && !strcmp(p->code, "import.scene-unknown-field")) {
    find_field(ses, p, at);
    return;
  }
  size_t count = spfx_doc_keys(ses->store, at, NULL, 0);
  const char **keys = ses_arena_alloc(ses->frame, count * sizeof(*keys));
  spfx_doc_keys(ses->store, at, keys, count);
  for (size_t i = 0; i < count; i++) {
    spfx_ref ref;
    spfx_asset_info info;
    char text[512];
    if (!spfx_doc_get_ref(ses->store, at, keys[i], &ref) || !ref.asset.value ||
        (spfx_project_asset(ses->project, ref.asset, &info) && !info.missing) ||
        !spfx_doc_get_string(ses->store, at, keys[i], text, sizeof(text)))
      continue;
    const char *hint = strchr(text, ' ');
    if (!hint || !closest_file(ses, hint + 1, &info)) continue;
    p->fix = ses_copy(ses->allocator, ses_text(ses->frame, "Use %s", file_name(info.path)));
    p->fix_key = ses_copy(ses->allocator, keys[i]);
    p->fix_asset = info.id;
    return;
  }
}

bool ses_fix_problem(ses_session *ses, size_t index) {
  if (index >= ses->problems.count || !ses_can_edit(ses)) return false;
  if (index >= ses->problems.count) return false; // Finishing a change may have solved some.
  ses_known *p = &ses->problems.items[index];
  if (!p->fix_known) find_fix(ses, p);
  spfx_asset_info info;
  if (!p->fix) return false;
  if (!p->fix_name && (!spfx_project_asset(ses->project, p->fix_asset, &info) || info.missing)) return false;
  spfx_ref ref = {.asset = p->fix_asset};
  spfx_at at = {p->file, p->object};
  uint64_t fixed = p->key;
  // Copies, because an edit may drop the problem.
  const char *key = ses_text(ses->frame, "%s", p->fix_key);
  const char *name = p->fix_name ? ses_text(ses->frame, "%s", p->fix_name) : NULL;
  const char *value = name ? spfx_doc_get(ses->store, at, key) : NULL;
  if (name && !value) return false;
  if (value) value = ses_text(ses->frame, "%s", value);
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "%s", p->fix))) return false;
  bool good = name ? spfx_doc_set(ses->store, at, name, value) && spfx_doc_set(ses->store, at, key, NULL)
                   : spfx_doc_set_ref(ses->store, at, key, &ref, info.path);
  if (!good) {
    spfx_doc_cancel(ses->store);
    return false;
  }
  if (!ses_finish(ses)) return false;
  for (size_t i = ses->problems.count; i-- > 0;)
    if (ses->problems.items[i].key == fixed) drop(ses, i);
  return true;
}

// ---- Listing ----

static const char *where_of(ses_session *ses, const ses_known *p) {
  spfx_asset_info info;
  bool file = p->file.value && spfx_project_asset(ses->project, p->file, &info);
  const char *path = p->path ? p->path : file ? info.path : NULL;
  bool sheet = file && !strcmp(info.type, "sheet"), script = file && !strcmp(info.type, "script");
  if (sheet && p->line) return ses_text(ses->frame, "%s, row %d", file_name(path), p->line);
  if (!(script && p->line) && ses_entity(ses, p->item).id)
    return ses_text(ses->frame, "%s, %s", ses_scene_name(ses), ses_call_it(ses, p->item));
  if (!path) return "";
  return p->line ? ses_text(ses->frame, "%s, line %d", file_name(path), p->line)
                 : ses_text(ses->frame, "%s", file_name(path));
}

size_t ses_problems(const ses_session *shared, ses_problem *out, size_t max) {
  ses_session *ses = (ses_session *)shared; // Looks for a fix the first time a problem is shown.
  for (size_t i = 0; i < ses->problems.count && i < max; i++) {
    ses_known *p = &ses->problems.items[i];
    if (!p->fix_known) find_fix(ses, p);
    ses_item item = p->item;
    item.entity = ses_entity(ses, item);
    out[i] = (ses_problem){.key = p->key,
                           .severity = p->severity,
                           .time = p->time,
                           .what = ses_text(ses->frame, "%s", p->what),
                           .where = where_of(ses, p),
                           .hint = p->hint ? ses_text(ses->frame, "%s", p->hint) : NULL,
                           .fix = p->fix && !ses_playing(ses) ? ses_text(ses->frame, "%s", p->fix) : NULL,
                           .count = p->count,
                           .item = item.entity.id ? item : (ses_item){0},
                           .file = p->file,
                           .line = p->line};
  }
  return ses->problems.count;
}

bool ses_go_to_problem(ses_session *ses, size_t index) {
  if (index >= ses->problems.count) return false;
  ses_known p = ses->problems.items[index]; // Selecting may finish a change, and that may solve problems.
  spfx_asset_info info;
  bool went = ses_entity(ses, p.item).id != 0;
  if (went) ses_select_item(ses, p.item, SES_SELECT_ONLY);
  if (!p.file.value || !spfx_project_asset(ses->project, p.file, &info) || info.missing) return went;
  if (!strcmp(info.type, "sheet")) return true;
  if (!strcmp(info.type, "script")) return ses_open_outside(ses, p.file, p.line) || went;
  return went;
}
