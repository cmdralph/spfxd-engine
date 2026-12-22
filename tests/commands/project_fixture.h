// A copy of the sample project in the test output folder, and a record of what is reported and printed.
#ifndef TEST_PROJECT_FIXTURE_H
#define TEST_PROJECT_FIXTURE_H

#include "export/macho.h"
#include "test.h"
#include <SDL3/SDL.h>
#include <spfx/tools/project.h>
#include <stdlib.h>

typedef struct seen {
  char codes[2048]; // Every code reported, each followed by a space.
  char text[8192];  // Every message and hint.
  char printed[8192];
  int errors;
} seen;

static inline void seen_add(char *into, size_t size, const char *a, const char *end) {
  size_t used = strlen(into);
  if (used < size) snprintf(into + used, size - used, "%s%s", a, end);
}

static inline void seen_diag(void *user, const spfx_diag *diag) {
  seen *s = user;
  if (diag->severity == SPFX_ERROR) s->errors++;
  seen_add(s->codes, sizeof(s->codes), diag->code, " ");
  seen_add(s->text, sizeof(s->text), diag->message, "\n");
  if (diag->hint) seen_add(s->text, sizeof(s->text), diag->hint, "\n");
}

static inline void seen_line(void *user, const char *line) {
  seen *s = user;
  seen_add(s->printed, sizeof(s->printed), line, "\n");
}

static inline void seen_clear(seen *s) {
  s->codes[0] = s->text[0] = s->printed[0] = 0;
  s->errors = 0;
}

// Removes a folder and what is in it: the longest paths are the deepest.
static inline int longer_first(const void *a, const void *b) {
  size_t x = strlen(*(char *const *)a), y = strlen(*(char *const *)b);
  return x < y ? 1 : x > y ? -1 : 0;
}

static inline void remove_tree(const char *path) {
  int count = 0;
  char **files = SDL_GlobDirectory(path, NULL, 0, &count);
  if (files) qsort(files, (size_t)count, sizeof(*files), longer_first);
  for (int i = 0; i < count; i++) {
    char full[2048];
    snprintf(full, sizeof(full), "%s/%s", path, files[i]);
    SDL_RemovePath(full);
  }
  SDL_free(files);
  SDL_RemovePath(path);
}

// An empty folder of this name in the test output, as an absolute path.
static inline void fresh_folder(const char *name, char out[1024]) {
  const char *output = SDL_getenv("SPFX_TEST_OUTPUT");
  CHECK(output && output[0]);
  snprintf(out, 1024, "%s/%s", output && output[0] ? output : "build/test-output", name);
  remove_tree(out);
  CHECK(SDL_CreateDirectory(out));
}

// This version cooks no prefabs, so the copy goes without the sample's two coins, which are the last
// entities of its scene. Without this nothing that packs the sample could be tested.
static inline void without_prefab_instances(const char *root) {
  char path[1100];
  snprintf(path, sizeof(path), "%s/scenes/level1.scene.toml", root);
  char *text = SDL_LoadFile(path, NULL), *coins = text ? strstr(text, "\n[entity.7s3c4dwa7n36]") : NULL;
  CHECK(coins != NULL);
  if (coins) CHECK(SDL_SaveFile(path, text, (size_t)(coins - text)));
  SDL_free(text);
}

// The sample's sheet waits for triggers and sounds, which this version refuses. The copy gets a sheet of the
// same identity in words it has, so that packing and exporting still take a sheet along.
static inline void with_a_sheet_that_works(const char *root) {
  char path[1100];
  snprintf(path, sizeof(path), "%s/sheets/rules.sheet.toml", root);
  static const char SHEET[] = "spfx = \"sheet 1\"\nid = \"01hygcpwpq5e\"\n"
                              "\n[variable.1eycndy0yp57]\nname = \"score\"\nvalue = 0\n"
                              "\n[row.909b9y73my63]\n"
                              "\n[if.3ch26w14wmch]\nparent = \"909b9y73my63\"\nop = \"compare\"\n"
                              "left = \"self.score\"\nis = \">=\"\nright = \"7\"\n"
                              "\n[do.7yfgcw8t7swm]\nparent = \"909b9y73my63\"\nop = \"log\"\n"
                              "text = \"You found every coin!\"\n";
  CHECK(SDL_SaveFile(path, SHEET, sizeof(SHEET) - 1));
}

// Copies the sample project into a fresh folder. Call before changing the working folder.
static inline void fresh_project(const char *name, char root[1024]) {
  static const char sample[] = "tests/data/projects/coin-cave";
  char folder[1024];
  fresh_folder(name, folder);
  snprintf(root, 1024, "%s/coin-cave", folder);
  CHECK(SDL_CreateDirectory(root));
  int count = 0;
  char **files = SDL_GlobDirectory(sample, NULL, 0, &count);
  CHECK(files && count > 0);
  for (int i = 0; i < count; i++) {
    char from[2048], to[2048];
    snprintf(from, sizeof(from), "%s/%s", sample, files[i]);
    snprintf(to, sizeof(to), "%s/%s", root, files[i]);
    SDL_PathInfo info;
    CHECK(SDL_GetPathInfo(from, &info));
    if (info.type == SDL_PATHTYPE_DIRECTORY) CHECK(SDL_CreateDirectory(to));
  }
  for (int i = 0; i < count; i++) {
    char from[2048], to[2048];
    snprintf(from, sizeof(from), "%s/%s", sample, files[i]);
    snprintf(to, sizeof(to), "%s/%s", root, files[i]);
    SDL_PathInfo info;
    CHECK(SDL_GetPathInfo(from, &info));
    if (info.type == SDL_PATHTYPE_FILE) CHECK(SDL_CopyFile(from, to));
  }
  SDL_free(files);
  without_prefab_instances(root);
  with_a_sheet_that_works(root);
}

static inline spfx_project *open_project(const char *root, seen *s) {
  char user[1100];
  snprintf(user, sizeof(user), "%s/../user", root);
  return spfx_project_open(&(spfx_project_desc){.root = root, .diag = {seen_diag, s}, .user_dir = user});
}

// The whole of a file, to free with SDL_free; "" if it isn't there.
static inline char *read_text(const char *path) {
  char *text = SDL_LoadFile(path, NULL);
  return text ? text : SDL_strdup("");
}

static inline void write_text(const char *path, const char *text) {
  CHECK(SDL_SaveFile(path, text, strlen(text)));
}

// The smallest program the signer accepts: an arm64 Mach-O that is never run.
enum { FAKE_PROGRAM_SIZE = 0x4200 };

static inline void fake_segment(uint8_t *p, const char *name, uint64_t address, uint64_t memory,
                                uint64_t offset, uint64_t size, uint32_t sections) {
  exp_put_le32(p, 0x19);
  exp_put_le32(p + 4, 72 + 80 * sections);
  memcpy(p + 8, name, strlen(name));
  exp_put_le64(p + 24, address);
  exp_put_le64(p + 32, memory);
  exp_put_le64(p + 40, offset);
  exp_put_le64(p + 48, size);
  exp_put_le32(p + 64, sections);
}

static inline void write_fake_program(const char *path) {
  static uint8_t image[FAKE_PROGRAM_SIZE];
  memset(image, 0, sizeof(image));
  exp_put_le32(image, 0xfeedfacf);
  exp_put_le32(image + 4, 0x0100000c);
  exp_put_le32(image + 12, 2);
  exp_put_le32(image + 16, 2);
  exp_put_le32(image + 20, 72 + 80 + 72);
  fake_segment(image + 32, "__TEXT", 0x100000000, 0x4000, 0, 0x4000, 1);
  uint8_t *section = image + 32 + 72;
  memcpy(section, "__text", 6);
  memcpy(section + 16, "__TEXT", 6);
  exp_put_le64(section + 40, 0x3c00);
  exp_put_le32(section + 48, 0x400);
  fake_segment(image + 32 + 72 + 80, "__LINKEDIT", 0x100004000, 0x4000, 0x4000, FAKE_PROGRAM_SIZE - 0x4000,
               0);
  CHECK(SDL_SaveFile(path, image, sizeof(image)));
}

#endif
