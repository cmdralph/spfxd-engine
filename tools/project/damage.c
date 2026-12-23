// Files whose text can't be read. What is wrong is said once for each content, by whoever sees it first: the
// scan, a cook, the editor or check. Everyone after that only asks whether the file is damaged.
#include "document/model.h"
#include "project/project.h"

static bool is_zero(const tls_sha256 *hash) {
  return !memcmp(hash, &(tls_sha256){0}, sizeof(*hash));
}

bool prj_damaged(const prj_file *file) {
  return !is_zero(&file->faulty);
}

bool prj_usable(const spfx_project *project, const prj_file *file) {
  if (!prj_damaged(file)) return true;
  spfx_doc_state state = spfx_store_state(project->store, file->id);
  return state == SPFX_DOC_OK || state == SPFX_DOC_MISSING;
}

bool prj_stranger(const prj_file *file) {
  return file->home == PRJ_HOME_DOCUMENT && !file->suspect && !strcmp(file->type, "file");
}

void prj_report_stranger(spfx_project *project, prj_file *file) {
  if (file->stranger_said) return;
  file->stranger_said = true;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "document.not-a-project-file",
                         .hint = "A project file starts with a line like: spfx = \"scene 1\"",
                         .path = file->path,
                         .asset = file->id,
                         .line = 1},
             "This file is used in the project, but it doesn't say that it is a project file.");
}

void prj_reading_begin(spfx_project *project, const prj_file *file, const tls_sha256 *hash,
                       bool only_errors) {
  project->reading = (prj_reading){
      .on = true, .known = !memcmp(&file->faulty, hash, sizeof(*hash)), .only_errors = only_errors};
}

bool prj_reading_passes(prj_reading *reading, spfx_severity severity) {
  if (!reading->on) return true;
  if (severity != SPFX_ERROR) return !reading->known && !reading->only_errors;
  // The first mistake is the one to mend; the rest are often its echo.
  bool first = !reading->failed;
  reading->failed = true;
  return first && !reading->known;
}

bool prj_reading_end(spfx_project *project, prj_file *file, const tls_sha256 *hash) {
  prj_reading reading = project->reading;
  project->reading = (prj_reading){0};
  file->faulty = reading.failed ? *hash : (tls_sha256){0};
  if (reading.failed && !reading.known) prj_event(project, SPFX_PROJECT_DAMAGED, file->id);
  return reading.failed;
}

bool prj_examine(spfx_project *project, prj_file *file, const void *text, size_t size) {
  if (prj_stranger(file)) return false;
  tls_sha256 hash = tls_sha256_of(text, size);
  if (!memcmp(&file->faulty, &hash, sizeof(hash))) return true;
  char path[TLS_PATH_BUFFER];
  doc_context context = {.allocator = project->allocator, .schema = project->schema, .diag = project->diag};
  prj_reading_begin(project, file, &hash, true);
  doc_tree_free(doc_parse(&context, prj_text_path(file, path), file->id, text, size));
  return prj_reading_end(project, file, &hash);
}
