// Shared by the inspector's own files.
#ifndef INS_INTERNAL_H
#define INS_INTERNAL_H

#include "inspect/value.h"

#include <spfx/tools/inspect.h>
#include <spfx/tools/script.h>

// One value tried while the game runs. It holds copies of everything it shows, so it stays readable when the
// world is gone and stays right when its type is redefined.
typedef struct ins_change {
  bas_arena memory;   // The copies the property points into.
  spfx_id stable;     // Zero: made while playing.
  bool placed;        // It was in a scene when the value was first tried.
  spfx_entity entity; // The one the value was last written to.
  const char *entity_name;
  const char *type_name; // The registry's name, which finds the type again in any world.
  spfx_property property;
  spfx_field_info info;
  char *before, *now;     // Document text, on the heap because `now` changes with every step of a drag.
  unsigned char *written; // The bytes last written, to see whether the game put others there.
  bool replaced;          // The running game has put another value there.
  bool gone;              // The type or the field no longer takes it.
  // A step that is still open has edited its place in the documents, which held `was` (NULL: nothing).
  bool edited;
  spfx_at at;
  char key[256];
  char *was;
} ins_change;

typedef struct ins_documents {
  bas_map by_entity;         // An entity's lasting ID -> index + 1 into places.
  BAS_ARRAY(spfx_at) places; // The scene object each is made from.
  size_t asset_count;        // What the index was built from.
  uint32_t listener;
  bool stale;
} ins_documents;

struct spfx_inspector {
  // The panel over a running game, if one was asked for; reached through a pointer so that only panel.c needs
  // the app.
  void *screen;
  void (*screen_close)(struct spfx_inspector *inspector);

  spfx_allocator allocator;
  spfx_diag_sink diag;
  spfx_project *project;
  const spfx_script_env *scripts;
  const spfx_meta *const *metas;
  size_t meta_count;
  bas_arena listing; // Strings and field copies of the last spfx_inspect.
  BAS_ARRAY(ins_change *) changes;
  ins_documents documents;
  uint32_t listening; // For edits of what waits to be decided on. Zero: nothing does.
};

// ---- documents.c: where an entity's values are kept ----

void ins_documents_start(spfx_inspector *inspector);
void ins_documents_stop(spfx_inspector *inspector);
// The scene object an entity was made from. False if no scene has it.
bool ins_document_object(spfx_inspector *inspector, spfx_id stable, spfx_at *out);
// The name in "script.<slot>." under which that object carries a script. False if it doesn't.
bool ins_document_slot(spfx_inspector *inspector, spfx_at object, spfx_id script, char *out, size_t size);

// ---- inspect.c: properties ----

// The field with this name, now or earlier; NULL if the type has none.
const spfx_field_info *ins_field_named(const spfx_type_info *type, const char *name);
// The field a property means, as this world has it now; NULL if it is gone or no longer holds the same
// thing. Never goes by the offset the property was listed with.
const spfx_field_info *ins_field_now(const spfx_world *world, const spfx_property *property);
// The script a component type belongs to; zero if it isn't a script's.
spfx_id ins_script_of(const char *type_name);
// Copies a property and everything it points to into an arena.
void ins_property_copy(bas_arena *arena, const spfx_property *from, spfx_property *to, spfx_field_info *info);

// ---- tune.c ----

// The index of the change made to this property of this entity, or -1.
int ins_change_find(const spfx_inspector *inspector, const spfx_world *world, spfx_entity entity,
                    const spfx_property *property);
void ins_change_remove(spfx_inspector *inspector, size_t index);
// Listens to the documents while there are changes; `on` false stops it, for writing them.
void ins_tune_listen(spfx_inspector *inspector, bool on);

// ---- keep.c ----

// spfx_tune_keep, and with `save` writes the files too: if that fails, nothing is kept.
bool ins_keep(spfx_inspector *inspector, size_t index, bool save);

// Why a change can't be written into the project, as a sentence; NULL if it can.
const char *ins_cannot_keep(spfx_inspector *inspector, const ins_change *change);

#endif
