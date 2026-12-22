// Cooks .luau files. This runs on a worker thread, so it uses nothing but the import's own calls: the
// environment belongs to the thread that made it.
#include "script/shim.h"

#include "script/script.h"

static spfx_id find_asset(void *user, const char *path) {
  return spfx_import_find(user, path);
}

static void report(void *user, const spfx_diag *diag) {
  spfx_import_report(user, diag);
}

static bool cook_script(spfx_import *io, void *user) {
  (void)user;
  sct_build build = {.source = {.id = spfx_import_asset(io), .path = spfx_import_path(io)},
                     // Component names aren't checked: the registry can't be read from here. The runtime
                     // refuses an unknown one, and spfx_script_check marks its line.
                     .names = {.find = find_asset, .user = io},
                     .allocator = bas_allocator_or_default((spfx_allocator){0}),
                     .diag = {report, io},
                     .strip = spfx_import_release(io)};
  build.source.text.ptr = spfx_import_source(io, &build.source.text.len);
  spfx_bytes payload = sct_build_payload(&build);
  scr_blob blob;
  bool ok = payload.len && scr_blob_open(payload, build.diag, &blob);
  for (uint32_t i = 0; ok && i < blob.field_count; i++) {
    spfx_id asset = scr_blob_field(&blob, i).asset;
    if (asset.value) spfx_import_needs(io, asset);
  }
  ok = ok && spfx_import_emit(io, NULL, SPFX_BLOB_SCRIPT, SPFX_SCRIPT_LAYOUT, payload.ptr, payload.len);
  bas_free(build.allocator, (void *)payload.ptr, payload.len);
  return ok;
}

static const spfx_importer script_importer = {
    .name = "script", .version = 1, .extensions = "luau", .cook = cook_script};

bool spfx_script_add_importers(spfx_project *project, spfx_script_env *env) {
  (void)env; // For sheets, which are documents and cooked on the environment's own thread.
  return spfx_project_add_importer(project, &script_importer);
}
