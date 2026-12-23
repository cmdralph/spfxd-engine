// The bytes of a list of unsaved edits (draft.c), and what may stand in one.
//
//   magic, project, focus, number of items, of notes, of bytes of the root folder and of contained lists,
//   root folder, SHA-256 of each contained list, notes, items, SHA-256 of all before it
//
// The first form, "SPFXDRF1", had no root folder and no notes, and the second one no contained lists. Both
// are still read, but not written.
#include "project/project.h"

#include <SDL3/SDL.h>

#define MAGIC      "SPFXDRF3"
#define MAGIC_SIZE 8
#define FIRST_HEAD (MAGIC_SIZE + 8 + 8 + 4)
#define NOTED_HEAD (FIRST_HEAD + 4 + 2)    // Of the second form.
#define HEAD       (NOTED_HEAD + 2)        // Then the root folder and the contained lists.
#define NOTE_HEAD  (1 + 8 + 2 + 2 + 2)     // Then the path, what happened and what to do.
#define ITEM_HEAD  (8 + 1 + 1 + 2 + 4 + 4) // Then the type, the path and the two texts.
#define MOST_TYPE  31
#define MOST_NOTES 200
#define MOST_LISTS 128
#define MOST_WORDS 2000 // Bytes of one text of a note.
// Kept free of items, so that there is always room to say what became of them.
#define NOTES_ROOM ((size_t)2 << 20)

_Static_assert(MOST_NOTES *(NOTE_HEAD + 2 * MOST_WORDS + TLS_PATH_MAX) + PRJ_DRAFT_ROOT_MAX +
                       MOST_LISTS * sizeof(tls_sha256) <
                   NOTES_ROOM,
               "notes need more room");

enum { BASED = 1, CONFLICTED = 2, TOLD = 4 };

static void put(uint8_t **at, uint64_t value, int bytes) {
  for (int i = 0; i < bytes; i++) *(*at)++ = (uint8_t)(value >> (8 * i));
}

static uint64_t get(const uint8_t **at, int bytes) {
  uint64_t value = 0;
  for (int i = 0; i < bytes; i++) value |= (uint64_t)*(*at)++ << (8 * i);
  return value;
}

static void put_text(uint8_t **at, const void *text, size_t size) {
  if (size) memcpy(*at, text, size);
  *at += size;
}

tls_os_data prj_draft_copy(spfx_allocator a, const void *text, size_t size) {
  uint8_t *bytes = bas_alloc(a, size + 1);
  if (size) memcpy(bytes, text, size);
  bytes[size] = 0;
  return (tls_os_data){bytes, size};
}

static char *text_copy(spfx_allocator a, const void *text, size_t size) {
  return (char *)prj_draft_copy(a, text, size).bytes;
}

// ---- What may stand in a list ----

// How many bytes the control character at text[0] has; 0 if it is none. U+009B does what Escape and "[" do.
static size_t control_at(const char *text, size_t size) {
  unsigned char c = (unsigned char)text[0], next = size > 1 ? (unsigned char)text[1] : 0;
  if (c < 0x20 || c == 0x7f) return 1;
  return c == 0xC2 && next >= 0x80 && next < 0xA0 ? 2 : 0;
}

// Shown to a person as it is, so nothing in it may steer a terminal.
static bool is_plain(const char *text, size_t size) {
  for (size_t i = 0; i < size; i++)
    if (control_at(text + i, size - i)) return false;
  return bas_utf8_valid((spfx_str){text, size});
}

static bool is_normal(const char *path, size_t size) {
  char normal[TLS_PATH_MAX + 1];
  return !tls_path_normalise((spfx_str){path, size}, normal) && strlen(normal) == size &&
         !memcmp(normal, path, size);
}

// Absolute on any system: the list may have been written on another one.
static bool is_root(const char *root, size_t size) {
  if (!size || size > PRJ_DRAFT_ROOT_MAX || !is_plain(root, size)) return false;
  bool drive = size > 2 && SDL_isalpha((unsigned char)root[0]) && root[1] == ':';
  return root[0] == '/' || (size > 1 && root[0] == '\\' && root[1] == '\\') || drive;
}

static bool is_note(uint64_t severity, const char *path, size_t path_size, const char *what, size_t what_size,
                    const char *hint, size_t hint_size) {
  return severity <= SPFX_WARNING && (!path_size || is_normal(path, path_size)) && what_size &&
         what_size <= MOST_WORDS && is_plain(what, what_size) && hint_size <= MOST_WORDS &&
         is_plain(hint, hint_size);
}

static bool can_hold(const prj_draft_note *note) {
  return is_note((uint64_t)note->severity, note->path, strlen(note->path), note->what, strlen(note->what),
                 note->hint, strlen(note->hint));
}

// NULL, or why the list can't hold the item beside `others` bytes. What it lets through, decoding takes.
static const char *fault_of(const prj_draft_item *item, size_t others) {
  size_t type = strlen(item->type), path = strlen(item->path), base = item->based ? item->base.size : 0;
  if (!item->doc.value || !type || type > MOST_TYPE)
    return "can't be kept, because what kind of document it is can't be told";
  if (!is_normal(item->path, path)) return "can't be kept, because its path can't be used";
  if (base > PRJ_MAX_TEXT || item->mine.size > PRJ_MAX_TEXT) return "are too large to keep for next time";
  if (ITEM_HEAD + type + path + base + item->mine.size >
      PRJ_DRAFT_LIMIT - HEAD - NOTES_ROOM - sizeof(tls_sha256) - others)
    return "can't be kept, because there is too much beside them that is unsaved";
  return NULL;
}

// ---- Contained lists ----

bool prj_hash_in(const prj_hashes *hashes, const tls_sha256 *hash) {
  for (int i = 0; i < hashes->count; i++)
    if (!memcmp(&hashes->items[i], hash, sizeof(*hash))) return true;
  return false;
}

void prj_hash_add(spfx_allocator a, prj_hashes *hashes, const tls_sha256 *hash) {
  const tls_sha256 added = *hash; // It may be one of these.
  int kept = 0;
  for (int i = 0; i < hashes->count; i++)
    if (memcmp(&hashes->items[i], &added, sizeof(added)) != 0) hashes->items[kept++] = hashes->items[i];
  hashes->count = kept;
  BAS_PUSH(a, hashes, added);
}

// ---- Notes ----

// A copy that a list can hold: cut to what fits, without line breaks and the like.
static char *words_of(spfx_allocator a, const char *text) {
  size_t size = text ? strlen(text) : 0;
  if (size > MOST_WORDS) {
    size = MOST_WORDS;
    while (size && ((unsigned char)text[size] & 0xc0) == 0x80) size--;
  }
  char *out = text_copy(a, text, size);
  for (size_t i = 0; i < size; i++) memset(out + i, ' ', control_at(out + i, size - i));
  // Broken text can come out of a file's name on Linux.
  if (!bas_utf8_valid(bas_str(out)))
    for (char *c = out; *c; c++)
      if ((unsigned char)*c >= 0x80) *c = '?';
  return out;
}

void prj_draft_note_add(spfx_allocator a, prj_draft *draft, const spfx_diag *diag) {
  if (draft->notes.count == MOST_NOTES) return;
  static const spfx_diag last = {.severity = SPFX_WARNING,
                                 .message = "More was said than could be kept for this start.",
                                 .hint = "Look for copies of your changes in " PRJ_BACKUP_FOLDER "."};
  if (draft->notes.count == MOST_NOTES - 1) diag = &last;
  char path[TLS_PATH_MAX + 1] = "";
  if (diag->path && tls_path_normalise(bas_str(diag->path), path)) path[0] = 0;
  prj_draft_note note = {.severity = diag->severity,
                         .doc = diag->asset,
                         .path = text_copy(a, path, strlen(path)),
                         .what = words_of(a, diag->message && *diag->message ? diag->message : "?"),
                         .hint = words_of(a, diag->hint)};
  BAS_PUSH(a, &draft->notes, note);
}

static void free_note(spfx_allocator a, prj_draft_note *note) {
  if (note->path) bas_free(a, note->path, strlen(note->path) + 1);
  if (note->what) bas_free(a, note->what, strlen(note->what) + 1);
  if (note->hint) bas_free(a, note->hint, strlen(note->hint) + 1);
}

void prj_draft_notes_free(spfx_allocator a, prj_draft *draft) {
  for (int i = 0; i < draft->notes.count; i++) free_note(a, &draft->notes.items[i]);
  BAS_ARRAY_FREE(a, &draft->notes);
}

// ---- Writing ----

static size_t size_of_item(const prj_draft_item *item) {
  return ITEM_HEAD + strlen(item->type) + strlen(item->path) + (item->based ? item->base.size : 0) +
         item->mine.size;
}

static void put_item(uint8_t **at, const prj_draft_item *item) {
  size_t type = strlen(item->type), path = strlen(item->path), base = item->based ? item->base.size : 0;
  put(at, item->doc.value, 8);
  put(at,
      (uint64_t)((item->based ? BASED : 0) | (item->conflicted ? CONFLICTED : 0) | (item->told ? TOLD : 0)),
      1);
  put(at, type, 1);
  put(at, path, 2);
  put(at, base, 4);
  put(at, item->mine.size, 4);
  put_text(at, item->type, type);
  put_text(at, item->path, path);
  put_text(at, item->base.bytes, base);
  put_text(at, item->mine.bytes, item->mine.size);
}

static void put_note(uint8_t **at, const prj_draft_note *note) {
  size_t path = strlen(note->path), what = strlen(note->what), hint = strlen(note->hint);
  put(at, (uint64_t)note->severity, 1);
  put(at, note->doc.value, 8);
  put(at, path, 2);
  put(at, what, 2);
  put(at, hint, 2);
  put_text(at, note->path, path);
  put_text(at, note->what, what);
  put_text(at, note->hint, hint);
}

void prj_draft_encode(spfx_allocator a, const prj_draft *draft, tls_os_data *out, prj_draft_left left,
                      void *user) {
  int all = draft->items.count;
  bool *held = BAS_NEW_ARRAY(a, bool, (size_t)all + 1);
  size_t size = 0, count = 0;
  for (int i = 0; i < all; i++) {
    const char *why = fault_of(&draft->items.items[i], size);
    held[i] = !why;
    if (why) {
      left(user, &draft->items.items[i], why);
      continue;
    }
    size += size_of_item(&draft->items.items[i]);
    count++;
  }
  // Only now, because `left` may have added some.
  size_t notes = 0, root = draft->root && is_root(draft->root, strlen(draft->root)) ? strlen(draft->root) : 0;
  for (int i = 0; i < draft->notes.count && notes < MOST_NOTES; i++) {
    const prj_draft_note *note = &draft->notes.items[i];
    if (!can_hold(note)) continue;
    size += NOTE_HEAD + strlen(note->path) + strlen(note->what) + strlen(note->hint);
    notes++;
  }
  // The last ones are those that may still be on disk.
  int lists = BAS_MIN(draft->contains.count, MOST_LISTS);
  size += HEAD + root + (size_t)lists * sizeof(tls_sha256) + sizeof(tls_sha256);
  uint8_t *at = bas_alloc(a, size + 1);
  *out = (tls_os_data){at, size};
  put_text(&at, MAGIC, MAGIC_SIZE);
  put(&at, draft->project.value, 8);
  put(&at, draft->focus.value, 8);
  put(&at, count, 4);
  put(&at, notes, 4);
  put(&at, root, 2);
  put(&at, (uint64_t)lists, 2);
  put_text(&at, draft->root, root);
  for (int i = draft->contains.count - lists; i < draft->contains.count; i++)
    put_text(&at, draft->contains.items[i].bytes, sizeof(tls_sha256));
  for (int i = 0; notes; i++) {
    if (!can_hold(&draft->notes.items[i])) continue;
    put_note(&at, &draft->notes.items[i]);
    notes--;
  }
  for (int i = 0; i < all; i++)
    if (held[i]) put_item(&at, &draft->items.items[i]);
  tls_sha256 sum = tls_sha256_of(out->bytes, size - sizeof(sum));
  memcpy(at, sum.bytes, sizeof(sum.bytes));
  out->bytes[size] = 0;
  BAS_FREE_ARRAY(a, held, (size_t)all + 1);
}

// ---- Reading ----

static bool read_note(spfx_allocator a, const uint8_t **at, const uint8_t *end, prj_draft *out) {
  if ((size_t)(end - *at) < NOTE_HEAD) return false;
  uint64_t severity = get(at, 1);
  spfx_id doc = {get(at, 8)};
  size_t path = (size_t)get(at, 2), what = (size_t)get(at, 2), hint = (size_t)get(at, 2);
  if (path + what + hint > (size_t)(end - *at)) return false;
  const char *words = (const char *)*at;
  if (!is_note(severity, words, path, words + path, what, words + path + what, hint)) return false;
  prj_draft_note note = {.severity = (spfx_severity)severity,
                         .doc = doc,
                         .path = text_copy(a, words, path),
                         .what = text_copy(a, words + path, what),
                         .hint = text_copy(a, words + path + what, hint)};
  *at += path + what + hint;
  BAS_PUSH(a, &out->notes, note);
  return true;
}

static bool read_item(spfx_allocator a, const uint8_t **at, const uint8_t *end, uint64_t most_flags,
                      prj_draft *out) {
  if ((size_t)(end - *at) < ITEM_HEAD) return false;
  prj_draft_item item = {.doc = {get(at, 8)}};
  uint64_t flags = get(at, 1);
  size_t type = (size_t)get(at, 1), path = (size_t)get(at, 2);
  size_t base = (size_t)get(at, 4), mine = (size_t)get(at, 4);
  if (!item.doc.value || flags > most_flags || !type || type > MOST_TYPE || base > PRJ_MAX_TEXT ||
      mine > PRJ_MAX_TEXT || (!(flags & BASED) && base))
    return false;
  if (type + path + base + mine > (size_t)(end - *at)) return false;
  const char *words = (const char *)*at;
  if (memchr(words, 0, type) || !is_normal(words + type, path)) return false;
  item.based = flags & BASED;
  item.conflicted = flags & CONFLICTED;
  item.told = flags & TOLD;
  item.type = text_copy(a, words, type);
  item.path = text_copy(a, words + type, path);
  *at += type + path;
  item.base = prj_draft_copy(a, *at, base);
  *at += base;
  item.mine = prj_draft_copy(a, *at, mine);
  *at += mine;
  BAS_PUSH(a, &out->items, item);
  return true;
}

// Everything between the magic and the sum.
static bool read_body(spfx_allocator a, const uint8_t *at, const uint8_t *end, int form, prj_draft *out) {
  static const size_t heads[] = {FIRST_HEAD, NOTED_HEAD, HEAD};
  if ((size_t)(end - at) < heads[form - 1] - MAGIC_SIZE) return false;
  out->project.value = get(&at, 8);
  out->focus.value = get(&at, 8);
  uint64_t items = get(&at, 4), notes = form > 1 ? get(&at, 4) : 0;
  size_t root = form > 1 ? (size_t)get(&at, 2) : 0;
  uint64_t lists = form > 2 ? get(&at, 2) : 0;
  if (root > (size_t)(end - at) || (root && !is_root((const char *)at, root)) || notes > MOST_NOTES)
    return false;
  if (root) out->root = text_copy(a, at, root);
  at += root;
  if (lists > MOST_LISTS || lists > (size_t)(end - at) / sizeof(tls_sha256)) return false;
  for (uint64_t i = 0; i < lists; i++) {
    tls_sha256 hash;
    memcpy(hash.bytes, at, sizeof(hash.bytes));
    at += sizeof(hash.bytes);
    BAS_PUSH(a, &out->contains, hash);
  }
  for (uint64_t i = 0; i < notes; i++)
    if (!read_note(a, &at, end, out)) return false;
  if (items > (size_t)(end - at) / ITEM_HEAD) return false;
  for (uint64_t i = 0; i < items; i++)
    if (!read_item(a, &at, end, form > 1 ? BASED | CONFLICTED | TOLD : BASED | CONFLICTED, out)) return false;
  return at == end;
}

bool prj_draft_decode(spfx_allocator a, const void *data, size_t size, prj_draft *out) {
  *out = (prj_draft){0};
  if (size < MAGIC_SIZE + sizeof(tls_sha256)) return false;
  // The forms differ in the last character.
  int form = ((const uint8_t *)data)[MAGIC_SIZE - 1] - '0';
  if (memcmp(data, MAGIC, MAGIC_SIZE - 1) != 0 || form < 1 || form > 3) return false;
  const uint8_t *end = (const uint8_t *)data + size - sizeof(tls_sha256);
  tls_sha256 sum = tls_sha256_of(data, size - sizeof(sum));
  if (memcmp(sum.bytes, end, sizeof(sum.bytes)) != 0) return false;
  if (read_body(a, (const uint8_t *)data + MAGIC_SIZE, end, form, out)) return true;
  prj_draft_free(a, out);
  return false;
}

// ---- Freeing ----

void prj_draft_item_free(spfx_allocator a, prj_draft_item *item) {
  if (item->type) bas_free(a, item->type, strlen(item->type) + 1);
  if (item->path) bas_free(a, item->path, strlen(item->path) + 1);
  tls_os_data_free(a, &item->base);
  tls_os_data_free(a, &item->mine);
  *item = (prj_draft_item){0};
}

void prj_draft_free(spfx_allocator a, prj_draft *draft) {
  for (int i = 0; i < draft->items.count; i++) prj_draft_item_free(a, &draft->items.items[i]);
  BAS_ARRAY_FREE(a, &draft->items);
  prj_draft_notes_free(a, draft);
  BAS_ARRAY_FREE(a, &draft->contains);
  if (draft->root) bas_free(a, draft->root, strlen(draft->root) + 1);
  *draft = (prj_draft){0};
}
