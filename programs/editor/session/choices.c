// What a property that points at a file can be set to, and how that is written into a document.
//
// A component holds one ID, whether it means a file or something inside one. People and documents name the
// file, and the part of it where that matters.
#include "internal.h"

#include <stdlib.h>

// ---- What a kind of property takes ----

typedef struct wanted {
  const char *asset;     // As fields call it.
  const char *files[2];  // Types of files that are one as a whole.
  spfx_blob_type inside; // What to look for inside models.
} wanted;

static wanted wanted_by(const char *asset) {
  static const wanted known[] = {
      {"image", {"image"}, SPFX_BLOB_TEXTURE},        {"mesh", {NULL}, SPFX_BLOB_MESH},
      {"material", {"material"}, SPFX_BLOB_MATERIAL}, {"script", {"script", "sheet"}, SPFX_BLOB_NONE},
      {"audio", {"sound"}, SPFX_BLOB_NONE},
  };
  for (size_t i = 0; asset && i < sizeof(known) / sizeof(known[0]); i++)
    if (!strcmp(known[i].asset, asset)) return known[i];
  return (wanted){
      asset, {asset}, SPFX_BLOB_NONE}; // Fonts, scenes and prefabs are called what their files are.
}

static bool takes_file(const wanted *w, const char *type) {
  if (!w->asset) return true; // A field that says nothing about it takes any.
  return (w->files[0] && !strcmp(w->files[0], type)) || (w->files[1] && !strcmp(w->files[1], type));
}

// ---- References ----

typedef struct source { // Where an ID comes from.
  spfx_ref ref;
  const char *path; // As the project or the document says. May be empty.
} source;

// The parts of a file. NULL and 0 if they aren't known (yet).
static const spfx_asset_part *parts_of(ses_session *ses, spfx_id file, size_t *count) {
  size_t room = spfx_project_parts(ses->project, file, NULL, 0);
  spfx_asset_part *parts = ses_arena_alloc(ses->frame, room * sizeof(*parts));
  size_t now = spfx_project_parts(ses->project, file, parts, room);
  *count = now < room ? now : room;
  return parts;
}

// The next string in the text of a value, which is one string or a list of them. NULL after the last.
static char *next_string(ses_session *ses, const char **text) {
  const char *at = *text + strcspn(*text, "\"'");
  if (!*at) return NULL;
  char quote = *at++;
  char *out = ses_text(ses->frame, "%s", at), *to = out;
  // Of an escaped sign only the sign itself is kept, which is right for all that a path may hold.
  for (; *at && *at != quote; *to++ = *at++)
    if (quote == '"' && *at == '\\' && at[1]) at++;
  *to = 0;
  *text = *at ? at + 1 : at;
  return out;
}

// What a reference in a document says behind the ID.
static const char *path_beside(const char *reference) {
  const char *space = strchr(reference, ' ');
  return space ? space + strspn(space, " ") : "";
}

bool ses_named_file(ses_session *ses, spfx_at at, const char *key, size_t index, spfx_id *file,
                    const char **path) {
  const char *text = spfx_doc_get(ses->store, at, key);
  for (char *one; text && (one = next_string(ses, &text));) {
    spfx_ref ref;
    if (!spfx_ref_parse(one, &ref) || !ref.asset.value || index--) continue;
    *file = ref.asset;
    *path = path_beside(one);
    return true;
  }
  return false;
}

bool ses_asset_gone(ses_session *ses, spfx_id id) {
  spfx_id file = spfx_project_file_of(ses->project, id);
  spfx_asset_info info;
  if (!file.value) return false; // Nothing has named it yet.
  if (!spfx_project_asset(ses->project, file, &info) || info.missing) return true;
  if (file.value == id.value) return false;
  size_t count;
  const spfx_asset_part *parts = parts_of(ses, file, &count);
  for (size_t i = 0; i < count; i++)
    if (parts[i].id.value == id.value) return false;
  return count > 0;
}

// Finds the reference to an ID in what a thing's document says now.
static bool find_written(ses_session *ses, ses_item item, const spfx_property *p, spfx_id id, source *out) {
  if (!item.id.value) return false;
  const char *text = spfx_doc_get(ses->store, ses_at(ses, item.id), ses_property_key(ses, item, p));
  if (!text) return false;
  for (char *one; (one = next_string(ses, &text));) {
    spfx_ref ref;
    if (!spfx_ref_parse(one, &ref) || ref.depth || !ref.asset.value) continue;
    if ((ref.part[0] ? spfx_id_derive_name(ref.asset, ref.part) : ref.asset).value != id.value) continue;
    *out = (source){ref, path_beside(one)};
    return true;
  }
  return false;
}

// The same in the documents of all that is selected, for IDs of which the project knows nothing any more.
static bool find_in_selection(ses_session *ses, const spfx_property *p, spfx_id id, source *out) {
  size_t count;
  const ses_item *items = ses_chosen(ses, &count);
  while (count--)
    if (find_written(ses, items[count], p, id, out)) return true;
  return false;
}

// Finds it in the project. False if the project doesn't know what the ID stands for.
static bool find_in_project(ses_session *ses, spfx_id id, source *out) {
  spfx_id file = spfx_project_file_of(ses->project, id);
  spfx_asset_info info;
  if (!file.value || !spfx_project_asset(ses->project, file, &info)) return false;
  *out = (source){{.asset = file}, info.path};
  if (file.value == id.value) return true;
  size_t count;
  const spfx_asset_part *parts = parts_of(ses, file, &count);
  for (size_t i = 0; i < count; i++)
    if (parts[i].id.value == id.value) snprintf(out->ref.part, sizeof(out->ref.part), "%s", parts[i].name);
  return out->ref.part[0] != 0;
}

static bool find_source(ses_session *ses, const spfx_property *p, spfx_id id, source *out) {
  if (find_in_project(ses, id, out)) return true;
  if (!find_in_selection(ses, p, id, out)) return false;
  spfx_asset_info info; // The part is gone, but the file may be there under a newer path.
  if (spfx_project_asset(ses->project, out->ref.asset, &info)) out->path = info.path;
  return true;
}

// ---- Writing ----

// A string as documents write it.
static const char *quoted(ses_session *ses, const char *text) {
  char *out = ses_arena_alloc(ses->frame, strlen(text) * 6 + 3), *to = out;
  *to++ = '"';
  for (const char *c = text; *c; c++) {
    if ((unsigned char)*c < 0x20 || *c == 0x7f) {
      to += snprintf(to, 7, "\\u%04x", (unsigned)*c);
      continue;
    }
    if (*c == '"' || *c == '\\') *to++ = '\\';
    *to++ = *c;
  }
  *to++ = '"';
  *to = 0;
  return out;
}

static spfx_id id_at(const spfx_property *p, const void *value, uint32_t i) {
  spfx_id id;
  memcpy(&id, (const char *)value + (size_t)i * p->info->size, sizeof(id));
  return id;
}

bool ses_write_assets(ses_session *ses, spfx_at at, const char *key, const spfx_property *p,
                      const void *value) {
  bool one = p->info->count <= 1;
  uint32_t count = one ? 1 : p->info->count;
  while (!one && count && !id_at(p, value, count - 1).value)
    count--; // Files leave out what is empty at the end.
  const char *list = "";
  for (uint32_t i = 0; i < count; i++) {
    spfx_id id = id_at(p, value, i);
    source from = {.path = ""};
    // An ID that can't be named would be written as a reference that nothing can follow.
    if (id.value && !find_source(ses, p, id, &from)) return false;
    if (one) return spfx_doc_set_ref(ses->store, at, key, &from.ref, from.path);
    size_t length = spfx_ref_format(&from.ref, from.path, NULL, 0);
    char *text = ses_arena_alloc(ses->frame, length + 1);
    spfx_ref_format(&from.ref, from.path, text, length + 1);
    list = ses_text(ses->frame, "%s%s%s", list, i ? ", " : "", quoted(ses, text));
  }
  return spfx_doc_set(ses->store, at, key, ses_text(ses->frame, "[%s]", list));
}

// ---- The list ----

typedef struct entry {
  ses_choice choice;
  const char *path, *part; // `part` is empty where the file's name is enough.
  bool after;              // It is listed after all the files.
} entry;

typedef struct listing {
  ses_session *ses;
  SES_LIST(entry) entries; // In the memory of this frame.
} listing;

static void add_entry(listing *l, spfx_id id, const char *path, const char *part, bool missing) {
  if (l->entries.count == l->entries.capacity) {
    size_t room = l->entries.capacity ? l->entries.capacity * 2 : 64;
    entry *more = ses_arena_alloc(l->ses->frame, room * sizeof(*more));
    if (l->entries.count) memcpy(more, l->entries.items, l->entries.count * sizeof(*more));
    l->entries.items = more;
    l->entries.capacity = room;
  }
  l->entries.items[l->entries.count++] = (entry){{id, "", missing}, path, part, false};
}

// A picture or a material is a file of its own or lies inside a model, and a model is neither. So one in a
// model is never called by the file alone, and doesn't stand among the files.
static bool only_inside(spfx_blob_type type) {
  return type == SPFX_BLOB_TEXTURE || type == SPFX_BLOB_MATERIAL;
}

static bool is_listed(const listing *l, spfx_id id) {
  for (size_t i = 0; i < l->entries.count; i++)
    if (l->entries.items[i].choice.id.value == id.value) return true;
  return false;
}

static bool holds(const spfx_id *ids, size_t count, spfx_id id) {
  for (size_t i = 0; i < count; i++)
    if (ids[i].value == id.value) return true;
  return false;
}

static const char *short_part(const char *part) { // "mesh/well" is a "well".
  const char *slash = strchr(part, '/');
  return slash && slash[1] ? slash + 1 : part;
}

// What a file has inside of the wanted kind. With one shape in it, that shape and the file as a whole look
// the same to a person, so only one of them is listed: the one in use, or else the shape itself.
static void add_parts(listing *l, const spfx_asset_info *file, spfx_blob_type type, const spfx_id *now,
                      size_t now_count) {
  size_t count, inside = 0;
  const spfx_asset_part *parts = parts_of(l->ses, file->id, &count);
  const spfx_asset_part *whole = NULL;
  bool part_in_use = false;
  for (size_t i = 0; i < count; i++) {
    if (parts[i].type != type) continue;
    if (!parts[i].name[0]) {
      whole = &parts[i];
      continue;
    }
    inside++;
    part_in_use |= holds(now, now_count, parts[i].id);
  }
  bool both = inside > 1 || (whole && part_in_use && holds(now, now_count, whole->id));
  bool show_whole = whole && (both || !inside || holds(now, now_count, whole->id));
  if (show_whole) add_entry(l, whole->id, file->path, "", file->missing);
  if (show_whole && !both) return;
  bool named = both || only_inside(type);
  for (size_t i = 0; i < count; i++) {
    if (parts[i].type != type || !parts[i].name[0]) continue;
    add_entry(l, parts[i].id, file->path, named ? short_part(parts[i].name) : "", file->missing);
    l->entries.items[l->entries.count - 1].after = only_inside(type);
  }
}

// A value that nothing in the project offers: its file or part is gone, isn't read yet, or is of another
// kind.
static void add_odd(listing *l, const spfx_property *p, spfx_blob_type wanted_inside, spfx_id id) {
  ses_session *ses = l->ses;
  source from;
  spfx_asset_info info;
  if (!find_source(ses, p, id, &from)) {
    // Of a part that is gone and that no document mentions, only the file is known.
    spfx_id file = spfx_project_file_of(ses->project, id);
    char text[SPFX_ID_TEXT_SIZE];
    spfx_id_format(file.value ? file : id, text);
    bool known = file.value && spfx_project_asset(ses->project, file, &info);
    size_t parts = 0;
    if (known) parts_of(ses, file, &parts);
    add_entry(l, id, known ? info.path : ses_text(ses->frame, "@%s", text), "",
              !known || info.missing || parts > 0);
    l->entries.items[l->entries.count - 1].after = only_inside(wanted_inside) && file.value != id.value;
    return;
  }
  bool missing = !spfx_project_asset(ses->project, from.ref.asset, &info) || info.missing;
  const char *part = ses_text(ses->frame, "%s", short_part(from.ref.part)); // `from` ends with this call.
  // Nobody can tell any more whether it had more than one shape, and the file is what has to come back.
  if (missing && !only_inside(wanted_inside)) part = "";
  if (!missing && part[0]) {
    size_t count;
    const spfx_asset_part *parts = parts_of(ses, from.ref.asset, &count);
    missing = count > 0;
    for (size_t i = 0; i < count; i++) missing &= parts[i].id.value != id.value;
    // Whether the file has more than one shape is not known yet.
    if (!count && !only_inside(wanted_inside)) part = "";
  }
  char *path = ses_text(ses->frame, "%s", from.path);
  for (size_t n = strlen(path); n && path[n - 1] == '/'; n--) path[n - 1] = 0; // What people write by hand.
  if (!path[0]) {
    char text[SPFX_ID_TEXT_SIZE];
    spfx_id_format(from.ref.asset, text);
    path = ses_text(ses->frame, "@%s", text);
  }
  add_entry(l, id, path, part, missing);
  l->entries.items[l->entries.count - 1].after = only_inside(wanted_inside) && from.ref.part[0];
}

// ---- Names ----

// Compares paths from their end, folder by folder, so that files of the same name come together.
static int by_ending(const void *a, const void *b) {
  const char *x = ((const entry *)a)->path, *y = ((const entry *)b)->path;
  size_t i = strlen(x), k = strlen(y);
  while (i && k && x[i - 1] == y[k - 1]) i--, k--;
  int left = !i ? 0 : x[i - 1] == '/' ? 1 : 2 + (unsigned char)x[i - 1];
  int right = !k ? 0 : y[k - 1] == '/' ? 1 : 2 + (unsigned char)y[k - 1];
  return (left > right) - (left < right);
}

static size_t start_of_name(const char *path, size_t end) {
  while (end && path[end - 1] != '/') end--;
  return end;
}

// Where the shortest end of a path begins that tells it from another path. The whole path, if the other one
// ends with all of it.
static size_t own_ending(const char *path, const char *other) {
  for (size_t end = strlen(path), other_end = strlen(other);;) {
    size_t start = start_of_name(path, end), other_start = start_of_name(other, other_end);
    bool same =
        end - start == other_end - other_start && !memcmp(path + start, other + other_start, end - start);
    if (!same || !start) return start;
    end = start - 1;
    if (!other_start) return start_of_name(path, end);
    other_end = other_start - 1;
  }
}

static int by_name(const void *a, const void *b) {
  const ses_choice *x = &((const entry *)a)->choice, *y = &((const entry *)b)->choice;
  bool after = ((const entry *)a)->after;
  if (after != ((const entry *)b)->after) return after ? 1 : -1;
  for (const char *p = x->name, *q = y->name;; p++, q++) {
    int c = *p >= 'A' && *p <= 'Z' ? *p - 'A' + 'a' : (unsigned char)*p;
    int d = *q >= 'A' && *q <= 'Z' ? *q - 'A' + 'a' : (unsigned char)*q;
    if (c != d) return c < d ? -1 : 1;
    if (!c) break;
  }
  int order = strcmp(x->name, y->name);
  if (order) return order;
  if (x->missing != y->missing) return x->missing ? 1 : -1;
  return (x->id.value > y->id.value) - (x->id.value < y->id.value);
}

static size_t shorter(size_t a, size_t b) {
  return a < b ? a : b;
}

static void name_entries(listing *l) {
  entry *entries = l->entries.items;
  size_t count = l->entries.count;
  if (!count) return;
  qsort(entries, count, sizeof(*entries), by_ending);
  // Those that share the longest ending are neighbours, so nothing else has to be looked at.
  for (size_t first = 0, end; first < count; first = end) {
    const char *path = entries[first].path;
    for (end = first + 1; end < count && !strcmp(entries[end].path, path);) end++;
    size_t from = start_of_name(path, strlen(path));
    if (first) from = shorter(from, own_ending(path, entries[first - 1].path));
    if (end < count) from = shorter(from, own_ending(path, entries[end].path));
    for (size_t i = first; i < end; i++)
      entries[i].choice.name =
          ses_text(l->ses->frame, "%s%s%s", path + from, entries[i].part[0] ? ", " : "", entries[i].part);
  }
  qsort(entries, count, sizeof(*entries), by_name);
}

// ---- Keeping ----

// Naming and sorting thousands of files takes milliseconds, and the list is asked for in every frame that
// shows it. It follows from what has been gathered and from nothing else, so that is what is compared: a kept
// list can't be out of date.
static uint64_t mix(uint64_t hash, const void *bytes, size_t size) { // FNV-1a.
  for (size_t i = 0; i < size; i++) hash = (hash ^ ((const uint8_t *)bytes)[i]) * 0x100000001b3u;
  return hash;
}

static uint64_t made_of(const listing *l) {
  uint64_t hash = 0xcbf29ce484222325u;
  for (size_t i = 0; i < l->entries.count; i++) {
    const entry *e = &l->entries.items[i];
    uint64_t fixed[2] = {e->choice.id.value, (uint64_t)e->choice.missing << 1 | e->after};
    hash = mix(hash, fixed, sizeof(fixed));
    hash = mix(hash, e->path, strlen(e->path) + 1);
    hash = mix(hash, e->part, strlen(e->part) + 1);
  }
  return hash;
}

static void give_up(ses_session *ses, ses_kept_list *kept) {
  ses_release(ses->allocator, kept->items, kept->bytes);
  *kept = (ses_kept_list){0};
}

void ses_choices_free(ses_session *ses) {
  for (size_t i = 0; i < ses->choices.lists.count; i++) give_up(ses, &ses->choices.lists.items[i]);
  SES_FREE(ses->allocator, &ses->choices.lists);
}

// A place for one more: that of a list nobody has asked for lately, or a new one.
static ses_kept_list *free_place(ses_session *ses) {
  for (size_t i = 0; i < ses->choices.lists.count; i++) {
    ses_kept_list *kept = &ses->choices.lists.items[i];
    if (kept->used + 1 >= ses->updates) continue;
    give_up(ses, kept);
    return kept;
  }
  SES_PUSH(ses->allocator, &ses->choices.lists, (ses_kept_list){0});
  return &ses->choices.lists.items[ses->choices.lists.count - 1];
}

// The named and sorted list of what has been gathered. NULL if there is nothing in it.
static const ses_kept_list *named_list(listing *l) {
  if (!l->entries.count) return NULL;
  ses_session *ses = l->ses;
  uint64_t of = made_of(l);
  for (size_t i = 0; i < ses->choices.lists.count; i++) {
    ses_kept_list *kept = &ses->choices.lists.items[i];
    if (kept->of != of || kept->count != l->entries.count) continue;
    kept->used = ses->updates;
    return kept;
  }

  name_entries(l);
  size_t count = l->entries.count, bytes = count * sizeof(ses_choice);
  for (size_t i = 0; i < count; i++) bytes += strlen(l->entries.items[i].choice.name) + 1;
  ses_kept_list *kept = free_place(ses);
  ses->choices.made++;
  *kept = (ses_kept_list){of, ses_make(ses->allocator, bytes), count, bytes, ses->updates};
  char *to = (char *)(kept->items + count);
  for (size_t i = 0; i < count; i++) {
    const ses_choice *from = &l->entries.items[i].choice;
    size_t size = strlen(from->name) + 1;
    kept->items[i] = (ses_choice){from->id, memcpy(to, from->name, size), from->missing};
    to += size;
  }
  return kept;
}

// ---- Asking ----

// Whether a file is still being read. Asking for it is the only way to be told.
static bool is_being_read(ses_session *ses, spfx_id file) {
  const void *blob;
  size_t size;
  return ses->source->get(ses->source->user, file, &blob, &size) == SPFX_LOAD_PENDING;
}

size_t ses_choices(ses_session *ses, const spfx_property *p, ses_choice *out, size_t max) {
  if (!p || p->info->kind != SPFX_KIND_ASSET) return 0;
  size_t now_count = 0;
  const void *value = ses_property_get(ses, p, NULL);
  uint32_t slots = p->info->count > 1 ? p->info->count : 1;
  spfx_id *now = ses_arena_alloc(ses->frame, slots * sizeof(*now));
  for (uint32_t i = 0; value && i < slots; i++) {
    spfx_id id = id_at(p, value, i);
    if (id.value && !holds(now, now_count, id)) now[now_count++] = id;
  }

  listing l = {.ses = ses};
  wanted want = wanted_by(p->info->asset);
  size_t files = spfx_project_assets(ses->project, NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, files * sizeof(*ids));
  files = spfx_project_assets(ses->project, ids, files);
  for (size_t i = 0; i < files; i++) {
    spfx_asset_info info;
    if (!spfx_project_asset(ses->project, ids[i], &info) || info.missing) continue;
    if (takes_file(&want, info.type)) add_entry(&l, ids[i], info.path, "", false);
    if (!want.inside || strcmp(info.type, "model") != 0) continue;
    if (!spfx_project_parts(ses->project, ids[i], NULL, 0) && is_being_read(ses, ids[i]))
      ses->reading = ses->updates + 1; // Asked again as long as someone wants the list.
    add_parts(&l, &info, want.inside, now, now_count);
  }
  for (size_t i = 0; i < now_count; i++)
    if (!is_listed(&l, now[i])) add_odd(&l, p, want.inside, now[i]);
  if (!max) return l.entries.count; // Names would be made for nobody.
  const ses_kept_list *kept = named_list(&l);
  // Names last until the next frame, though the kept list may be given up before that.
  for (size_t i = 0; kept && i < kept->count && i < max; i++) {
    out[i] = kept->items[i];
    out[i].name = ses_text(ses->frame, "%s", kept->items[i].name);
  }
  return l.entries.count;
}
