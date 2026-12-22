// The engine's importers, and what scene cooking shares with the live link. Importers of files are pure
// functions of the bytes they are given, so they run on workers; importers of documents read the store on
// the thread that owns it.
#ifndef IMP_IMPORT_H
#define IMP_IMPORT_H

#include "base/base.h"

#include <spfx/asset_format.h>
#include <spfx/reflect.h>
#include <spfx/tools/project.h>
#include <tomlc17.h>

typedef spfx_type (*imp_declare_script_fn)(void *user, spfx_id script, spfx_registry *registry);

// ---- Registration ----

// Adds the importers of images, models, materials, project settings and scenes. False if one is taken.
bool imp_add_engine_importers(spfx_project *project);
extern const spfx_importer imp_image_importer, imp_model_importer, imp_material_importer,
    imp_settings_importer;

// ---- Shared ----

// The ID of a named part of an imported file, such as "mesh/Body".
static inline spfx_id imp_part_id(spfx_id asset, const char *part) {
  return spfx_id_derive_name(asset, part);
}

static inline void imp_report_to_import(void *user, const spfx_diag *diag) {
  spfx_import_report((spfx_import *)user, diag);
}

// Sends diagnostics into a running import, where an error fails the cook.
static inline spfx_diag_sink imp_import_sink(spfx_import *io) {
  return (spfx_diag_sink){imp_report_to_import, io};
}

// ---- Values (settings.c) ----

// Reads exactly one TOML value, as documents and sidecars hold them. On true the caller frees result with
// toml_free; on false there is nothing to free.
bool imp_value_parse(const char *text, toml_result_t *result, toml_datum_t *value);
// A finite number, whole or not.
bool imp_value_number(toml_datum_t value, double *out);
// "#rrggbb", "#rrggbbaa" or an array of three or four numbers.
bool imp_value_color(toml_datum_t value, spfx_color *out);

// ---- Images (image_cook.c) ----

// Gives fully transparent pixels the colour of the nearest one that shows.
void imp_bleed(uint8_t *rgba, uint32_t width, uint32_t height, spfx_allocator a);
// A PNG or JPEG as a texture payload with these SPFX_TEXTURE_* flags. False, with a diagnostic, if the
// picture cannot be read. Free with bas_free and the same allocator.
bool imp_texture_cook(spfx_bytes file, const char *path, uint32_t flags, spfx_allocator a,
                      spfx_diag_sink diag, spfx_bytes *out);

// ---- Models (model.c) ----

// What one baked mesh may hold, and what a file may list.
#define IMP_MODEL_MAX_VERTICES  (4u << 20)
#define IMP_MODEL_MAX_INDICES   (12u << 20)
#define IMP_MODEL_MAX_NODES     65536u
#define IMP_MODEL_MAX_MESHES    4096u
#define IMP_MODEL_MAX_MATERIALS 1024u
#define IMP_MODEL_MAX_IMAGES    1024u
#define IMP_MODEL_MAX_FILE      ((size_t)1 << 30)

// What a model cook reads and produces.
typedef struct imp_model_io {
  void *user;
  // Another project file, or NULL. The bytes stay valid until the cook ends.
  const void *(*read)(void *user, const char *path, size_t *size);
  spfx_id (*find)(void *user, const char *path); // The asset at a project path, or zero.
  void (*needs)(void *user, spfx_id asset);      // Belongs to the payload emitted next.
  // part is NULL for the whole model.
  bool (*emit)(void *user, const char *part, spfx_blob_type type, uint64_t layout, spfx_bytes payload);
  spfx_diag_sink diag;
} imp_model_io;

// Turns a .gltf or .glb file at a project path into mesh, material and texture payloads. scale multiplies
// every position. False, with a diagnostic, if the file is damaged, too large or uses something unsupported.
bool imp_model_cook(spfx_bytes file, const char *path, spfx_id asset, float scale, const imp_model_io *io);

// ---- Materials (material.c) ----

// A material document as its payload. Values that are wrong are reported and get their default.
void imp_material_read(const spfx_store *store, spfx_id doc, const char *path, spfx_diag_sink diag,
                       spfx_material_payload *out);

// ---- Scenes (scene.c) ----

// Declares the component type of a script in a registry; zero if it cannot. Whoever opens a project that has
// scripts sets this, usually to call spfx_script_declare_type.
void imp_set_script_declarer(spfx_project *project, imp_declare_script_fn declare, void *user);
// What was set; NULL if nothing was.
imp_declare_script_fn imp_script_declarer(spfx_project *project, void **user);
// The importer of scene documents for one project. It lives until the project closes.
const spfx_importer *imp_scene_importer(spfx_project *project);

// The entities of one scene document in a world.
typedef struct imp_scene {
  const spfx_store *store;
  spfx_id doc;
  spfx_world *world;
  const char *path;             // For diagnostics.
  const spfx_doc_schema *rules; // For the ranges of values; may be NULL.
  spfx_diag_sink diag;
  imp_declare_script_fn declare; // NULL: scripts are left out.
  void *declare_user;
  // Told each asset a value names, with the reference as written. May be NULL.
  void (*uses)(void *user, const char *reference, spfx_id asset);
  void *uses_user;
  // Whether a script that can't be read is reported by its own cook, with the line. NULL: it isn't.
  bool (*reports_itself)(void *user, spfx_id script); // With uses_user.
  bas_map entities;                                   // Object ID -> entity.
} imp_scene;

// Readies an imp_scene whose other members are set, and releases it. The world is left alone.
void imp_scene_init(imp_scene *s);
void imp_scene_free(imp_scene *s);
// Spawns every entity of the document with its components.
void imp_scene_fill(imp_scene *s);
// The entity made from an object, or zero.
spfx_entity imp_scene_entity(const imp_scene *s, spfx_id object);
// Spawns the entity of an object, without components, below its parent's. False if it cannot be one.
bool imp_scene_spawn(imp_scene *s, spfx_id object);
void imp_scene_despawn(imp_scene *s, spfx_id object);
// Gives the entity every component and tag its object has.
void imp_scene_apply(imp_scene *s, spfx_id object);
// Makes what one field key says true. `present` says whether the key's component is there at all.
void imp_scene_apply_key(imp_scene *s, spfx_id object, const char *key, bool present);
// Puts the entity where its object is in the tree, or every entity in the document's order.
void imp_scene_place(imp_scene *s, spfx_id object);
void imp_scene_order(imp_scene *s);
// Writes again the values that point at other entities, after entities came or went.
void imp_scene_apply_references(imp_scene *s);
// Writes every script component again, after a script's declarations changed.
void imp_scene_apply_all_scripts(imp_scene *s);
// The first object that uses a prefab, with the key that does. False if none.
bool imp_scene_prefab(const imp_scene *s, spfx_id *object, char *key, size_t size);

// ---- The engine's schema (project/schema_table.c) ----

// The types, defaults and ranges of the fields of every engine document. NULL on failure. For a scene's
// entities, a bare component name such as "light" or "script.<slot>" has a rule too (of any type), so false
// for one means there is no such component.
const spfx_doc_schema *prj_engine_schema_create(spfx_allocator a);
void prj_engine_schema_destroy(const spfx_doc_schema *schema); // NULL is ignored.

// ---- Project settings (settings.c) ----

// "key:space", "mouse:left", "pad:south", "pad:left_x-": the full list of names is one table there.
bool imp_binding_parse(const char *name, spfx_settings_binding *out);
// The known binding name closest to a mistyped one, or NULL if none is close.
const char *imp_binding_suggest(const char *name);
// The project document as its payload. False, with a diagnostic, if it is over a limit. Free with bas_free.
bool imp_settings_cook(const spfx_store *store, spfx_id doc, const char *path, spfx_allocator a,
                       spfx_diag_sink diag, spfx_bytes *out);

#endif
