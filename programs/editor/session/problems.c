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
  ses_copy_free(ses->allocator, p->field);
  free_fix(ses, p);
}

static void drop(ses_session *ses, size_t i) {
  free_problem(ses, &ses->problems.items[i]);
  memmove(&ses->problems.items[i], &ses->problems.items[i + 1],
          (ses->problems.count - i - 1) * sizeof(ses_known));
  ses->problems.count--;
  ses_changed(ses, false, true);
}

static void replace(ses_session *ses, char **at, const char *text) {
  if (*at && text && !strcmp(*at, text)) return;
  char *copy = ses_dup(ses->allocator, text);
  ses_copy_free(ses->allocator, *at);
  *at = copy;
}

// The script runtime tells what goes wrong in every tick once, and then how often it did, once a second.
static int repeats_of(const spfx_diag *d) {
  int more = 0;
  return d->message && sscanf(d->message, "The same thing happened %d more time", &more) == 1 ? more : 0;
}

static bool is(const char *code, const char *wanted) {
  return code && !strcmp(code, wanted);
}

// What the project's check says about references. It says all of it again when one may have changed.
static bool from_check(const char *code) {
  return is(code, "project.missing-asset") || is(code, "project.missing-object") ||
         is(code, "project.missing-part") || is(code, "project.lost-sidecar");
}

// The words in quotes that end the last `before` of a sentence, which ends with the opening quote. NULL:
// none.
static const char *quoted(ses_session *ses, const char *text, const char *before) {
  const char *found = NULL;
  for (const char *at = text; (at = strstr(at, before)) != NULL; at++) found = at + strlen(before);
  const char *end = found ? strchr(found, '"') : NULL;
  return end ? ses_text(ses->frame, "%.*s", (int)(end - found), found) : NULL;
}

// The field a problem is about, from the words it was said with. NULL: the thing as a whole, or a line, which
// ses_problems_locate looks up.
static const char *field_of(ses_session *ses, const spfx_diag *d) {
  const char *text = d->message;
  if (!text || !d->code) return NULL;
  if (is(d->code, "document.value") || is(d->code, "project.missing-part")) { // Begins with the key.
    const char *end = *text == '"' ? strchr(text + 1, '"') : NULL;
    return end ? ses_text(ses->frame, "%.*s", (int)(end - text - 1), text + 1) : NULL;
  }
  if (is(d->code, "import.scene-value")) return quoted(ses, text, "value for \"");
  if (is(d->code, "import.scene-unknown-field") || is(d->code, "import.scene-unknown-component"))
    return quoted(ses, text, "know: \"");
  if (is(d->code, "import.scene-name")) return "name";
  if (is(d->code, "import.scene-tag")) return "tags";
  if (is(d->code, "import.scene-active")) return "active";
  if (is(d->code, "import.scene-script")) return quoted(ses, text, "has \""); // The slot, if it names one.
  return NULL;
}

// The same for as long as it's the same problem.
static uint64_t key_of(const ses_known *p) {
  uint64_t key = mix(0xcbf29ce484222325u, &p->origin, sizeof(p->origin));
  key = mix(key, &p->severity, sizeof(p->severity));
  key = mix(key, &p->earlier, sizeof(p->earlier));
  key = mix(key, &p->file, sizeof(p->file));
  key = mix(key, &p->object, sizeof(p->object));
  key = mix_text(mix_text(key, p->code), p->path);
  // A line moves when others are written above it, so a field says better where a problem is.
  if (p->field)
    key = mix_text(key, p->field);
  else
    key = mix(key, &p->line, sizeof(p->line));
  // The same line fails with other numbers in its message every time, and for every enemy that runs it.
  if (!p->line || p->severity == SPFX_NOTE) key = mix_text(key, p->what);
  return key;
}

// Whether a problem says that the script in a slot of the same thing is gone.
static bool names_lost_script(ses_session *ses, const ses_known *p, spfx_id file, spfx_id object,
                              const char *slot) {
  return is(p->code, "project.missing-asset") && p->field && p->file.value == file.value &&
         p->object.value == object.value && !strcmp(p->field, ses_text(ses->frame, "%s.source", slot));
}

// Whether a problem says that a field names this file, which is gone or lacks what is wanted of it.
static bool names_lost(ses_session *ses, const ses_known *p, spfx_id file) {
  if ((!is(p->code, "project.missing-asset") && !is(p->code, "project.missing-part")) || !p->field ||
      !spfx_store_type(ses->store, p->file))
    return false;
  spfx_ref named;
  const char *path;
  for (size_t i = 0; ses_named_file(ses, (spfx_at){p->file, p->object}, p->field, i, &named, &path); i++)
    if (named.asset.value == file.value) return true;
  return false;
}

// One file that is gone is noticed by the field that names it, by the engine that wants to draw it, and a
// script also when the scene is made. Only the first can be repaired where it is.
static bool said_by_field(ses_session *ses, const char *code, spfx_id file, spfx_id object,
                          const char *field) {
  bool about_file = is(code, "asset.missing");
  bool about_script = is(code, "import.scene-script") && field;
  if (!file.value || (!about_file && !about_script)) return false;
  for (size_t i = 0; i < ses->problems.count; i++) {
    const ses_known *p = &ses->problems.items[i];
    if (about_file ? names_lost(ses, p, file) : names_lost_script(ses, p, file, object, field)) return true;
  }
  return false;
}

// A bad value is noticed twice: when the document is read, which knows the line, and when it is made into a
// scene.
static bool said_with_line(const ses_session *ses, const spfx_diag *d, const char *field) {
  if (!field || (!is(d->code, "import.scene-value") && !is(d->code, "import.scene-tag") &&
                 !is(d->code, "import.scene-active")))
    return false;
  for (size_t i = 0; i < ses->problems.count; i++) {
    const ses_known *p = &ses->problems.items[i];
    if (p->file.value == d->asset.value && p->object.value == d->object.value &&
        is(p->code, "document.value") && p->field && !strcmp(p->field, field))
      return true;
  }
  return false;
}

void ses_problem_add(ses_session *ses, ses_origin origin, const spfx_diag *d) {
  const char *field = origin == SES_FROM_PROJECT ? field_of(ses, d) : NULL;
  if (origin == SES_FROM_PROJECT && said_with_line(ses, d, field)) return;
  spfx_diag whole;
  spfx_id part = {0};
  if (is(d->code, "asset.missing")) { // The engine knows only the part it wanted, and people know files.
    spfx_id file = spfx_project_file_of(ses->project, d->asset);
    whole = *d;
    if (file.value && file.value != d->asset.value) part = d->asset;
    if (file.value) whole.asset = file;
    d = &whole;
  }
  if (said_by_field(ses, d->code, d->asset, d->object, field)) return;
  bool printed = d->severity == SPFX_NOTE;
  // Only read, to tell whether this one is known.
  uint64_t key = key_of(&(ses_known){.origin = origin,
                                     .severity = d->severity,
                                     .file = d->asset,
                                     .object = d->object,
                                     .line = d->line,
                                     .code = (char *)d->code,
                                     .path = (char *)d->path,
                                     .what = (char *)(d->message ? d->message : "Something went wrong."),
                                     .field = (char *)field});

  size_t i = 0;
  while (i < ses->problems.count && ses->problems.items[i].key != key) i++;
  int more = origin == SES_FROM_GAME && !printed ? repeats_of(d) : 0;
  if (more > 0) { // About something the person may have cleared away since.
    if (i < ses->problems.count) {
      ses->problems.items[i].count += more < INT32_MAX - ses->problems.items[i].count ? more : 0;
      ses_changed(ses, false, false);
    }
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
  }
  ses_changed(ses, false, true);
  ses_known *p = &ses->problems.items[i];
  // The project says the same thing again each time it looks. Only in a game does it happen again.
  p->count = origin == SES_FROM_GAME ? p->count + (p->count < INT32_MAX) : 1;
  // While a game is starting, `started` is still that of the last one.
  p->time = origin == SES_FROM_GAME && ses_running(ses) ? spfx_time(ses->app) - ses->game.started : 0;
  if (!(p->time > 0)) p->time = 0;
  p->seen = ses->events;
  p->line = d->line;
  p->file = d->asset;
  p->object = d->object;
  p->part = part;
  replace(ses, &p->code, d->code);
  replace(ses, &p->what, d->message ? d->message : "Something went wrong.");
  replace(ses, &p->hint, d->hint);
  replace(ses, &p->path, d->path);
  replace(ses, &p->field, field);
  if (origin != SES_FROM_GAME) return;
  if (p->scene.value != ses->scene.value) p->item = (ses_item){0};
  p->scene = ses->scene;
  // Its first ticks may run before the session has noticed that it started.
  const spfx_world *game = ses_game_world(ses);
  if (d->entity.id && game)
    p->item = ses_item_in(ses, game, d->entity);
  else if (d->object.value && d->asset.value == ses->scene.value)
    p->item = (ses_item){.id = d->object};
}

// The thing of the open scene that a problem is about. Another scene may use the same object IDs.
static ses_item thing_of(const ses_session *ses, const ses_known *p) {
  if (p->origin == SES_FROM_GAME) return p->scene.value == ses->scene.value ? p->item : (ses_item){0};
  return (ses_item){.id = p->file.value == ses->scene.value ? p->object : (spfx_id){0}};
}

uint64_t ses_problems_mark(const ses_session *ses) {
  uint64_t mark = 0;
  for (size_t i = 0; i < ses->problems.count; i++) {
    const ses_known *p = &ses->problems.items[i];
    if (p->severity == SPFX_NOTE) continue;
    ses_item item = thing_of(ses, p);
    uint64_t thing = item.id.value ? item.id.value : item.entity.id;
    // Added up, so that the order they are listed in makes no difference.
    if (thing) mark += (thing ^ (thing >> 29)) * 0xbf58476d1ce4e5b9u | 1;
  }
  return mark;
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

// The graphics and the text say once what this computer can't do, and that stays as true in the next play.
static bool about_computer(const ses_known *p) {
  return p->severity == SPFX_NOTE && p->code &&
         (!strcmp(p->code, "gfx.software-driver") || !strcmp(p->code, "text.no-system-fonts"));
}

static bool is_printed(const ses_known *p) {
  return p->severity == SPFX_NOTE && p->code && !strcmp(p->code, "script.print");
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
  // Here scenes are edited while they are played, so that isn't news.
  if (is(diag->code, "app.scene-changed")) return;
  if (!follows_error(user, diag)) ses_problem_add(user, SES_FROM_GAME, diag);
}

spfx_diag_sink ses_diag(ses_session *ses) {
  return (spfx_diag_sink){game_diag, ses};
}

void ses_problems_new_play(ses_session *ses) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    ses_known *p = &ses->problems.items[i];
    if (p->origin != SES_FROM_GAME || about_computer(p)) continue;
    if (!is_printed(p) || p->earlier) {
      drop(ses, i);
      continue;
    }
    p->earlier = true;
    p->key = key_of(p); // The new play may print the same, which is another line.
  }
}

static bool clears(const ses_known *p) {
  return p->severity == SPFX_NOTE && !about_computer(p);
}

bool ses_can_clear_notes(const ses_session *ses) {
  for (size_t i = 0; i < ses->problems.count; i++)
    if (clears(&ses->problems.items[i])) return true;
  return false;
}

bool ses_clear_notes(ses_session *ses) {
  size_t before = ses->problems.count;
  for (size_t i = before; i-- > 0;)
    if (clears(&ses->problems.items[i])) drop(ses, i);
  if (ses->problems.count == before) return false;
  ses_changed(ses, false, true);
  return true;
}

static bool starts(const char *text, const char *with) {
  return text && !strncmp(text, with, strlen(with));
}

// Whether an edit puts another script or sheet into the slot a field is in. The same one under a new path is
// not another.
static bool changes_script(const char *field, const spfx_doc_edit *edit) {
  const char *end = strrchr(edit->key, '.');
  if (!starts(edit->key, "script.") || !end || strcmp(end, ".source") != 0 ||
      strncmp(field, edit->key, (size_t)(end - edit->key) + 1) != 0)
    return false;
  // A reference begins with a quote, "@" and the ID.
  return !edit->before || !edit->after || strncmp(edit->before, edit->after, SPFX_ID_TEXT_SIZE + 1) != 0;
}

// Whether an edit puts the place a problem is about up for another look. What is still wrong there is then
// said again. Anything else stays.
static bool looked_at_again(const ses_known *p, const spfx_doc_edit *edit) {
  if (edit->kind == SPFX_DOC_EDIT_MOVE) return false; // It has every value it had.
  if (edit->kind != SPFX_DOC_EDIT_SET) return true;   // The thing went, or came back.
  const char *key = edit->key;
  if (!key[0]) return false; // A comment changed.
  if (from_check(p->code)) return p->field && !strcmp(p->field, key);
  // Saving still writes over what the other program wrote, whatever is changed here.
  if (is(p->code, "document.conflict")) return false;
  // Only reading the file again tells.
  if (is(p->code, "document.syntax") || is(p->code, "document.limit")) return false;
  if (is(p->code, "import.scene-script")) return starts(key, "script."); // All of them are said anew.
  if (!p->field) return true;
  // What was wrong with a value was wrong for the script that was there.
  if (starts(p->field, "script.") && changes_script(p->field, edit)) return true;
  // An edit may be about all of a component, and so may the field.
  if (starts(p->field, key) && (p->field[strlen(key)] == 0 || p->field[strlen(key)] == '.')) return true;
  // A part nobody knows is there while any of its lines is.
  return is(p->code, "import.scene-unknown-component") && starts(key, p->field) &&
         key[strlen(p->field)] == '.';
}

void ses_problems_forget(ses_session *ses, const spfx_doc_edit *edit) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    if (p->origin == SES_FROM_PROJECT && p->file.value == edit->at.doc.value &&
        p->object.value == edit->at.object.value && looked_at_again(p, edit))
      drop(ses, i);
  }
}

static bool old_word_of(const ses_session *ses, const ses_known *p, spfx_id file) {
  return p->origin == SES_FROM_PROJECT && p->file.value == file.value && p->seen < ses->events;
}

void ses_problems_forget_file(ses_session *ses, spfx_id file) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    // Reading says its own anew. What making the scene said is not said again for lines that are as they
    // were, and those that changed have been edits.
    if (old_word_of(ses, p, file) && !starts(p->code, "import.scene-")) drop(ses, i);
  }
}

// Whether the thing a problem is about runs this script or sheet in the slot it names.
static bool runs(const ses_session *ses, const ses_known *p, spfx_id script) {
  spfx_ref ref;
  return p->field && spfx_store_type(ses->store, p->file) &&
         spfx_doc_get_ref(ses->store, (spfx_at){p->file, p->object},
                          ses_text(ses->frame, "%s.source", p->field), &ref) &&
         ref.asset.value == script.value;
}

void ses_problems_forget_cooked(ses_session *ses, spfx_id file) {
  spfx_asset_info info;
  bool script = spfx_project_asset(ses->project, file, &info) &&
                (!strcmp(info.type, "script") || !strcmp(info.type, "sheet"));
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    // Cooking repeats nothing that reading and checking the document said, and leaves out what it says of a
    // script that can't be read: that one goes when the script is good again.
    bool repeated = old_word_of(ses, p, file) && !starts(p->code, "document.") &&
                    !starts(p->code, "project.") && !is(p->code, "import.scene-script");
    bool repaired =
        script && is(p->code, "import.scene-script") && p->seen < ses->events && runs(ses, p, file);
    if (repeated || repaired) drop(ses, i);
  }
}

bool ses_problems_forget_code(ses_session *ses, const char *code) {
  bool found = false;
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    if (p->origin != SES_FROM_PROJECT || !is(p->code, code)) continue;
    drop(ses, i);
    found = true;
  }
  return found;
}

void ses_problems_forget_save(ses_session *ses) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    // What a save that was cut off has lost stays lost.
    if (p->origin == SES_FROM_PROJECT && p->severity == SPFX_ERROR && starts(p->code, "save.") &&
        !is(p->code, "save.lost"))
      drop(ses, i);
  }
}

void ses_problems_forget_dropped(ses_session *ses, spfx_id file) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    if (p->origin == SES_FROM_PROJECT && p->file.value == file.value &&
        (is(p->code, "document.conflict") || is(p->code, "project.kept-changes") ||
         is(p->code, "project.kept-changes-back")))
      drop(ses, i);
  }
}

// A check names the line of a broken reference. Its text is what the store would write now.
void ses_problems_locate(ses_session *ses) {
  spfx_id file = {0};
  char *text = NULL;
  const char *at = NULL;
  int line = 1;
  bool found = false;
  for (size_t i = 0; i < ses->problems.count; i++) {
    ses_known *p = &ses->problems.items[i];
    if (p->origin != SES_FROM_PROJECT || p->field || p->line <= 0 || !from_check(p->code) ||
        !spfx_store_type(ses->store, p->file))
      continue;
    if (!text || file.value != p->file.value) {
      spfx_store_free(ses->store, text);
      file = p->file;
      text = spfx_store_write(ses->store, file, NULL);
      at = text;
      line = 1;
    }
    if (p->line < line) { // They mostly come from the top down.
      at = text;
      line = 1;
    }
    for (; at && line < p->line; line++) {
      const char *end = strchr(at, '\n');
      at = end ? end + 1 : NULL;
    }
    if (!at) {
      at = text;
      line = 1;
      continue;
    }
    const char *word = at + strspn(at, " \t");
    const char *key = ses_text(ses->frame, "%.*s", (int)strcspn(word, " \t=\n"), word);
    if (!spfx_doc_get(ses->store, (spfx_at){p->file, p->object}, key)) continue;
    replace(ses, &p->field, key);
    free_fix(ses, p); // It may have been looked for before the field was known.
    p->key = key_of(p);
    found = true;
  }
  spfx_store_free(ses->store, text);
  // Said again, a problem is only known to be the same once its field is.
  for (size_t i = found ? ses->problems.count : 0; i-- > 0;)
    for (size_t k = i + 1; k < ses->problems.count; k++)
      if (ses->problems.items[k].key == ses->problems.items[i].key) {
        drop(ses, i);
        break;
      }
  for (size_t i = ses->problems.count; i-- > 0;) {
    const ses_known *p = &ses->problems.items[i];
    if (said_by_field(ses, p->code, p->file, p->object, p->field)) drop(ses, i);
  }
}

// Those of a scene that was still being opened didn't have their fields yet.
void ses_problems_place(ses_session *ses) {
  ses_problems_locate(ses);
  ses_changed(ses, false, true);
}

void ses_problems_refresh(ses_session *ses) {
  for (size_t i = ses->problems.count; i-- > 0;) {
    ses_known *p = &ses->problems.items[i];
    if (is(p->code, "asset.missing") && ses_asset_there(ses, p->part.value ? p->part : p->file))
      drop(ses, i); // The engine doesn't say when it has found it.
    else
      free_fix(ses, p);
  }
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
    count += p->severity != SPFX_NOTE && ses_same(thing_of(ses, p), item);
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
  const char *key = p->field, *dot = strrchr(key, '.');
  if (!dot || !spfx_doc_get(ses->store, at, key)) return;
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
  p->fix = ses_dup(ses->allocator, ses_text(ses->frame, "Rename to %s", best));
  p->fix_key = ses_dup(ses->allocator, key);
  p->fix_name = ses_dup(ses->allocator, ses_text(ses->frame, "%s.%s", component, best));
}

// Only what the problem's own field can be repaired with.
static void find_fix(ses_session *ses, ses_known *p) {
  p->fix_known = true;
  if (p->origin != SES_FROM_PROJECT || !p->field || !p->file.value || !spfx_store_type(ses->store, p->file))
    return;
  spfx_at at = {p->file, p->object};
  if (is(p->code, "import.scene-unknown-field")) find_field(ses, p, at);
  if (!is(p->code, "project.missing-asset")) return;
  spfx_ref ref;
  spfx_asset_info info;
  char text[512];
  if (!spfx_doc_get_ref(ses->store, at, p->field, &ref) || !ref.asset.value ||
      (spfx_project_asset(ses->project, ref.asset, &info) && !info.missing) ||
      !spfx_doc_get_string(ses->store, at, p->field, text, sizeof(text)))
    return;
  const char *path = strchr(text, ' ');
  if (!path || !closest_file(ses, path + 1, &info)) return;
  p->fix = ses_dup(ses->allocator, ses_text(ses->frame, "Use %s", file_name(info.path)));
  p->fix_key = ses_dup(ses->allocator, p->field);
  p->fix_asset = info.id;
}

// Undo is for the open scene, so only what can be taken back there is repaired.
static bool repairable(const ses_session *ses, const ses_known *p) {
  return p->file.value == ses->scene.value;
}

bool ses_fix_problem(ses_session *ses, size_t index) {
  if (index >= ses->problems.count || !ses_can_edit(ses)) return false;
  if (index >= ses->problems.count) return false; // Finishing a change may have solved some.
  ses_known *p = &ses->problems.items[index];
  if (!repairable(ses, p)) return false;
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
  bool good =
      name ? spfx_doc_copy_value(ses->store, at, name, value) && spfx_doc_set(ses->store, at, key, NULL)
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
  ses_item item = thing_of(ses, p);
  spfx_asset_info info;
  bool file = p->file.value && spfx_project_asset(ses->project, p->file, &info);
  const char *path = p->path ? p->path : file ? info.path : NULL;
  bool sheet = file && !strcmp(info.type, "sheet"), script = file && !strcmp(info.type, "script");
  if (sheet && p->line) return ses_text(ses->frame, "%s, row %d", file_name(path), p->line);
  if (!(script && p->line) && ses_entity(ses, item).id)
    return ses_text(ses->frame, "%s, %s", ses_scene_name(ses), ses_call_it(ses, item));
  if (!path) return "";
  return p->line ? ses_text(ses->frame, "%s, line %d", file_name(path), p->line)
                 : ses_text(ses->frame, "%s", file_name(path));
}

typedef enum way { NOWHERE = 0, TO_THING, TO_FILE, TO_SCENE } way;

static way way_to(const ses_session *ses, const ses_known *p) {
  spfx_asset_info info;
  bool file = p->file.value && spfx_project_asset(ses->project, p->file, &info) && !info.missing;
  if (file && (!strcmp(info.type, "script") || !strcmp(info.type, "sheet"))) return TO_FILE;
  if (ses_entity(ses, thing_of(ses, p)).id) return TO_THING;
  bool scene = file && !strcmp(info.type, "scene") && p->file.value != ses->scene.value;
  return scene && !ses_playing(ses) ? TO_SCENE : NOWHERE;
}

size_t ses_problems(const ses_session *shared, ses_problem *out, size_t max) {
  ses_session *ses = (ses_session *)shared; // Looks for a fix the first time a problem is shown.
  for (size_t i = 0; i < ses->problems.count && i < max; i++) {
    ses_known *p = &ses->problems.items[i];
    bool fixes = repairable(ses, p);
    if (fixes && !p->fix_known) find_fix(ses, p);
    ses_item item = thing_of(ses, p);
    item.entity = ses_entity(ses, item);
    ses_wording said = ses_problem_wording(ses, p);
    out[i] =
        (ses_problem){.key = p->key,
                      .severity = p->severity,
                      .printed = is_printed(p),
                      .earlier = p->earlier,
                      .time = p->time,
                      .what = ses_text(ses->frame, "%s", said.what),
                      .where = where_of(ses, p),
                      .hint = said.hint ? ses_text(ses->frame, "%s", said.hint) : NULL,
                      .fix = p->fix && fixes && !ses_playing(ses) ? ses_text(ses->frame, "%s", p->fix) : NULL,
                      .goes = way_to(ses, p) != NOWHERE,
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
  way to = way_to(ses, &p);
  if (to == NOWHERE || (to == TO_SCENE && !ses_open_scene(ses, p.file))) return false;
  ses_item item = to == TO_SCENE ? (ses_item){.id = p.object} : thing_of(ses, &p);
  bool there = ses_entity(ses, item).id != 0;
  if (there) ses_select_item(ses, item, SES_SELECT_ONLY);
  if (there && to == TO_SCENE) ses->view.seeking = true;
  spfx_asset_info info;
  if (to != TO_FILE || !spfx_project_asset(ses->project, p.file, &info) || strcmp(info.type, "script"))
    return true;
  return ses_open_outside(ses, p.file, p.line) || there;
}
