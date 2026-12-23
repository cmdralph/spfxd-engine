// Opens a project with all that belongs to it: the engine's schema and importers, and the environment that
// knows every script and event sheet. project.c knows none of these.
#include "import/import.h"
#include "project/project.h"
#include "script/shim.h"

#include <spfx/meta.h>
#include <spfx/tools/script.h>
#include <spfx/world.h>
#include <string.h>

typedef struct known_script {
  spfx_id id;
  char *path;
  prj_stamp stamp; // Of the file when the environment got its text.
  bool sheet, seen;
} known_script;

typedef struct scripts {
  spfx_allocator allocator;
  spfx_registry *registry; // Holds the engine's types only.
  spfx_script_env *env;
  spfx_store *store;
  uint32_t listener;
  bas_map edited; // Documents edited since the environment was last brought up to date.
  BAS_ARRAY(known_script) known;
} scripts;

static const char ATTACHED = 0;

static void set_path(scripts *self, known_script *known, const char *path) {
  if (known->path) bas_free(self->allocator, known->path, strlen(known->path) + 1);
  known->path = NULL;
  if (!path) return;
  size_t size = strlen(path) + 1;
  known->path = memcpy(BAS_NEW_ARRAY(self->allocator, char, size), path, size);
}

static void on_edit(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  (void)origin;
  if (edit) bas_map_set(&((scripts *)user)->edited, edit->at.doc.value, 1);
}

static spfx_id find_asset(void *user, const char *path) {
  const prj_file *file = prj_file_at(user, path);
  return file && !prj_file_missing(file) ? file->id : (spfx_id){0};
}

static spfx_type declare_script(void *user, spfx_id script, spfx_registry *registry) {
  return spfx_script_declare_type(((scripts *)user)->env, script, registry);
}

static known_script *known_of(scripts *self, const prj_file *file, bool sheet) {
  for (int i = 0; i < self->known.count; i++)
    if (self->known.items[i].id.value == file->id.value) return &self->known.items[i];
  BAS_PUSH(self->allocator, &self->known, (known_script){.id = file->id, .sheet = sheet});
  return &self->known.items[self->known.count - 1];
}

// Notes the file's name and state, and says whether the environment has to look at it again.
static bool note(scripts *self, known_script *known, const prj_file *file) {
  bool same = known->path && !strcmp(known->path, file->path) &&
              !memcmp(&known->stamp, &file->main, sizeof(known->stamp)) &&
              !bas_map_get(&self->edited, file->id.value, NULL);
  known->seen = true;
  if (same) return false;
  set_path(self, known, file->path);
  known->stamp = file->main;
  return true;
}

static void give_text(spfx_project *project, scripts *self, const prj_file *file) {
  tls_os_data text = {0};
  bool read = prj_read_text(project, file, &text) == TLS_OS_OK;
  spfx_script_env_set_file(self->env, file->id, file->path, read ? (const char *)text.bytes : NULL,
                           read ? text.size : 0);
  tls_os_data_free(project->allocator, &text);
}

static void give_sheet(spfx_project *project, scripts *self, const prj_file *file) {
  // Quiet about a sheet with mistakes: cooking it names them.
  if (prj_load(project, file->id))
    sct_sheet_give(self->env, self->store, file->id);
  else
    spfx_script_env_set_file(self->env, file->id, file->path, NULL, 0);
}

// Brings the environment up to date with the scripts or with the sheets that changed, or with all of them.
// Says whether there were any.
static bool take_kind(spfx_project *project, scripts *self, bool sheets, bool all) {
  bool any = false;
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (file->problem || prj_file_missing(file) || strcmp(file->type, sheets ? "sheet" : "script")) continue;
    if (!note(self, known_of(self, file, sheets), file) && !all) continue;
    if (sheets)
      give_sheet(project, self, file);
    else
      give_text(project, self, file);
    prj_link_redeclare(project, file->id);
    any = true;
  }
  for (int i = self->known.count; i-- > 0;) {
    known_script *known = &self->known.items[i];
    if (known->seen || known->sheet != sheets) continue;
    spfx_script_env_set_file(self->env, known->id, known->path, NULL, 0);
    prj_link_redeclare(project, known->id);
    set_path(self, known, NULL);
    *known = self->known.items[--self->known.count];
    any = true;
  }
  return any;
}

// Sheets come after the scripts and again whenever a script changed, because they use what scripts declare.
static void take_changes(spfx_project *project, void *data) {
  scripts *self = data;
  for (int i = 0; i < self->known.count; i++) self->known.items[i].seen = false;
  bool scripts_changed = take_kind(project, self, false, false);
  take_kind(project, self, true, scripts_changed);
  bas_map_clear(&self->edited);
}

static void close_scripts(spfx_project *project, void *data) {
  (void)project;
  scripts *self = data;
  spfx_store_unlisten(self->store, self->listener);
  spfx_script_env_destroy(self->env);
  spfx_registry_destroy(self->registry);
  for (int i = 0; i < self->known.count; i++) set_path(self, &self->known.items[i], NULL);
  BAS_ARRAY_FREE(self->allocator, &self->known);
  bas_map_free(&self->edited);
  BAS_DELETE(self->allocator, self);
}

static bool add_scripts(spfx_project *project) {
  scripts *self = BAS_NEW(project->allocator, scripts);
  self->allocator = project->allocator;
  self->store = project->store;
  bas_map_init(&self->edited, self->allocator);
  self->registry = spfx_registry_create(self->allocator, prj_diag(project));
  self->env = spfx_script_env_create(&(spfx_script_env_desc){.allocator = self->allocator,
                                                             .diag = prj_diag(project),
                                                             .registry = self->registry,
                                                             .metas = spfx_engine_meta,
                                                             .meta_count = spfx_engine_meta_count,
                                                             .find = find_asset,
                                                             .user = project});
  self->listener = spfx_store_listen(self->store, on_edit, self);
  prj_attach(project, &(prj_attachment){
                          .key = &ATTACHED, .data = self, .changed = take_changes, .closing = close_scripts});
  if (!self->registry || !self->env || !self->listener) return false;
  imp_set_script_declarer(project, declare_script, self);
  if (!spfx_script_add_importers(project, self->env)) return false;
  take_changes(project, self);
  return true;
}

spfx_project *spfx_project_open(const spfx_project_desc *desc) {
  spfx_project_desc with_schema = *desc;
  const spfx_doc_schema *own = desc->schema ? NULL : prj_engine_schema_create(desc->allocator);
  if (own) with_schema.schema = own;
  spfx_project *project = with_schema.schema ? prj_open(&with_schema) : NULL;
  if (!project) {
    prj_engine_schema_destroy(own);
    return NULL;
  }
  if (own) prj_own_schema(project, own, prj_engine_schema_destroy);
  if (imp_add_engine_importers(project) && add_scripts(project)) return project;
  spfx_project_close(project);
  return NULL;
}

spfx_script_env *spfx_project_script_env(spfx_project *project) {
  const scripts *self = prj_attached(project, &ATTACHED);
  return self ? self->env : NULL;
}
