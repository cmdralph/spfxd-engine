// The project-relative path rules, and the parts of the system layer that are the same on every system.
#include "os.h"

#include <stdio.h>
#include <stdlib.h>

// ---- Path rules ----

static bool ascii_equal_folded(const char *a, const char *b, size_t len) {
  for (size_t i = 0; i < len; i++) {
    char c = a[i] >= 'A' && a[i] <= 'Z' ? (char)(a[i] + 32) : a[i];
    if (c != b[i]) return false;
  }
  return true;
}

// Windows treats these as devices in every folder, whatever follows the first dot.
static bool device_name(const char *name, size_t len) {
  size_t stem = 0;
  while (stem < len && name[stem] != '.') stem++;
  while (stem && name[stem - 1] == ' ') stem--;
  static const char *const plain[] = {"con", "prn", "aux", "nul", "conin$", "conout$"};
  for (int i = 0; i < BAS_COUNT(plain); i++)
    if (stem == strlen(plain[i]) && ascii_equal_folded(name, plain[i], stem)) return true;
  if (stem < 4 || !(ascii_equal_folded(name, "com", 3) || ascii_equal_folded(name, "lpt", 3))) return false;
  if (stem == 4) return name[3] >= '0' && name[3] <= '9';
  // The superscript digits one, two and three count as digits to Windows.
  return stem == 5 && (unsigned char)name[3] == 0xc2 &&
         ((unsigned char)name[4] == 0xb9 || (unsigned char)name[4] == 0xb2 || (unsigned char)name[4] == 0xb3);
}

static const char *bad_bytes(spfx_str path) {
  for (size_t i = 0; i < path.len; i++) {
    unsigned char c = (unsigned char)path.ptr[i];
    if (!c) return "it contains a NUL character";
    if (c < 0x20 || c == 0x7f) return "it contains a control character";
    // U+0080 to U+009F. The text is already known to be UTF-8.
    if (c == 0xc2 && (unsigned char)path.ptr[i + 1] < 0xa0) return "it contains a control character";
    if (c == '\\') return "it contains a backslash; use forward slashes";
    if (strchr(":<>\"|?*", c)) return "it contains one of : < > \" | ? *, which Windows does not allow";
  }
  return NULL;
}

static const char *normalise(spfx_str path, char *out, size_t limit) {
  out[0] = 0;
  if (!path.len) return "it is empty";
  if (path.ptr[0] == '/') return "it is absolute; paths start inside the project folder";
  if (path.len > 1 && path.ptr[1] == ':') return "it names a drive; paths start inside the project folder";
  if (!bas_utf8_valid(path)) return "it is not valid UTF-8";
  const char *problem = bad_bytes(path);
  if (problem) return problem;

  size_t written = 0;
  for (size_t start = 0, end; start < path.len; start = end + 1) {
    for (end = start; end < path.len && path.ptr[end] != '/';) end++;
    const char *name = path.ptr + start;
    size_t len = end - start;
    if (!len || (len == 1 && name[0] == '.')) continue;
    if (len == 2 && name[0] == '.' && name[1] == '.')
      problem = "it uses \"..\" to leave a folder";
    else if (name[len - 1] == '.' || name[len - 1] == ' ')
      problem = "a name in it ends with a dot or a space";
    else if (device_name(name, len))
      problem = "a name in it is a Windows device name, such as con or nul";
    else if (written + (written > 0) + len > limit)
      problem = "it is longer than 1,024 bytes";
    if (problem) {
      out[0] = 0;
      return problem;
    }
    if (written) out[written++] = '/';
    memcpy(out + written, name, len);
    written += len;
    out[written] = 0;
  }
  return written ? NULL : "it names nothing";
}

const char *tls_path_normalise(spfx_str path, char out[TLS_PATH_MAX + 1]) {
  return normalise(path, out, TLS_PATH_MAX);
}

bool tls_path_for_call(const char *path, bool root_allowed, char out[TLS_PATH_BUFFER]) {
  out[0] = 0;
  if (!path) return false;
  if (!*path) return root_allowed;
  size_t len = strlen(path), suffix = strlen(TLS_TEMP_SUFFIX);
  bool temporary = len >= suffix && !strcmp(path + len - suffix, TLS_TEMP_SUFFIX);
  return !normalise(bas_str(path), out, TLS_PATH_MAX + (temporary ? suffix : 0));
}

// Capitals from U+0180 on whose small letters follow no pattern, mostly for African languages.
static uint32_t fold_single(uint32_t c) {
  static const uint16_t pairs[][2] = {
      {0x181, 0x253}, {0x186, 0x254},  {0x189, 0x256}, {0x18a, 0x257}, {0x18e, 0x1dd}, {0x18f, 0x259},
      {0x190, 0x25b}, {0x193, 0x260},  {0x194, 0x263}, {0x196, 0x269}, {0x197, 0x268}, {0x19c, 0x26f},
      {0x19d, 0x272}, {0x19f, 0x275},  {0x1a6, 0x280}, {0x1a9, 0x283}, {0x1ae, 0x288}, {0x1b1, 0x28a},
      {0x1b2, 0x28b}, {0x1b7, 0x292},  {0x1f6, 0x195}, {0x1f7, 0x1bf}, {0x220, 0x19e}, {0x23a, 0x2c65},
      {0x23d, 0x19a}, {0x23e, 0x2c66}, {0x243, 0x180}, {0x244, 0x289}, {0x245, 0x28c}};
  for (int i = 0; i < BAS_COUNT(pairs); i++)
    if (pairs[i][0] == c) return pairs[i][1];
  return c;
}

// Latin Extended-B, where most capitals stand right before their small letters.
static uint32_t fold_extended(uint32_t c) {
  // The digraphs come as capital, capital with a small second letter, and small.
  if (c >= 0x1c4 && c <= 0x1cc) return 0x1c6 + (c - 0x1c4) / 3 * 3;
  if (c >= 0x1f1 && c <= 0x1f3) return 0x1f3;
  if ((c >= 0x182 && c <= 0x185) || (c >= 0x1a0 && c <= 0x1a5) || (c >= 0x1de && c <= 0x1ef) || c == 0x1f4 ||
      (c >= 0x1f8 && c <= 0x21f) || (c >= 0x222 && c <= 0x233) || (c >= 0x246 && c <= 0x24f))
    return c | 1;
  if (c >= 0x1cd && c <= 0x1dc) return c & 1 ? c + 1 : c;
  static const uint16_t followed[] = {0x187, 0x18b, 0x191, 0x198, 0x1a7, 0x1ac, 0x1af,
                                      0x1b3, 0x1b5, 0x1b8, 0x1bc, 0x23b, 0x241};
  for (int i = 0; i < BAS_COUNT(followed); i++)
    if (followed[i] == c) return c + 1;
  return fold_single(c);
}

// Greek with breathings and accents, as older Greek is written.
static uint32_t fold_polytonic(uint32_t c) {
  // Up to here every second group of eight holds the capitals of the eight before it.
  if (c < 0x1fb0) return c & 8 ? c - 8 : c;
  static const uint16_t pairs[][2] = {{0x1fb8, 0x1fb0}, {0x1fb9, 0x1fb1}, {0x1fba, 0x1f70}, {0x1fbb, 0x1f71},
                                      {0x1fbc, 0x1fb3}, {0x1fc8, 0x1f72}, {0x1fc9, 0x1f73}, {0x1fca, 0x1f74},
                                      {0x1fcb, 0x1f75}, {0x1fcc, 0x1fc3}, {0x1fd8, 0x1fd0}, {0x1fd9, 0x1fd1},
                                      {0x1fda, 0x1f76}, {0x1fdb, 0x1f77}, {0x1fe8, 0x1fe0}, {0x1fe9, 0x1fe1},
                                      {0x1fea, 0x1f7a}, {0x1feb, 0x1f7b}, {0x1fec, 0x1fe5}, {0x1ff8, 0x1f78},
                                      {0x1ff9, 0x1f79}, {0x1ffa, 0x1f7c}, {0x1ffb, 0x1f7d}, {0x1ffc, 0x1ff3}};
  for (int i = 0; i < BAS_COUNT(pairs); i++)
    if (pairs[i][0] == c) return pairs[i][1];
  return c;
}

// The lower-case form of a letter in the scripts that have case and are likely in file names.
static uint32_t fold(uint32_t c) {
  if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32 : c;
  if (c >= 0xc0 && c <= 0xde) return c == 0xd7 ? c : c + 32;
  // Latin Extended-A alternates capital and small letters, with the parity changing twice.
  if ((c >= 0x100 && c <= 0x12f) || (c >= 0x132 && c <= 0x137) || (c >= 0x14a && c <= 0x177)) return c | 1;
  if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e)) return c & 1 ? c + 1 : c;
  if (c == 0x178) return 0xff;
  if (c == 0x17f) return 's'; // long s
  if (c >= 0x180 && c <= 0x24f) return fold_extended(c);
  if ((c >= 0x1e00 && c <= 0x1e95) || (c >= 0x1ea0 && c <= 0x1eff)) return c | 1;
  if (c == 0x1e9b) return 0x1e61;
  if (c == 0x1e9e) return 0xdf;
  if (c >= 0x1f00 && c <= 0x1fff) return fold_polytonic(c);
  if ((c >= 0x370 && c <= 0x373) || c == 0x376 || (c >= 0x3d8 && c <= 0x3ef)) return c | 1;
  if (c == 0x386) return 0x3ac;
  if (c >= 0x388 && c <= 0x38a) return c + 37;
  if (c == 0x38c) return 0x3cc;
  if (c == 0x38e || c == 0x38f) return c + 63;
  if (c >= 0x391 && c <= 0x3ab && c != 0x3a2) return c + 32;
  if (c == 0x3c2) return 0x3c3; // final sigma
  if (c >= 0x400 && c <= 0x40f) return c + 80;
  if (c >= 0x410 && c <= 0x42f) return c + 32;
  if ((c >= 0x460 && c <= 0x481) || (c >= 0x48a && c <= 0x4bf) || (c >= 0x4d0 && c <= 0x52f)) return c | 1;
  if (c == 0x4c0) return 0x4cf;
  if (c >= 0x4c1 && c <= 0x4ce) return c & 1 ? c + 1 : c;
  if (c >= 0x531 && c <= 0x556) return c + 48;
  if (c >= 0xff21 && c <= 0xff3a) return c + 32;
  return c;
}

int tls_path_compare_folded(const char *a, const char *b) {
  spfx_str left = bas_str(a), right = bas_str(b);
  size_t i = 0, j = 0;
  for (;;) {
    uint32_t x = fold(bas_utf8_next(left, &i)), y = fold(bas_utf8_next(right, &j));
    if (x != y) return x < y ? -1 : 1;
    if (!x) return 0;
  }
}

// ---- Files ----

const char *tls_os_explain(tls_os_status status) {
  switch (status) {
  case TLS_OS_OK: return "it worked";
  case TLS_OS_NOT_FOUND: return "there is no such file or folder";
  case TLS_OS_BAD_PATH: return "the name is not allowed";
  case TLS_OS_LINK: return "a link is in the way, and links are not followed";
  case TLS_OS_WRONG_KIND: return "a file and a folder are in each other's place";
  case TLS_OS_EXISTS: return "it already exists";
  case TLS_OS_NOT_EMPTY: return "the folder is not empty";
  case TLS_OS_DENIED: return "permission was refused, or it is read-only";
  case TLS_OS_BUSY: return "another program is using it";
  case TLS_OS_FULL: return "the disk or a system limit is full";
  case TLS_OS_TOO_BIG: return "it is larger than the limit";
  case TLS_OS_FAILED: break;
  }
  return "the system reported an error";
}

void tls_os_data_free(spfx_allocator a, tls_os_data *data) {
  bas_free(bas_allocator_or_default(a), data->bytes, data->size + 1);
  *data = (tls_os_data){0};
}

tls_os_status tls_os_collect(tls_os_read_fn read, void *user, uint64_t size_hint, size_t max_size,
                             spfx_allocator a, tls_os_data *out) {
  *out = (tls_os_data){0};
  size_t limit = BAS_MIN(max_size, SIZE_MAX / 4);
  if (size_hint > limit) return TLS_OS_TOO_BIG;
  a = bas_allocator_or_default(a);
  // One byte more than expected, so the read that finds the end has somewhere to go.
  size_t capacity = (size_t)size_hint + 1, size = 0;
  uint8_t *bytes = bas_alloc(a, capacity);
  tls_os_status status = TLS_OS_OK;
  for (;;) {
    if (size == capacity) {
      if (size > limit) break;
      size_t grown = BAS_MIN(BAS_MAX(capacity * 2, (size_t)4096), limit + 1);
      bytes = bas_realloc(a, bytes, capacity, grown);
      capacity = grown;
    }
    ptrdiff_t n = read(user, bytes + size, BAS_MIN(capacity - size, (size_t)1 << 30));
    if (n < 0) status = TLS_OS_FAILED;
    if (n <= 0) break;
    size += (size_t)n;
  }
  if (status == TLS_OS_OK && size > limit) status = TLS_OS_TOO_BIG;
  if (status != TLS_OS_OK) {
    bas_free(a, bytes, capacity);
    return status;
  }
  out->bytes = bas_realloc(a, bytes, capacity, size + 1);
  out->bytes[size] = 0;
  out->size = size;
  return TLS_OS_OK;
}

// A name beside the target that no other writer is using. Where the target's own name with a tag would be too
// long, the tag stands alone.
static void temporary_name(const tls_os *os, const char *target, char out[TLS_PATH_BUFFER]) {
  uint64_t bits = 0;
  if (os->random_u64(os->user, &bits) != TLS_OS_OK) bits = os->clock_ns(os->user);
  const char *slash = strrchr(target, '/'), *name = slash ? slash + 1 : target;
  int folder = (int)(name - target);
  size_t tail = 9 + strlen(TLS_TEMP_SUFFIX); // "." and eight digits.
  unsigned tag = (unsigned)(bits ^ bits >> 32);
  if (strlen(name) + tail <= 255 && strlen(target) + tail < TLS_PATH_BUFFER)
    snprintf(out, TLS_PATH_BUFFER, "%s.%08x%s", target, tag, TLS_TEMP_SUFFIX);
  else if ((size_t)folder + tail - 1 < TLS_PATH_BUFFER)
    snprintf(out, TLS_PATH_BUFFER, "%.*s%08x%s", folder, target, tag, TLS_TEMP_SUFFIX);
  else
    snprintf(out, TLS_PATH_BUFFER, "%s%s", target, TLS_TEMP_SUFFIX);
}

tls_os_status tls_os_replace(const tls_os *os, const char *root, const char *path, const void *data,
                             size_t size) {
  char target[TLS_PATH_MAX + 1], temporary[TLS_PATH_BUFFER];
  if (!path || tls_path_normalise(bas_str(path), target)) return TLS_OS_BAD_PATH;
  temporary_name(os, target, temporary);
  tls_os_status status = os->write_file(os->user, root, temporary, data, size);
  if (status != TLS_OS_OK) return status;
  status = os->rename_file(os->user, root, temporary, target);
  if (status != TLS_OS_OK) {
    os->remove_path(os->user, root, temporary);
    return status;
  }
  char *slash = strrchr(target, '/');
  if (slash) *slash = 0;
  return os->sync_folder(os->user, root, slash ? target : "");
}

int64_t tls_os_time_ns(int64_t seconds, int64_t nanoseconds) {
  const int64_t limit = INT64_MAX / 1000000000 - 1;
  if (seconds > limit) return INT64_MAX;
  if (seconds < -limit) return INT64_MIN;
  return seconds * 1000000000 + nanoseconds;
}

// ---- Lists ----

void tls_os_list_add(tls_os_list *list, const char *path, const tls_os_info *info, bool usable) {
  tls_os_entry entry = {bas_arena_strdup(&list->names, bas_str(path)), *info, usable};
  BAS_PUSH(list->names.allocator, list, entry);
}

static int by_path(const void *a, const void *b) {
  return strcmp(((const tls_os_entry *)a)->path, ((const tls_os_entry *)b)->path);
}

void tls_os_list_sort(tls_os_list *list) {
  if (list->count) qsort(list->items, (size_t)list->count, sizeof(list->items[0]), by_path);
}

void tls_os_list_free(tls_os_list *list) {
  BAS_ARRAY_FREE(list->names.allocator, list);
  bas_arena_free(&list->names);
  list->failed[0] = 0;
}

// ---- Collected changes ----

void tls_path_set_init(tls_path_set *set, spfx_allocator a) {
  *set = (tls_path_set){0};
  bas_arena_init(&set->names, a, 16 * 1024);
  bas_map_init(&set->seen, a);
}

void tls_path_set_free(tls_path_set *set) {
  BAS_ARRAY_FREE(set->names.allocator, &set->paths);
  bas_map_free(&set->seen);
  bas_arena_free(&set->names);
}

static void forget_paths(tls_path_set *set) {
  bas_arena_reset(&set->names);
  bas_map_clear(&set->seen);
  set->paths.count = 0;
}

void tls_path_set_rescan(tls_path_set *set) {
  forget_paths(set);
  set->rescan = true;
}

void tls_path_set_add(tls_path_set *set, const char *path) {
  char normal[TLS_PATH_BUFFER];
  if (set->rescan || !tls_path_for_call(path, false, normal)) return;
  uint64_t key = bas_hash_str(bas_str(normal)), index;
  if (!key) key = 1;
  if (bas_map_get(&set->seen, key, &index) && !strcmp(set->paths.items[index], normal)) return;
  if (set->paths.count == TLS_WATCH_MAX_PATHS) {
    tls_path_set_rescan(set);
    return;
  }
  bas_map_set(&set->seen, key, (uint64_t)set->paths.count);
  BAS_PUSH(set->names.allocator, &set->paths, bas_arena_strdup(&set->names, bas_str(normal)));
}

static int by_text(const void *a, const void *b) {
  return strcmp(*(const char *const *)a, *(const char *const *)b);
}

bool tls_path_set_take(tls_path_set *pending, tls_path_set *delivered, tls_changes *out) {
  forget_paths(delivered);
  delivered->rescan = false;
  tls_path_set swap = *delivered;
  *delivered = *pending;
  *pending = swap;
  if (delivered->paths.count)
    qsort(delivered->paths.items, (size_t)delivered->paths.count, sizeof(char *), by_text);
  *out = (tls_changes){delivered->rescan, delivered->paths.items, delivered->paths.count};
  return out->rescan || out->count;
}
