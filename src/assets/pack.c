#include "assets/pack.h"
#include "base/base.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#define PACK_ALIGN 16u

SPFX_STATIC_ASSERT(sizeof(spfx_pack_header) == 24, "spfx_pack_header layout");
SPFX_STATIC_ASSERT(sizeof(spfx_pack_entry) == 24, "spfx_pack_entry layout");
SPFX_STATIC_ASSERT(sizeof(spfx_pack_path) == 16, "spfx_pack_path layout");

typedef struct pack {
  spfx_asset_source source; // First, so that closing finds the rest.
  spfx_allocator allocator;
  const uint8_t *bytes;
  size_t size;
  void *owned; // The bytes, if they were read here.
  spfx_pack_header head;
} pack;

static spfx_pack_entry entry_at(const pack *p, uint32_t index) {
  spfx_pack_entry entry;
  memcpy(&entry, p->bytes + sizeof(p->head) + (size_t)index * sizeof(entry), sizeof(entry));
  return entry;
}

static spfx_pack_path path_at(const pack *p, uint32_t index) {
  spfx_pack_path path;
  size_t paths = sizeof(p->head) + (size_t)p->head.entry_count * sizeof(spfx_pack_entry);
  memcpy(&path, p->bytes + paths + (size_t)index * sizeof(path), sizeof(path));
  return path;
}

static bool find_entry(const pack *p, spfx_id asset, spfx_pack_entry *out) {
  uint32_t low = 0, high = p->head.entry_count;
  while (low < high) {
    uint32_t middle = low + (high - low) / 2;
    *out = entry_at(p, middle);
    if (out->asset.value == asset.value) return true;
    if (out->asset.value < asset.value)
      low = middle + 1;
    else
      high = middle;
  }
  return false;
}

// Byte order, a shorter path before a longer one that starts with it.
static int compare_paths(spfx_str a, spfx_str b) {
  size_t shorter = BAS_MIN(a.len, b.len);
  int order = shorter ? memcmp(a.ptr, b.ptr, shorter) : 0;
  return order ? order : (a.len > b.len) - (a.len < b.len);
}

static spfx_str path_text(const pack *p, spfx_pack_path path) {
  return (spfx_str){(const char *)p->bytes + path.offset, path.length};
}

// ---- The source ----

static spfx_load_state pack_get(void *user, spfx_id asset, const void **blob, size_t *size) {
  const pack *p = user;
  spfx_pack_entry entry;
  if (!find_entry(p, asset, &entry)) return SPFX_LOAD_UNKNOWN;
  *blob = p->bytes + entry.offset;
  *size = (size_t)entry.size;
  return SPFX_LOAD_READY;
}

// Reads "@" and the 12 digits of an id, 5 bits each with the highest first, up to the end or a space.
static spfx_id read_id(const char *text) {
  static const char digits[33] = "0123456789abcdefghjkmnpqrstvwxyz";
  uint64_t value = 0;
  for (int i = 0; i < 12; i++) {
    const char *digit = text[i + 1] ? strchr(digits, text[i + 1]) : NULL;
    if (!digit || (i == 0 && digit - digits > 9)) return (spfx_id){0};
    value = value << 5 | (uint64_t)(digit - digits);
  }
  return text[13] == 0 || text[13] == ' ' ? (spfx_id){value} : (spfx_id){0};
}

static spfx_id pack_find(void *user, const char *path) {
  const pack *p = user;
  if (path[0] == '@') {
    spfx_id id = read_id(path);
    spfx_pack_entry entry;
    return find_entry(p, id, &entry) ? id : (spfx_id){0};
  }
  spfx_str wanted = bas_str(path);
  uint32_t low = 0, high = p->head.path_count;
  while (low < high) {
    uint32_t middle = low + (high - low) / 2;
    spfx_pack_path record = path_at(p, middle);
    int order = compare_paths(path_text(p, record), wanted);
    if (!order) return record.asset;
    if (order < 0)
      low = middle + 1;
    else
      high = middle;
  }
  return (spfx_id){0};
}

static bool pack_changed(void *user, spfx_id *asset) {
  (void)user;
  (void)asset;
  return false;
}

// ---- Checking ----

static bool damaged(spfx_diag_sink diag, const char *what) {
  bas_report(diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "pack.damaged",
                         .hint = "Export the game again, or copy it again if it was moved."},
             "The game's data is damaged: %s.", what);
  return false;
}

static int compare_offsets(const void *a, const void *b) {
  const spfx_pack_entry *x = a, *y = b;
  return (x->offset > y->offset) - (x->offset < y->offset);
}

// The assets lie after `tables`, inside the file, aligned and apart. `first` receives where they start.
static bool check_entries(const pack *p, uint64_t tables, uint64_t *first, spfx_diag_sink diag) {
  *first = p->size;
  uint32_t count = p->head.entry_count;
  if (!count) return true;
  uint64_t before = 0;
  for (uint32_t i = 0; i < count; i++) {
    spfx_pack_entry entry = entry_at(p, i);
    if (entry.asset.value <= before) return damaged(diag, "its assets are out of order");
    before = entry.asset.value;
    if (entry.offset < tables || entry.offset % PACK_ALIGN || entry.offset > p->size ||
        entry.size > p->size - entry.offset || entry.size < sizeof(spfx_blob_header))
      return damaged(diag, "an asset lies outside it");
  }
  spfx_pack_entry *sorted = BAS_NEW_ARRAY(p->allocator, spfx_pack_entry, count);
  memcpy(sorted, p->bytes + sizeof(p->head), count * sizeof(*sorted));
  qsort(sorted, count, sizeof(*sorted), compare_offsets);
  *first = sorted[0].offset;
  bool apart = true;
  for (uint32_t i = 1; i < count && apart; i++)
    apart = sorted[i - 1].offset + sorted[i - 1].size <= sorted[i].offset;
  BAS_FREE_ARRAY(p->allocator, sorted, count);
  return apart || damaged(diag, "two assets share the same place");
}

static bool check_paths(const pack *p, uint64_t tables, uint64_t first, spfx_diag_sink diag) {
  spfx_str before = {0};
  for (uint32_t i = 0; i < p->head.path_count; i++) {
    spfx_pack_path path = path_at(p, i);
    if (!path.length || path.offset < tables || (uint64_t)path.offset + path.length > first)
      return damaged(diag, "a file name lies outside it");
    spfx_str text = path_text(p, path);
    if (!bas_utf8_valid(text) || memchr(text.ptr, 0, text.len))
      return damaged(diag, "a file name isn't text");
    if (i && compare_paths(before, text) >= 0) return damaged(diag, "its file names are out of order");
    before = text;
    spfx_pack_entry entry;
    if (!find_entry(p, path.asset, &entry)) return damaged(diag, "a file name belongs to no asset");
  }
  return true;
}

static bool check_pack(pack *p, spfx_diag_sink diag) {
  if (p->size < sizeof(p->head)) return damaged(diag, "it's cut short");
  memcpy(&p->head, p->bytes, sizeof(p->head));
  if (p->head.magic != SPFX_PACK_MAGIC) return damaged(diag, "it isn't a pack");
  if (p->head.version != SPFX_PACK_VERSION) {
    bas_report(diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "pack.version",
                           .hint = "Export the game again, so that both come from the same version."},
               "The game's data was made by another version of the engine.");
    return false;
  }
  if (p->head.reserved) return damaged(diag, "its header isn't clean");
  uint64_t tables = sizeof(p->head) + (uint64_t)p->head.entry_count * sizeof(spfx_pack_entry) +
                    (uint64_t)p->head.path_count * sizeof(spfx_pack_path);
  if (tables > p->size) return damaged(diag, "it's cut short");
  uint64_t first;
  if (!check_entries(p, tables, &first, diag) || !check_paths(p, tables, first, diag)) return false;
  spfx_pack_entry entry;
  if (p->head.start_scene.value && !find_entry(p, p->head.start_scene, &entry))
    return damaged(diag, "its first scene is missing");
  return true;
}

// ---- Opening ----

static const spfx_asset_source *open_bytes(spfx_bytes bytes, void *owned, spfx_allocator allocator,
                                           spfx_diag_sink diag) {
  pack *p = BAS_NEW(allocator, pack);
  *p = (pack){.source = {p, pack_get, pack_find, pack_changed},
              .allocator = allocator,
              .bytes = bytes.ptr,
              .size = bytes.len,
              .owned = owned};
  if (check_pack(p, diag)) return &p->source;
  ast_pack_close(&p->source);
  return NULL;
}

const spfx_asset_source *ast_pack_open_bytes(spfx_bytes bytes, spfx_allocator allocator,
                                             spfx_diag_sink diag) {
  return open_bytes(bytes, NULL, bas_allocator_or_default(allocator), diag);
}

static const spfx_asset_source *unreadable(spfx_diag_sink diag, const char *path) {
  bas_report(diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "pack.unreadable",
                         .hint = "Check that the file is there and that you may open it."},
             "The game's data in \"%s\" can't be read: %s.", path, SDL_GetError());
  return NULL;
}

static const spfx_asset_source *read_pack(const char *path, SDL_IOStream *file, spfx_allocator allocator,
                                          spfx_diag_sink diag) {
  Sint64 length = SDL_GetIOSize(file);
  if (length < 0) return unreadable(diag, path);
  if (!length) return damaged(diag, "it's empty"), NULL;
  size_t size = (size_t)length;
  // Asked for directly, because a file too big for the memory is no reason to end the program.
  uint8_t *bytes = (uint64_t)length <= SIZE_MAX ? allocator.fn(allocator.user, NULL, 0, size) : NULL;
  if (!bytes) {
    SDL_SetError("there isn't enough memory for its %lld bytes", (long long)length);
    return unreadable(diag, path);
  }
  size_t done = 0;
  while (done < size) {
    size_t got = SDL_ReadIO(file, bytes + done, size - done);
    if (!got) break;
    done += got;
  }
  if (done == size) return open_bytes((spfx_bytes){bytes, size}, bytes, allocator, diag);
  if (SDL_GetIOStatus(file) == SDL_IO_STATUS_EOF) SDL_SetError("the file ended early");
  unreadable(diag, path);
  bas_free(allocator, bytes, size);
  return NULL;
}

const char *ast_pack_folder(void) {
  // SDL gives the Resources folder of a macOS app, else the program's own.
  const char *folder = SDL_GetBasePath();
  return folder ? folder : "";
}

const spfx_asset_source *ast_pack_open(const char *path, spfx_allocator allocator, spfx_diag_sink diag) {
  allocator = bas_allocator_or_default(allocator);
  char *beside = NULL;
  if (!path) {
    if (SDL_asprintf(&beside, "%s%s", ast_pack_folder(), AST_PACK_NAME) < 0) return NULL;
    path = beside;
  }
  const spfx_asset_source *source = NULL;
  SDL_IOStream *file = SDL_IOFromFile(path, "rb");
  if (file) {
    source = read_pack(path, file, allocator, diag);
    SDL_CloseIO(file);
  } else if (!beside || SDL_GetPathInfo(path, NULL)) {
    unreadable(diag, path);
  }
  SDL_free(beside);
  return source;
}

void ast_pack_close(const spfx_asset_source *source) {
  if (!source) return;
  pack *p = source->user;
  bas_free(p->allocator, p->owned, p->size);
  BAS_DELETE(p->allocator, p);
}
