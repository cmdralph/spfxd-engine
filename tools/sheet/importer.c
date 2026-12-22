// Cooks sheets. Documents are cooked on the thread that owns the project and the environment.
#include "sheet/sheet.h"

#include "script/script.h"

static void report(void *user, const spfx_diag *diag) {
  spfx_import_report(user, diag);
}

static bool cook_sheet(spfx_import *io, void *user) {
  sht_job job = {.env = user,
                 .path = spfx_import_path(io),
                 .diag = {report, io},
                 .strip = spfx_import_release(io),
                 // Sheets and scripts are cooked in any order, so a name that isn't known may still come.
                 .others_unsure = true};
  spfx_bytes luau, payload;
  if (!spfx_import_document(io, &job.store, &job.sheet) || !sht_compile(&job, &luau, &payload)) return false;
  scr_blob blob;
  bool ok = scr_blob_open(payload, job.diag, &blob);
  for (uint32_t i = 0; ok && i < blob.field_count; i++) {
    spfx_id asset = scr_blob_field(&blob, i).asset;
    if (asset.value) spfx_import_needs(io, asset);
  }
  ok = ok && spfx_import_emit(io, NULL, SPFX_BLOB_SCRIPT, SPFX_SCRIPT_LAYOUT, payload.ptr, payload.len);
  spfx_script_free(job.env, luau);
  spfx_script_free(job.env, payload);
  return ok;
}

bool sht_add_importer(spfx_project *project, spfx_script_env *env) {
  env->sheet_importer = (spfx_importer){
      .name = "sheet", .version = 1, .document_type = "sheet", .cook = cook_sheet, .user = env};
  return spfx_project_add_importer(project, &env->sheet_importer);
}
