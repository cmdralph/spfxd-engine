#include "export/codesign.h"
#include "export/macho.h"
#include "test.h"
#include "tools.h"

#include <SDL3/SDL.h>

// ---- Helpers

typedef struct seen_diag {
  int count;
  char code[64], message[512], path[256];
  int line;
} seen_diag;

static void remember(void *user, const spfx_diag *diag) {
  seen_diag *seen = user;
  seen->count++;
  snprintf(seen->code, sizeof(seen->code), "%s", diag->code);
  snprintf(seen->message, sizeof(seen->message), "%s", diag->message);
  snprintf(seen->path, sizeof(seen->path), "%s", diag->path ? diag->path : "");
  seen->line = diag->line;
}

enum {
  IMAGE_SIZE = 0x4000 + 0x123, // Not a multiple of 16, so the signature needs padding before it.
  TEXT_CONTENT = 0x400,
  LINKEDIT_COMMAND = 32 + 72 + 80,
  COMMANDS_END = LINKEDIT_COMMAND + 72,
};

static void put_segment(uint8_t *p, const char *name, uint64_t address, uint64_t memory, uint64_t offset,
                        uint64_t size, uint32_t sections) {
  exp_put_le32(p, 0x19);
  exp_put_le32(p + 4, 72 + 80 * sections);
  memcpy(p + 8, name, strlen(name));
  exp_put_le64(p + 24, address);
  exp_put_le64(p + 32, memory);
  exp_put_le64(p + 40, offset);
  exp_put_le64(p + 48, size);
  exp_put_le32(p + 64, sections);
}

// A program with one section of code and a little link data, without a signature.
static void make_program(uint8_t image[IMAGE_SIZE], uint32_t cpu) {
  memset(image, 0, IMAGE_SIZE);
  for (int i = TEXT_CONTENT; i < IMAGE_SIZE; i++) image[i] = (uint8_t)(i * 7 + (i >> 8));
  exp_put_le32(image, 0xfeedfacf);
  exp_put_le32(image + 4, cpu);
  exp_put_le32(image + 12, 2);
  exp_put_le32(image + 16, 2);
  exp_put_le32(image + 20, COMMANDS_END - 32);
  put_segment(image + 32, "__TEXT", 0x100000000, 0x4000, 0, 0x4000, 1);
  uint8_t *section = image + 32 + 72;
  memcpy(section, "__text", 6);
  memcpy(section + 16, "__TEXT", 6);
  exp_put_le64(section + 40, 0x4000 - TEXT_CONTENT);
  exp_put_le32(section + 48, TEXT_CONTENT);
  put_segment(image + LINKEDIT_COMMAND, "__LINKEDIT", 0x100004000, 0x4000, 0x4000, IMAGE_SIZE - 0x4000, 0);
}

static const char INFO[] = "<plist version=\"1.0\"><dict/></plist>";

static exp_sign_desc make_desc(const void *program, size_t size, seen_diag *seen) {
  *seen = (seen_diag){0};
  return (exp_sign_desc){.identifier = "com.example.lantern",
                         .executable = {program, size},
                         .info_plist = {INFO, sizeof(INFO) - 1},
                         .diag = {remember, seen}};
}

static void expect_failure(const exp_sign_desc *desc, seen_diag *seen, const char *code) {
  exp_sign_result result;
  seen->count = 0;
  bool signed_anyway = exp_codesign_adhoc(desc, &result);
  CHECK(!signed_anyway);
  CHECK(!result.executable && !result.code_resources);
  CHECK_INT(seen->count, 1);
  CHECK_STR(seen->code, code);
  exp_sign_result_free(desc, &result);
}

static bool hash_is(const uint8_t *stored, const void *data, size_t size) {
  tls_sha256 hash = tls_sha256_of(data, size);
  return !memcmp(stored, hash.bytes, 32);
}

// A blob of the signature by slot, or NULL.
static const uint8_t *find_blob(const uint8_t *signature, uint32_t slot) {
  uint32_t count = exp_be32(signature + 8);
  for (uint32_t i = 0; i < count; i++)
    if (exp_be32(signature + 12 + 8 * i) == slot) return signature + exp_be32(signature + 16 + 8 * i);
  return NULL;
}

// Checks every number and hash in the signature of a signed slice and returns the signature.
static const uint8_t *check_slice(const uint8_t *image, size_t size, uint32_t page_shift,
                                  const exp_sign_result *result) {
  seen_diag seen = {0};
  exp_macho macho;
  exp_macho_slice slice = {exp_le32(image + 4), 0, 0, {image, size}};
  CHECK(exp_macho_parse(&slice, (spfx_diag_sink){remember, &seen}, &macho));
  CHECK(macho.signature_command != 0);
  if (!macho.signature_command) return NULL;
  uint64_t code_size = macho.code_size;
  CHECK_INT(code_size % 16, 0);
  CHECK_INT(exp_le32(image + macho.signature_command + 12), size - code_size);
  const uint8_t *linkedit = image + macho.linkedit_command;
  CHECK_INT(exp_le64(linkedit + 40) + exp_le64(linkedit + 48), size);
  CHECK(exp_le64(linkedit + 32) >= exp_le64(linkedit + 48));
  CHECK_INT(exp_le64(linkedit + 32) % 0x4000, 0);

  const uint8_t *signature = image + code_size;
  CHECK_INT(exp_be32(signature), 0xfade0cc0);
  CHECK(exp_be32(signature + 4) <= size - code_size);
  const uint8_t *directory = find_blob(signature, 0);
  CHECK(directory != NULL);
  if (!directory) return NULL;
  CHECK_INT(exp_be32(directory), 0xfade0c02);
  CHECK_INT(exp_be32(directory + 8), 0x20400);
  CHECK_INT(exp_be32(directory + 12), 2);
  CHECK_INT(exp_be32(directory + 32), code_size);
  CHECK_INT(directory[36], 32);
  CHECK_INT(directory[37], 2);
  CHECK_INT(directory[39], page_shift);
  CHECK_STR((const char *)directory + exp_be32(directory + 20), "com.example.lantern");
  const uint8_t *hashes = directory + exp_be32(directory + 16);
  uint32_t pages = exp_be32(directory + 28);
  size_t page_size = (size_t)1 << page_shift;
  CHECK_INT(pages, (code_size + page_size - 1) / page_size);
  CHECK_INT(exp_be32(directory + 4), (hashes - directory) + 32 * (ptrdiff_t)pages);
  for (uint32_t i = 0; i < pages; i++) {
    size_t start = i * page_size;
    CHECK(hash_is(hashes + (size_t)i * 32, image + start, BAS_MIN(page_size, code_size - start)));
  }
  CHECK(hash_is(hashes - 32, INFO, sizeof(INFO) - 1));
  static const uint8_t requirements[12] = {0xfa, 0xde, 0x0c, 0x01, 0, 0, 0, 12};
  CHECK(hash_is(hashes - 64, requirements, 12));
  CHECK(!memcmp(find_blob(signature, 2), requirements, 12));
  CHECK(hash_is(hashes - 96, result->code_resources, result->code_resources_size));
  static const uint8_t cms[8] = {0xfa, 0xde, 0x0b, 0x01, 0, 0, 0, 8};
  CHECK(!memcmp(find_blob(signature, 0x10000), cms, 8));
  return signature;
}

static bool result_contains(const exp_sign_result *result, const char *text) {
  size_t length = strlen(text);
  for (size_t i = 0; i + length <= result->code_resources_size; i++)
    if (!memcmp(result->code_resources + i, text, length)) return true;
  return false;
}

// ---- Programs

TEST(sign_adds_a_signature_with_correct_hashes) {
  static uint8_t program[IMAGE_SIZE];
  static const struct {
    uint32_t cpu, page_shift;
  } cases[] = {{EXP_CPU_ARM64, 14}, {EXP_CPU_X86_64, 12}};
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    make_program(program, cases[i].cpu);
    seen_diag seen;
    exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
    exp_sign_result result;
    CHECK(exp_codesign_adhoc(&desc, &result));
    CHECK_INT(seen.count, 0);
    const uint8_t *image = result.executable;
    check_slice(image, result.executable_size, cases[i].page_shift, &result);
    CHECK_INT(exp_le32(image + 16), 3);
    CHECK_INT(exp_le32(image + COMMANDS_END), 0x1d);
    CHECK(!memcmp(image + TEXT_CONTENT, program + TEXT_CONTENT, IMAGE_SIZE - TEXT_CONTENT));
    exp_sign_result_free(&desc, &result);
    CHECK(!result.executable && !result.code_resources);
  }
}

TEST(sign_replaces_an_existing_signature) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  seen_diag seen;
  exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
  exp_sign_file file = {SPFX_STR("Resources/game.pack"), {"data", 4}};
  desc.files = &file;
  desc.file_count = 1;
  desc.entitlements = "<plist version=\"1.0\"><dict><key>a</key><true/></dict></plist>";
  exp_sign_result long_one, again, direct;
  CHECK(exp_codesign_adhoc(&desc, &long_one));

  exp_sign_desc plain = make_desc(long_one.executable, long_one.executable_size, &seen);
  CHECK(exp_codesign_adhoc(&plain, &again));
  check_slice(again.executable, again.executable_size, 14, &again);
  CHECK(again.executable_size < long_one.executable_size);
  plain.executable = (spfx_bytes){program, sizeof(program)};
  CHECK(exp_codesign_adhoc(&plain, &direct));
  CHECK(again.executable_size == direct.executable_size &&
        !memcmp(again.executable, direct.executable, direct.executable_size));
  exp_sign_result_free(&plain, &direct);
  exp_sign_result_free(&plain, &again);
  exp_sign_result_free(&desc, &long_one);
}

static size_t make_universal(uint8_t *out) {
  static const uint32_t cpus[] = {EXP_CPU_X86_64, EXP_CPU_ARM64};
  memset(out, 0, 0x4000);
  exp_put_be32(out, 0xcafebabe);
  exp_put_be32(out + 4, 2);
  size_t at = 0x1000;
  for (int i = 0; i < 2; i++) {
    uint8_t *entry = out + 8 + 20 * i;
    exp_put_be32(entry, cpus[i]);
    exp_put_be32(entry + 8, (uint32_t)at);
    exp_put_be32(entry + 12, IMAGE_SIZE);
    exp_put_be32(entry + 16, 12);
    make_program(out + at, cpus[i]);
    at += 0x5000;
  }
  return at - 0x5000 + IMAGE_SIZE;
}

TEST(sign_handles_every_processor_of_a_universal_program) {
  static uint8_t universal[0xc000];
  size_t size = make_universal(universal);
  seen_diag seen;
  exp_sign_desc desc = make_desc(universal, size, &seen);
  exp_sign_result result;
  CHECK(exp_codesign_adhoc(&desc, &result));
  const uint8_t *file = result.executable;
  CHECK_INT(exp_be32(file), 0xcafebabe);
  CHECK_INT(exp_be32(file + 4), 2);
  uint32_t end = 0;
  for (int i = 0; i < 2; i++) {
    const uint8_t *entry = file + 8 + 20 * i;
    uint32_t offset = exp_be32(entry + 8), length = exp_be32(entry + 12);
    CHECK_INT(offset % 0x4000, 0);
    CHECK(offset >= end);
    end = offset + length;
    CHECK_INT(exp_be32(entry), i ? EXP_CPU_ARM64 : EXP_CPU_X86_64);
    check_slice(file + offset, length, i ? 14 : 12, &result);
  }
  CHECK_INT(end, result.executable_size);
  exp_sign_result_free(&desc, &result);
}

TEST(sign_refuses_a_universal_program_with_a_bad_table) {
  static uint8_t universal[0xc000];
  static const struct {
    int at;
    uint32_t value;
  } damages[] = {
      {4, 0},           {4, 17},           {8 + 8, 0xfffff000}, {8 + 12, 0xffffffff}, {8 + 8, 8},
      {28 + 8, 0x1000}, {28 + 12, 0xffff}, {8 + 16, 32},        {8, EXP_CPU_ARM64},
  };
  for (int i = 0; i < BAS_COUNT(damages); i++) {
    size_t size = make_universal(universal);
    exp_put_be32(universal + damages[i].at, damages[i].value);
    seen_diag seen;
    exp_sign_desc desc = make_desc(universal, size, &seen);
    expect_failure(&desc, &seen, "export.sign-damaged-program");
  }
  size_t size = make_universal(universal);
  exp_put_be32(universal, 0xcafebabf);
  seen_diag seen;
  exp_sign_desc desc = make_desc(universal, size, &seen);
  expect_failure(&desc, &seen, "export.sign-unsupported-program");
}

TEST(sign_needs_room_for_a_load_command) {
  static uint8_t program[IMAGE_SIZE];
  seen_diag seen;
  exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
  exp_sign_result result;
  uint8_t *content_start = program + 32 + 72 + 48;

  make_program(program, EXP_CPU_ARM64);
  exp_put_le32(content_start, COMMANDS_END + 15);
  expect_failure(&desc, &seen, "export.sign-no-room");
  CHECK(strstr(seen.message, "no room") != NULL);

  exp_put_le32(content_start, COMMANDS_END + 16);
  CHECK(exp_codesign_adhoc(&desc, &result));
  exp_sign_result_free(&desc, &result);

  // Something nobody described is there, so it may matter.
  program[COMMANDS_END + 3] = 1;
  expect_failure(&desc, &seen, "export.sign-no-room");
}

TEST(sign_refuses_damaged_programs) {
  static uint8_t program[IMAGE_SIZE];
  static const struct {
    int at, bytes;
    uint64_t value;
    const char *code;
  } damages[] = {
      {0, 4, 0x12345678, "export.sign-unsupported-program"},         // Not Mach-O at all.
      {0, 4, 0xfeedface, "export.sign-unsupported-program"},         // 32-bit.
      {4, 4, 0x0100000d, "export.sign-unsupported-program"},         // Unknown processor.
      {12, 4, 6, "export.sign-unsupported-program"},                 // A library.
      {16, 4, 3, "export.sign-damaged-program"},                     // One command too many.
      {16, 4, 1, "export.sign-damaged-program"},                     // One too few.
      {16, 4, 0xffffffff, "export.sign-damaged-program"},            //
      {20, 4, 0xffffffff, "export.sign-damaged-program"},            // Commands past the end.
      {36, 4, 0, "export.sign-damaged-program"},                     // A command without a size.
      {36, 4, 0xfffffff8, "export.sign-damaged-program"},            //
      {32 + 40, 8, 1, "export.sign-damaged-program"},                // __TEXT not at the start.
      {32 + 48, 8, UINT64_MAX, "export.sign-damaged-program"},       // Segment sizes that wrap around.
      {32 + 32, 8, UINT64_MAX, "export.sign-damaged-program"},       //
      {32 + 64, 4, 0x10000000, "export.sign-damaged-program"},       // More sections than fit.
      {32 + 8, 1, 'x', "export.sign-damaged-program"},               // No __TEXT.
      {LINKEDIT_COMMAND + 8, 1, 'x', "export.sign-damaged-program"}, // No __LINKEDIT.
      {LINKEDIT_COMMAND + 40, 8, UINT64_MAX, "export.sign-damaged-program"},
      {LINKEDIT_COMMAND + 48, 8, 0x100, "export.sign-unsupported-program"},  // Bytes after the end.
      {LINKEDIT_COMMAND + 24, 8, 0x1000, "export.sign-unsupported-program"}, // Something above it in memory.
      {LINKEDIT_COMMAND + 24, 8, UINT64_MAX - 0x4000, "export.sign-damaged-program"},
  };
  for (int i = 0; i < BAS_COUNT(damages); i++) {
    make_program(program, EXP_CPU_ARM64);
    for (int b = 0; b < damages[i].bytes; b++)
      program[damages[i].at + b] = (uint8_t)(damages[i].value >> (8 * b));
    seen_diag seen;
    exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
    expect_failure(&desc, &seen, damages[i].code);
  }
}

TEST(sign_refuses_a_damaged_old_signature) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  seen_diag seen;
  exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
  exp_sign_result result;
  CHECK(exp_codesign_adhoc(&desc, &result));
  static const uint32_t offsets[] = {0, 0x3000, 0xffffffff};
  exp_sign_desc again = make_desc(result.executable, result.executable_size, &seen);
  uint8_t *command = (uint8_t *)result.executable + COMMANDS_END;
  uint32_t offset = exp_le32(command + 8), size = exp_le32(command + 12);
  for (int i = 0; i < BAS_COUNT(offsets); i++) {
    // The end stays right, even by wrapping around.
    exp_put_le32(command + 8, offsets[i]);
    exp_put_le32(command + 12, offset + size - offsets[i]);
    expect_failure(&again, &seen, "export.sign-damaged-program");
  }
  exp_put_le32(command + 8, offset);
  exp_put_le32(command + 12, size + 1);
  expect_failure(&again, &seen, "export.sign-damaged-program");
  exp_sign_result_free(&desc, &result);
}

TEST(sign_refuses_a_program_cut_short_anywhere) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  for (size_t size = 0; size < IMAGE_SIZE; size += size < 600 ? 1 : 97) {
    // An exact-size heap copy lets the address sanitizer catch reads past the end.
    uint8_t *copy = SDL_malloc(size ? size : 1);
    if (!copy) return;
    memcpy(copy, program, size);
    seen_diag seen;
    exp_sign_desc desc = make_desc(copy, size, &seen);
    exp_sign_result result;
    CHECK(!exp_codesign_adhoc(&desc, &result));
    CHECK_INT(seen.count, 1);
    SDL_free(copy);
  }
}

// ---- The rest of the bundle

TEST(sign_reports_a_missing_identifier_or_info_plist) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  static const char *const bad[] = {NULL, "", "com.example.my game", "com/example"};
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    seen_diag seen;
    exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
    desc.identifier = bad[i];
    expect_failure(&desc, &seen, "export.sign-bad-identifier");
  }
  seen_diag seen;
  exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
  desc.info_plist = (spfx_bytes){0};
  expect_failure(&desc, &seen, "export.sign-no-info-plist");
}

TEST(sign_lists_files_in_order_with_their_hashes) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  exp_sign_file files[] = {
      {SPFX_STR("Resources/z&<b>.txt"), {"abc", 3}},
      {SPFX_STR("Resources/de.lproj/Localizable.strings"), {"abc", 3}},
      {SPFX_STR("Resources/a.txt"), {NULL, 0}},
      {SPFX_STR("Resources/Base.lproj/Main.strings"), {"abc", 3}},
      {SPFX_STR("Resources/de.lproj/locversion.plist"), {"abc", 3}},
      {SPFX_STR("Resources/.DS_Store"), {"abc", 3}},
      {SPFX_STR("_CodeSignature/CodeResources"), {"old", 3}},
      {SPFX_STR("Info.plist"), {INFO, sizeof(INFO) - 1}},
      {SPFX_STR("PkgInfo"), {"APPL????", 8}},
      {SPFX_STR("Data/level.bin"), {"abc", 3}},
  };
  seen_diag seen;
  exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
  desc.files = files;
  desc.file_count = BAS_COUNT(files);
  exp_sign_result result, reversed;
  CHECK(exp_codesign_adhoc(&desc, &result));
  CHECK(result_contains(
      &result,
      "\t<key>files2</key>\n\t<dict>\n"
      "\t\t<key>Data/level.bin</key>\n\t\t<dict>\n\t\t\t<key>hash2</key>\n\t\t\t<data>\n"
      "\t\t\tungWv48Bz+pBQUDeXa4iI7ADYaOWF3qctBD/YfIAFa0=\n\t\t\t</data>\n\t\t</dict>\n"
      "\t\t<key>Resources/Base.lproj/Main.strings</key>\n\t\t<dict>\n\t\t\t<key>hash2</key>\n\t\t\t<data>\n"
      "\t\t\tungWv48Bz+pBQUDeXa4iI7ADYaOWF3qctBD/YfIAFa0=\n\t\t\t</data>\n\t\t</dict>\n"
      "\t\t<key>Resources/a.txt</key>\n\t\t<dict>\n\t\t\t<key>hash2</key>\n\t\t\t<data>\n"
      "\t\t\t47DEQpj8HBSa+/TImW+5JCeuQeRkm5NMpJWZG3hSuFU=\n\t\t\t</data>\n\t\t</dict>\n"
      "\t\t<key>Resources/de.lproj/Localizable.strings</key>\n\t\t<dict>\n\t\t\t<key>hash2</"
      "key>\n\t\t\t<data>\n"
      "\t\t\tungWv48Bz+pBQUDeXa4iI7ADYaOWF3qctBD/YfIAFa0=\n\t\t\t</data>\n"
      "\t\t\t<key>optional</key>\n\t\t\t<true/>\n\t\t</dict>\n"
      "\t\t<key>Resources/z&amp;&lt;b&gt;.txt</key>\n"));
  CHECK(!result_contains(&result, "<key>Resources/de.lproj/locversion.plist</key>"));
  CHECK(!result_contains(&result, "<key>Resources/.DS_Store</key>"));
  CHECK(!result_contains(&result, "<key>Info.plist</key>"));
  CHECK(!result_contains(&result, "<key>_CodeSignature"));

  for (int i = 0; i < BAS_COUNT(files) / 2; i++) {
    exp_sign_file swap = files[i];
    files[i] = files[BAS_COUNT(files) - 1 - i];
    files[BAS_COUNT(files) - 1 - i] = swap;
  }
  CHECK(exp_codesign_adhoc(&desc, &reversed));
  CHECK(result.code_resources_size == reversed.code_resources_size &&
        !memcmp(result.code_resources, reversed.code_resources, result.code_resources_size));
  exp_sign_result_free(&desc, &reversed);
  exp_sign_result_free(&desc, &result);
}

TEST(sign_refuses_files_that_break_a_bundle) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  static const uint8_t universal[8] = {0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 2};
  const struct {
    exp_sign_file file;
    const char *code;
  } cases[] = {
      {{SPFX_STR("Frameworks/libextra.dylib"), {program, IMAGE_SIZE}}, "export.sign-nested-code"},
      {{SPFX_STR("Resources/helper"), {universal, 8}}, "export.sign-nested-code"},
      {{SPFX_STR("MacOS/readme.txt"), {"abc", 3}}, "export.sign-misplaced-file"},
      {{SPFX_STR("readme.txt"), {"abc", 3}}, "export.sign-misplaced-file"},
      {{SPFX_STR("_CodeSignature/other"), {"abc", 3}}, "export.sign-misplaced-file"},
      {{SPFX_STR(""), {"abc", 3}}, "export.sign-bad-path"},
      {{SPFX_STR("/Resources/a"), {"abc", 3}}, "export.sign-bad-path"},
      {{SPFX_STR("Resources//a"), {"abc", 3}}, "export.sign-bad-path"},
      {{SPFX_STR("Resources/"), {"abc", 3}}, "export.sign-bad-path"},
      {{SPFX_STR("Resources/../../a"), {"abc", 3}}, "export.sign-bad-path"},
      {{SPFX_STR("Resources\\a"), {"abc", 3}}, "export.sign-bad-path"},
      {{SPFX_STR("Resources/a\nb"), {"abc", 3}}, "export.sign-bad-path"},
      {{SPFX_STR("Resources/\xff"), {"abc", 3}}, "export.sign-bad-path"},
  };
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    seen_diag seen;
    exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
    desc.files = &cases[i].file;
    desc.file_count = 1;
    expect_failure(&desc, &seen, cases[i].code);
    if (i == 0) CHECK_STR(seen.path, "Frameworks/libextra.dylib");
  }
  exp_sign_file twice[] = {{SPFX_STR("Resources/a"), {"abc", 3}}, {SPFX_STR("Resources/a"), {"abc", 3}}};
  seen_diag seen;
  exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
  desc.files = twice;
  desc.file_count = 2;
  expect_failure(&desc, &seen, "export.sign-duplicate-file");
}

// ---- Entitlements

#define PLIST(body)                                                                                          \
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>" body "</dict></plist>\n"

TEST(sign_writes_entitlements_like_apple) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  // The binary forms were written by codesign on macOS 27.3.
  static const struct {
    const char *text, *der;
    int exec_flags;
  } cases[] = {
      {PLIST(""), "7005020101b000", 1},
      {PLIST("<key>get-task-allow</key><true/>"), "701a020101b01530130c0e6765742d7461736b2d616c6c6f770101ff",
       0x11},
      {PLIST("<key>get-task-allow</key><false/>"), "701a020101b01530130c0e6765742d7461736b2d616c6c6f77010100",
       1},
      {PLIST("<key>a</key><integer>-3</integer><key>b</key><integer>128</integer><key>B</key>"
             "<integer>-129</integer>"),
       "701f020101b01a30070c01420202ff7f30060c01610201fd30070c016202020080", 1},
      {PLIST("<key>a</key><integer>9223372036854775807</integer><key>b</key>"
             "<integer>-9223372036854775808</integer>"),
       "7023020101b01e300d0c016102087fffffffffffffff300d0c016202088000000000000000", 1},
      {PLIST("<key>a</key><array/><key>d</key><dict/><key>s</key><string></string>"),
       "701a020101b01530050c0161300030050c0164b00030050c01730c00", 1},
      {PLIST("<key>a</key><array><dict><key>b</key><true/></dict><array><string>q</string></array></array>"),
       "701b020101b01630140c0161300fb00830060c01620101ff30030c0171", 1},
      {PLIST("<!-- hi --><key>a</key><string>&amp;&lt;&gt;&quot;&apos;</string>"),
       "7011020101b00c300a0c01610c05263c3e2227", 1},
  };
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    seen_diag seen;
    exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
    desc.entitlements = cases[i].text;
    exp_sign_result result;
    CHECK(exp_codesign_adhoc(&desc, &result));
    if (!result.executable) continue;
    const uint8_t *signature = check_slice(result.executable, result.executable_size, 14, &result);
    const uint8_t *directory = find_blob(signature, 0), *xml = find_blob(signature, 5),
                  *der = find_blob(signature, 7);
    CHECK(xml && der);
    if (xml && der) {
      const uint8_t *hashes = directory + exp_be32(directory + 16);
      CHECK_INT(exp_be32(directory + 24), 7);
      CHECK(hash_is(hashes - 5 * 32, xml, exp_be32(xml + 4)));
      CHECK(hash_is(hashes - 7 * 32, der, exp_be32(der + 4)));
      CHECK_INT(exp_be32(directory + 84), cases[i].exec_flags);
      CHECK_INT(exp_be32(xml + 4), 8 + strlen(cases[i].text));
      CHECK(!memcmp(xml + 8, cases[i].text, strlen(cases[i].text)));
      char hex[256] = "";
      for (uint32_t k = 8; k < exp_be32(der + 4) && k < 100; k++)
        snprintf(hex + (size_t)(k - 8) * 2, 3, "%02x", der[k]);
      CHECK_STR(hex, cases[i].der);
    }
    exp_sign_result_free(&desc, &result);
  }
}

TEST(sign_uses_long_lengths_in_entitlements) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  char text[512];
  snprintf(text, sizeof(text), PLIST("<key>c</key><string>%0300d</string>"), 0);
  seen_diag seen;
  exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
  desc.entitlements = text;
  exp_sign_result result;
  CHECK(exp_codesign_adhoc(&desc, &result));
  if (!result.executable) return;
  const uint8_t *signature = check_slice(result.executable, result.executable_size, 14, &result);
  static const uint8_t start[] = {0x70, 0x82, 0x01, 0x3e, 2, 1,   1,    0xb0, 0x82, 0x01, 0x37, 0x30,
                                  0x82, 0x01, 0x33, 0x0c, 1, 'c', 0x0c, 0x82, 0x01, 0x2c, '0'};
  CHECK(!memcmp(find_blob(signature, 7) + 8, start, sizeof(start)));
  exp_sign_result_free(&desc, &result);
}

#define OPEN_4  "<array><array><array><array>"
#define CLOSE_4 "</array></array></array></array>"

TEST(sign_refuses_entitlements_apple_would_refuse) {
  static uint8_t program[IMAGE_SIZE];
  make_program(program, EXP_CPU_ARM64);
  static const char *const bad[] = {
      "",
      "hello",
      "<?xml",
      "<plist version=\"1.0\"><array/></plist>",
      "<plist version=\"1.0\"><dict><key>a</key><true/>",
      "<plist version=\"1.0\"><dict/></plist>more",
      PLIST("<key>a</key>"),
      PLIST("<key>a</key><true />"),
      PLIST("<key>a</key><real>1.5</real>"),
      PLIST("<key>a</key><data>AAEC</data>"),
      PLIST("<key>a</key><string>a&#65;b</string>"),
      PLIST("<key>a</key><integer></integer>"),
      PLIST("<key>a</key><integer>+5</integer>"),
      PLIST("<key>a</key><integer>9223372036854775808</integer>"),
      PLIST("<key></key><true/>"),
      PLIST("<key>a</key><true/><key>b</key><true/><key>a</key><false/>"),
      PLIST("<!-- <key>a</key><true/>"),
      PLIST("<key>a</key>" OPEN_4 OPEN_4 OPEN_4 "<array></array>" CLOSE_4 CLOSE_4 CLOSE_4), // Too deep.
      PLIST("<key>a</key><string>\xff</string>"),
  };
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    seen_diag seen;
    exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
    desc.entitlements = bad[i];
    expect_failure(&desc, &seen, "export.sign-bad-entitlements");
  }
  seen_diag seen;
  exp_sign_desc desc = make_desc(program, sizeof(program), &seen);
  desc.entitlements = PLIST("\n<key>a</key>\n<real>1.5</real>");
  expect_failure(&desc, &seen, "export.sign-bad-entitlements");
  CHECK_INT(seen.line, 4);
}

// ---- Apple's own tool and a real launch

#ifdef __APPLE__
#include <sys/stat.h>

static int run(const char *const *args, bool quiet) {
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)(uintptr_t)args);
  if (quiet) {
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
  }
  SDL_Process *process = SDL_CreateProcessWithProperties(props);
  SDL_DestroyProperties(props);
  int code = -1;
  if (process) SDL_WaitProcess(process, true, &code);
  SDL_DestroyProcess(process);
  return code;
}

static void save(const char *root, const char *path, const void *data, size_t size) {
  char full[1024];
  snprintf(full, sizeof(full), "%s/%s", root, path);
  char *slash = strrchr(full, '/');
  *slash = 0;
  CHECK(SDL_CreateDirectory(full));
  *slash = '/';
  SDL_RemovePath(full); // A signed program is replaced by a new file, never changed in place.
  CHECK(SDL_SaveFile(full, data, size));
}

// Signs a bundle around the program, lets Apple's tool judge it, starts it and then damages it.
static void check_bundle(const char *name, spfx_bytes program, const char *entitlements) {
  const char *output = SDL_getenv("SPFX_TEST_OUTPUT");
  CHECK(output && output[0]);
  if (!output || !output[0]) return;
  char app[512], contents[600], executable[700];
  snprintf(app, sizeof(app), "%s/%s.app", output, name);
  snprintf(contents, sizeof(contents), "%s/Contents", app);
  snprintf(executable, sizeof(executable), "%s/MacOS/Lantern", contents);

  static const char info[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>"
                             "<key>CFBundleIdentifier</key><string>com.example.lantern</string>"
                             "<key>CFBundleExecutable</key><string>Lantern</string>"
                             "<key>CFBundlePackageType</key><string>APPL</string></dict></plist>\n";
  exp_sign_file files[] = {
      {SPFX_STR("Resources/game.pack"), {"a small game", 12}},
      {SPFX_STR("Resources/odd & <\xc3\xa9>.txt"), {"abc", 3}},
      {SPFX_STR("Resources/empty"), {NULL, 0}},
      {SPFX_STR("Resources/de.lproj/InfoPlist.strings"), {"abc", 3}},
      {SPFX_STR("Resources/de.lproj/locversion.plist"), {"abc", 3}},
      {SPFX_STR("Resources/Base.lproj/a.strings"), {"abc", 3}},
      {SPFX_STR("Data/level.bin"), {"abc", 3}},
      {SPFX_STR("version.plist"), {"abc", 3}},
      {SPFX_STR("PkgInfo"), {"APPL????", 8}},
  };
  seen_diag seen;
  exp_sign_desc desc = make_desc(program.ptr, program.len, &seen);
  desc.info_plist = (spfx_bytes){info, sizeof(info) - 1};
  desc.files = files;
  desc.file_count = BAS_COUNT(files);
  desc.entitlements = entitlements;
  exp_sign_result result;
  CHECK(exp_codesign_adhoc(&desc, &result));
  if (!result.executable) {
    fprintf(stderr, "%s\n", seen.message);
    return;
  }
  save(contents, "Info.plist", info, sizeof(info) - 1);
  for (int i = 0; i < BAS_COUNT(files); i++)
    save(contents, files[i].path.ptr, files[i].data.len ? files[i].data.ptr : "", files[i].data.len);
  save(contents, "_CodeSignature/CodeResources", result.code_resources, result.code_resources_size);
  save(contents, "MacOS/Lantern", result.executable, result.executable_size);
  CHECK_INT(chmod(executable, 0755), 0);
  exp_sign_result_free(&desc, &result);

  const char *const verify[] = {"/usr/bin/codesign", "--verify", "--deep", "--strict",
                                "--verbose=4",       app,        NULL};
  CHECK_INT(run(verify, false), 0);
  const char *const start[] = {executable, "sign_reports_a_missing_identifier", NULL};
  CHECK_INT(run(start, true), 0);
  save(contents, "Resources/game.pack", "a small gamE", 12);
  CHECK_INT(run(verify, true), 1);
  save(contents, "Resources/game.pack", "a small game", 12);
  CHECK_INT(run(verify, true), 0);
}

static void *load_own_program(size_t *size) {
  char path[1024];
  snprintf(path, sizeof(path), "%stest_export", SDL_GetBasePath());
  void *program = SDL_LoadFile(path, size);
  CHECK(program != NULL);
  return program;
}

TEST(signed_bundle_passes_codesign_and_starts) {
  size_t size = 0;
  uint8_t *program = load_own_program(&size);
  if (!program) return;
  check_bundle("signed", (spfx_bytes){program, size}, NULL);
  check_bundle("entitled", (spfx_bytes){program, size},
               PLIST("<key>com.apple.security.cs.disable-library-validation</key><true/>"
                     "<key>com.apple.security.cs.allow-jit</key><true/>"));
  SDL_free(program);
}

TEST(signed_universal_bundle_passes_codesign_and_starts) {
  size_t size = 0;
  uint8_t *program = load_own_program(&size);
  if (!program) return;
  // The other processor gets a tiny program, which is signed and checked but never started.
  uint32_t own = exp_le32(program + 4), other = own == EXP_CPU_ARM64 ? EXP_CPU_X86_64 : EXP_CPU_ARM64;
  size_t start = 0x10000;
  uint8_t *universal = SDL_calloc(1, start + size);
  if (universal) {
    exp_put_be32(universal, 0xcafebabe);
    exp_put_be32(universal + 4, 2);
    exp_put_be32(universal + 8, other);
    exp_put_be32(universal + 16, 0x4000);
    exp_put_be32(universal + 20, IMAGE_SIZE);
    exp_put_be32(universal + 24, 14);
    make_program(universal + 0x4000, other);
    exp_put_be32(universal + 28, own);
    exp_put_be32(universal + 32, exp_le32(program + 8));
    exp_put_be32(universal + 36, (uint32_t)start);
    exp_put_be32(universal + 40, (uint32_t)size);
    exp_put_be32(universal + 44, 14);
    memcpy(universal + start, program, size);
    check_bundle("universal", (spfx_bytes){universal, start + size}, NULL);
  }
  SDL_free(universal);
  SDL_free(program);
}
#endif
