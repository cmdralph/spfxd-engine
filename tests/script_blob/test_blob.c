#include "script_blob/payload.h"
#include "test.h"

#include <SDL3/SDL.h>

typedef struct seen_diag {
  int count;
  char message[512], path[128];
} seen_diag;

static void remember(void *user, const spfx_diag *diag) {
  seen_diag *seen = user;
  seen->count++;
  snprintf(seen->message, sizeof(seen->message), "%s", diag->message);
  snprintf(seen->path, sizeof(seen->path), "%s", diag->path ? diag->path : "");
  CHECK_STR(diag->code, "script.damaged");
}

static const spfx_script_line sheet_lines[] = {{{0}, {0}, 0, 0}, {{0x51}, {0x52}, 0, 0}};

static const payload_desc everything = {
    .id = 0x1234,
    .path = "sheets/door.sheet.toml",
    .order = -3,
    .sheet = true,
    .fields = {{.name = "speed", .was = "pace", .kind = SPFX_KIND_F64, .number = {6.5}},
               {.name = "lives", .kind = SPFX_KIND_I32, .number = {-3}},
               {.name = "open", .kind = SPFX_KIND_BOOL, .flags = SPFX_FIELD_HIDDEN, .number = {1}},
               {.name = "home", .kind = SPFX_KIND_VEC3, .number = {1, 2, 3}},
               {.name = "tint", .kind = SPFX_KIND_COLOR, .number = {1, 0.5, 0, 1}},
               {.name = "title", .kind = SPFX_KIND_STRING, .capacity = 7, .text = "h\xc3\xa9llo"},
               {.name = "mood", .kind = SPFX_KIND_ENUM, .choices = {"idle", "walk"}, .number = {1}},
               {.name = "target", .kind = SPFX_KIND_ENTITY},
               {.name = "icon", .kind = SPFX_KIND_ASSET, .asset_kind = "image", .asset = {77}}},
    .needs = {"sprite", "light"},
    .lines = sheet_lines,
    .line_count = 2,
    .label = "Every tick: log \"hi\"",
};

// ---- Editing a payload in place

static uint8_t *copy_of(spfx_bytes payload) {
  uint8_t *copy = malloc(payload.len);
  if (!copy) abort();
  memcpy(copy, payload.ptr, payload.len);
  return copy;
}

static size_t entry_at(const uint8_t *bytes, uint32_t kind) {
  size_t at = sizeof(spfx_script_header);
  for (uint32_t found = 0;; at += sizeof(spfx_script_entry)) {
    memcpy(&found, bytes + at, 4);
    if (found == kind) return at;
  }
}

static size_t part_at(const uint8_t *bytes, uint32_t kind) {
  spfx_script_entry entry;
  memcpy(&entry, bytes + entry_at(bytes, kind), sizeof(entry));
  return entry.offset;
}

// Overwrites `size` bytes and checks that the payload is refused with a message holding `expected`.
static void refuses(size_t at, const void *bytes, size_t size, const char *expected) {
  spfx_bytes good = payload_build(&everything);
  uint8_t *bad = copy_of(good);
  memcpy(bad + at, bytes, size);
  seen_diag seen = {0};
  bool ok = spfx_script_blob_check((spfx_bytes){bad, good.len}, (spfx_diag_sink){remember, &seen});
  if (ok || seen.count != 1 || !strstr(seen.message, expected))
    test_fail(__FILE__, __LINE__, "expected \"%s\", got \"%s\" (%d reports)", expected, seen.message,
              seen.count);
  free(bad);
  free((void *)good.ptr);
}

static void refuses_u32(size_t at, uint32_t value, const char *expected) {
  refuses(at, &value, sizeof(value), expected);
}

static void refuses_desc(const payload_desc *desc, const char *expected) {
  spfx_bytes payload = payload_build(desc);
  seen_diag seen = {0};
  bool ok = spfx_script_blob_check(payload, (spfx_diag_sink){remember, &seen});
  if (ok || seen.count != 1 || !strstr(seen.message, expected))
    test_fail(__FILE__, __LINE__, "expected \"%s\", got \"%s\" (%d reports)", expected, seen.message,
              seen.count);
  free((void *)payload.ptr);
}

// ---- Tests

TEST(a_payload_reads_back_as_written) {
  spfx_bytes payload = payload_build(&everything);
  seen_diag seen = {0};
  scr_blob blob;
  bool opened = scr_blob_open(payload, (spfx_diag_sink){remember, &seen}, &blob);
  CHECK_STR(seen.message, "");
  CHECK(opened);
  if (!opened) return;
  CHECK_INT(blob.info.script.value, 0x1234);
  CHECK_INT(blob.info.order, -3);
  CHECK_INT(blob.flags, SPFX_SCRIPT_IS_SHEET);
  CHECK_STR(blob.path, "sheets/door.sheet.toml");
  CHECK_INT(blob.code.len, 2);
  CHECK_INT(blob.field_count, 9);
  spfx_script_field speed = scr_blob_field(&blob, 0), title = scr_blob_field(&blob, 5),
                    mood = scr_blob_field(&blob, 6), icon = scr_blob_field(&blob, 8);
  CHECK_STR(scr_blob_string(&blob, speed.name), "speed");
  CHECK_STR(scr_blob_string(&blob, speed.was), "pace");
  CHECK_NEAR(speed.number[0], 6.5, 0);
  CHECK_STR(scr_blob_string(&blob, title.text), "h\xc3\xa9llo");
  CHECK_INT(scr_field_size(&title), 7);
  CHECK_INT(mood.choice_count, 2);
  CHECK_STR(scr_blob_choice(&blob, mood.first_choice + 1), "walk");
  CHECK_STR(scr_blob_string(&blob, icon.asset_kind), "image");
  CHECK_INT(icon.asset.value, 77);
  CHECK_INT(blob.need_count, 2);
  CHECK_STR(scr_blob_need(&blob, 1), "light");
  CHECK_INT(blob.line_count, 2);
  CHECK_INT(scr_blob_line(&blob, 1).block.value, 0x52);
  CHECK_STR(scr_blob_string(&blob, scr_blob_line(&blob, 1).label), "Every tick: log \"hi\"");
  free((void *)payload.ptr);
}

TEST(a_payload_cut_short_anywhere_is_refused) {
  spfx_bytes payload = payload_build(&everything);
  for (size_t size = 0; size < payload.len; size++) {
    uint8_t *cut = malloc(size ? size : 1);
    if (!cut) abort();
    memcpy(cut, payload.ptr, size);
    // Also with a header that agrees with the shorter size, so that the later checks are reached.
    for (int agree = 0; agree < 2; agree++) {
      uint32_t claimed = (uint32_t)size;
      if (agree && size >= sizeof(spfx_script_header))
        memcpy(cut + offsetof(spfx_script_header, size), &claimed, sizeof(claimed));
      seen_diag seen = {0};
      CHECK(!spfx_script_blob_check((spfx_bytes){cut, size}, (spfx_diag_sink){remember, &seen}));
      CHECK_INT(seen.count, 1);
    }
    free(cut);
  }
  free((void *)payload.ptr);
}

TEST(a_damaged_header_is_refused) {
  uint16_t odd = 0x80;
  refuses_u32(offsetof(spfx_script_header, magic), 1, "isn't a compiled script");
  refuses(offsetof(spfx_script_header, version), &odd, 2, "format 128");
  refuses(offsetof(spfx_script_header, flags), &odd, 2, "unknown flags");
  refuses_u32(offsetof(spfx_script_header, size), 99, "size is wrong");
  refuses_u32(offsetof(spfx_script_header, section_count), 0, "texts are unreadable");
  refuses_u32(offsetof(spfx_script_header, section_count), 0xffffffff, "too long");
}

TEST(damaged_sections_are_refused) {
  spfx_bytes payload = payload_build(&everything);
  const uint8_t *bytes = payload.ptr;
  size_t code = entry_at(bytes, SPFX_SCRIPT_CODE), fields = entry_at(bytes, SPFX_SCRIPT_FIELDS),
         info = entry_at(bytes, SPFX_SCRIPT_INFO), lines = entry_at(bytes, SPFX_SCRIPT_LINES);
  refuses_u32(code, 0, "unknown part");
  refuses_u32(code, 99, "unknown part");
  refuses_u32(code, SPFX_SCRIPT_STRINGS, "one part twice");
  refuses_u32(code + 4, 0, "outside");           // Over the header.
  refuses_u32(code + 4, 0xfffffff0u, "outside"); // Past the end.
  refuses_u32(code + 8, 0xffffffffu, "outside"); // offset + size wraps around.
  refuses_u32(code + 8, 0, "no code");
  refuses_u32(code + 12, 1, "wrong size");
  refuses_u32(fields + 12, 8, "wrong size");
  refuses_u32(fields + 12, 0x2000000u, "wrong size");
  refuses_u32(info + 12, 0, "wrong size");
  refuses_u32(lines + 12, 1, "wrong size");
  uint8_t error_message = 0;
  refuses(part_at(bytes, SPFX_SCRIPT_CODE), &error_message, 1, "no code");
  free((void *)payload.ptr);
}

TEST(damaged_records_are_refused) {
  spfx_bytes payload = payload_build(&everything);
  const uint8_t *bytes = payload.ptr;
  size_t strings = part_at(bytes, SPFX_SCRIPT_STRINGS), info = part_at(bytes, SPFX_SCRIPT_INFO),
         choices = part_at(bytes, SPFX_SCRIPT_CHOICES), needs = part_at(bytes, SPFX_SCRIPT_NEEDS),
         lines = part_at(bytes, SPFX_SCRIPT_LINES);
  uint8_t bad_utf8 = 0xff;
  uint64_t none = 0;
  refuses(strings, "x", 1, "texts are unreadable");
  refuses(strings + 3, &bad_utf8, 1, "texts are unreadable");
  refuses(info - 1, "x", 1, "texts are unreadable"); // The last NUL: strings come right before the info.
  refuses(info, &none, 8, "which script");
  refuses_u32(info + offsetof(spfx_script_info, path), 0, "which script");
  refuses_u32(info + offsetof(spfx_script_info, path), 2, "which script"); // The middle of a string.
  refuses_u32(info + offsetof(spfx_script_info, path), 0xffffffffu, "which script");
  refuses_u32(choices, 0, "choice 1");
  refuses_u32(choices + 4, 0x7fffffff, "choice 2");
  refuses_u32(needs, 0, "component 1");
  refuses_u32(needs + 4, 0xffffff, "component 2");
  refuses_u32(lines + offsetof(spfx_script_line, label), 3, "line 1");
  refuses_u32(lines + sizeof(spfx_script_line) + offsetof(spfx_script_line, zero), 1, "line 2");
  free((void *)payload.ptr);
}

TEST(damaged_fields_are_refused) {
  spfx_bytes payload = payload_build(&everything);
  size_t fields = part_at(payload.ptr, SPFX_SCRIPT_FIELDS), size = sizeof(spfx_script_field);
  size_t title = fields + 5 * size, mood = fields + 6 * size, icon = fields + 8 * size;
  uint8_t kinds[] = {SPFX_KIND_NONE, SPFX_KIND_U32, SPFX_KIND_F32, SPFX_KIND_VEC2, SPFX_KIND_RECT, 200};
  for (int i = 0; i < BAS_COUNT(kinds); i++)
    refuses(fields + offsetof(spfx_script_field, kind), &kinds[i], 1, "kind scripts don't have");
  uint8_t flags = 0xff;
  uint16_t small = 6;
  double nan = (double)NAN, half = 0.5, huge = 1e300;
  refuses(fields + offsetof(spfx_script_field, flags), &flags, 1, "unknown flags");
  refuses_u32(fields + offsetof(spfx_script_field, name), 0, "no usable name");
  refuses_u32(fields + offsetof(spfx_script_field, was), 1u << 30, "earlier name");
  refuses_u32(fields + offsetof(spfx_script_field, zero), 1, "kind scripts don't have");
  refuses_u32(fields + offsetof(spfx_script_field, choice_count), 1, "isn't a choice");
  refuses(fields + offsetof(spfx_script_field, number), &nan, 8, "number that isn't one");
  refuses(fields + size + offsetof(spfx_script_field, number), &half, 8, "whole number");
  refuses(fields + size + offsetof(spfx_script_field, number), &huge, 8, "whole number");
  refuses(fields + 2 * size + offsetof(spfx_script_field, number), &half, 8, "neither true nor false");
  refuses(fields + 3 * size + offsetof(spfx_script_field, number), &huge, 8, "too large");
  refuses(title + offsetof(spfx_script_field, capacity), &small, 2, "doesn't fit");
  refuses_u32(title + offsetof(spfx_script_field, text), 1u << 29, "doesn't fit");
  refuses_u32(mood + offsetof(spfx_script_field, choice_count), 0, "out of range");
  refuses_u32(mood + offsetof(spfx_script_field, choice_count), 3, "out of range");
  refuses_u32(mood + offsetof(spfx_script_field, first_choice), 0xffffffffu, "out of range");
  refuses(mood + offsetof(spfx_script_field, number), &half, 8, "doesn't have");
  refuses_u32(icon + offsetof(spfx_script_field, asset_kind), 0, "no kind of asset");
  free((void *)payload.ptr);
}

TEST(names_must_be_usable_and_different) {
  static const char *const bad[] = {"Speed", "9lives", "a-b",      "entity",  "run",   "run_once",
                                    "stop",  "source", "disabled", "started", "spfx_x"};
  for (int i = 0; i < BAS_COUNT(bad); i++)
    refuses_desc(&(payload_desc){.id = 1, .fields = {{.name = bad[i], .kind = SPFX_KIND_F64}}},
                 "no usable name");
  refuses_desc(
      &(payload_desc){
          .id = 1, .fields = {{.name = "a", .kind = SPFX_KIND_F64}, {.name = "a", .kind = SPFX_KIND_BOOL}}},
      "two fields named \"a\"");
  refuses_desc(
      &(payload_desc){.id = 1, .fields = {{.name = "a", .kind = SPFX_KIND_ENUM, .choices = {"x", "x"}}}},
      "same choice twice");
  refuses_desc(&(payload_desc){.id = 1,
                               .fields = {{.name = "a", .kind = SPFX_KIND_STRING, .capacity = 2048},
                                          {.name = "b", .kind = SPFX_KIND_STRING, .capacity = 2048}}},
               "more than the 4096 allowed");
  refuses_desc(&(payload_desc){.id = 1, .lines = sheet_lines, .line_count = 2}, "table of lines");
}

TEST(the_pinned_luau_is_the_one_payloads_name) {
  size_t size = 0;
  char *manifest = SDL_LoadFile("deps/deps.json", &size);
  CHECK(manifest != NULL);
  if (!manifest) return;
  char expected[64];
  snprintf(expected, sizeof(expected), "\"version\": \"0.%d\"", SPFX_SCRIPT_LUAU);
  const char *luau = strstr(manifest, "\"name\": \"luau\"");
  const char *version = luau ? strstr(luau, "\"version\"") : NULL;
  CHECK(version && !strncmp(version, expected, strlen(expected)));
  SDL_free(manifest);
}
