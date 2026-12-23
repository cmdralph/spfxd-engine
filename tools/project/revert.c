// Throwing unsaved edits away: a document becomes what its file says now.
#include "document/model.h"
#include "document/store.h"
#include "project/project.h"

bool spfx_project_can_revert(const spfx_project *project, spfx_id doc) {
  const prj_file *file = prj_file_of(project, doc);
  return file && !prj_file_missing(file) && spfx_store_dirty(project->store, doc);
}

// What the file on disk says now, not what the store holds.
static bool disk_text(spfx_project *project, const prj_file *file, tls_os_data *out) {
  char path[TLS_PATH_BUFFER];
  tls_os_status status = project->os.read_file(project->os.user, project->root, prj_text_path(file, path),
                                               PRJ_MAX_TEXT, project->allocator, out);
  if (status == TLS_OS_OK) return true;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "project.unreadable",
                         .hint = "Your changes stay as they are.",
                         .path = file->path,
                         .asset = file->id},
             "This file can't be read, so there is nothing to go back to: %s.", tls_os_explain(status));
  return false;
}

bool spfx_project_revert(spfx_project *project, spfx_id doc, const char *label) {
  spfx_store *store = project->store;
  if (spfx_doc_step_open(store) || !spfx_project_can_revert(project, doc)) return false;
  prj_file *file = prj_file_of(project, doc);
  tls_os_data text;
  if (!disk_text(project, file, &text)) return false;
  // What another program wrote since the last look is taken in first, as it would be by itself.
  prj_take taken = prj_take_in(project, file, text.bytes, text.size);
  bool good = taken != PRJ_TAKE_DAMAGED && taken != PRJ_TAKE_LATER &&
              (!prj_is_copy(file) || prj_own_text(project, file, &text));
  spfx_doc_edits edits = {0};
  good = good && spfx_doc_diff(store, doc, text.bytes, text.size, &edits);
  if (good && edits.count) good = !spfx_doc_apply(store, edits.items, edits.count, label, NULL, 0);
  spfx_doc_edits_free(&edits);
  if (good) file->conflicted = false; // Nothing of what is on disk is overwritten.
  tls_os_data_free(project->allocator, &text);
  return good;
}
