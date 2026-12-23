// The importer of .luau files against an import made up here: it may use only those calls.
#include "support.h"

#include "script/script.h"

#include <SDL3/SDL.h>

struct spfx_import {
  const char *source;
  bool release;
  int errors, warnings, needs, line;
  uint8_t *payload;
  size_t size;
};
struct spfx_project {
  const spfx_importer *importer, *sheets;
};

bool spfx_project_add_importer(spfx_project *project, const spfx_importer *importer) {
  const spfx_importer **place = importer->document_type ? &project->sheets : &project->importer;
  if (*place) return false;
  *place = importer;
  return true;
}
bool spfx_import_document(const spfx_import *io, const spfx_store **store, spfx_id *doc) {
  (void)io;
  (void)store;
  (void)doc;
  return false; // Everything cooked here is a file.
}
const char *spfx_import_path(const spfx_import *io) {
  (void)io;
  return "scripts/test.luau";
}
spfx_id spfx_import_asset(const spfx_import *io) {
  (void)io;
  return SCRIPT_ID;
}
bool spfx_import_release(const spfx_import *io) {
  return io->release;
}
const void *spfx_import_source(const spfx_import *io, size_t *size) {
  *size = strlen(io->source);
  return io->source;
}
spfx_id spfx_import_find(spfx_import *io, const char *path) {
  (void)io;
  return (spfx_id){strcmp(path, "art/hero.png") ? 0 : 77};
}
void spfx_import_needs(spfx_import *io, spfx_id asset) {
  CHECK_INT(asset.value, 77);
  io->needs++;
}
bool spfx_import_emit(spfx_import *io, const char *part, spfx_blob_type type, uint64_t layout,
                      const void *payload, size_t size) {
  CHECK(!part && !io->payload);
  CHECK_INT(type, SPFX_BLOB_SCRIPT);
  CHECK_INT(layout, SPFX_SCRIPT_LAYOUT);
  io->payload = SDL_malloc(size);
  memcpy(io->payload, payload, size);
  io->size = size;
  return true;
}
void spfx_import_report(spfx_import *io, const spfx_diag *diag) {
  if (diag->severity == SPFX_ERROR) io->errors++;
  if (diag->severity == SPFX_WARNING) io->warnings++;
  io->line = diag->line;
}

TEST(the_importer_cooks_scripts) {
  fixture *f = fixture_open();
  spfx_project project = {0};
  CHECK(spfx_script_add_importers(&project, f->env));
  CHECK(!spfx_script_add_importers(&project, f->env));
  CHECK_STR(project.importer->extensions, "luau");
  CHECK(!project.importer->document_type);
  CHECK_STR(project.sheets->document_type, "sheet");
  CHECK(!project.sheets->extensions);
  CHECK(project.sheets->user == f->env);

  char *source = load_file("script_tools/scripts/walker.luau", NULL);
  spfx_import io = {.source = source};
  CHECK(project.importer->cook(&io, project.importer->user));
  CHECK_INT(io.errors + io.warnings, 0);
  CHECK_INT(io.needs, 1);
  spfx_bytes same = fixture_compile(f, source); // The editor's own compile gives the same bytes.
  CHECK(io.size == same.len && !memcmp(io.payload, same.ptr, same.len));
  spfx_script_free(f->env, same);

  spfx_import release = {.source = source, .release = true};
  CHECK(project.importer->cook(&release, project.importer->user));
  CHECK(release.size < io.size);

  spfx_import broken = {.source = "local M = {}\nfunction M.tick(self)\n  x = = 1\nend\nreturn M\n"};
  CHECK(!project.importer->cook(&broken, project.importer->user));
  CHECK_INT(broken.errors, 1);
  CHECK_INT(broken.line, 3);
  CHECK(!broken.payload);

  spfx_import missing = {.source = FIELDS("a = spfx.image('gone.png')")};
  CHECK(project.importer->cook(&missing, project.importer->user));
  CHECK_INT(missing.warnings, 1);
  CHECK_INT(missing.needs, 0);
  SDL_free(io.payload);
  SDL_free(release.payload);
  SDL_free(missing.payload);
  SDL_free(source);
  fixture_close(f);
}
