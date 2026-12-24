// What can be changed on an entity, in words a person understands, and tuning it while the game runs.
//
// Fields of engine components, a project's own components and scripts all look the same here. The editor's
// properties and the tuning panel of a C program are both built on this. One thread, as for projects.
#ifndef SPFX_TOOLS_INSPECT_H
#define SPFX_TOOLS_INSPECT_H

#include <spfx/app.h>
#include <spfx/meta.h>
#include <spfx/reflect.h>
#include <spfx/tools/project.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_inspector spfx_inspector;
typedef struct spfx_script_env spfx_script_env; // spfx/tools/script.h

typedef struct spfx_inspector_desc {
  spfx_project *project;          // Where tuned values are kept. NULL: they can only be discarded.
  const spfx_script_env *scripts; // Units and ranges of script fields. NULL: only their names are known.
  const spfx_meta *const *metas;  // Descriptions of the project's own schemas; the engine's are built in.
  size_t meta_count;
  spfx_allocator allocator; // Zero: the C heap.
  spfx_diag_sink diag;      // No function: stderr.
} spfx_inspector_desc;

// NULL if memory runs out. Everything named in desc must outlive the inspector.
SPFX_API spfx_inspector *spfx_inspector_create(const spfx_inspector_desc *desc);
// Changes that were neither kept nor discarded are lost. NULL is ignored.
SPFX_API void spfx_inspector_destroy(spfx_inspector *inspector);

// ---- Properties ----

typedef struct spfx_property {
  spfx_type type;              // The component.
  const spfx_field_info *info; // Kind, size and values; its offset leads into the component.
  const char *component;       // "Sprite", or a script's name: "Player".
  const char *label;           // "Jump height". Never NULL.
  const char *key;             // The field key in documents: "script.player.jump_height".
  const char *doc, *unit;      // NULL: none.
  const char *says;            // A sentence with the value in it: "Jumps {} high". NULL: none.
  const char *const *choices;  // ENUM: a label for each of info->values.
  double min, max, step;       // All zero: unlimited.
} spfx_property;

// Lists what can be changed on an entity: its transform first, then each component's fields in their own
// order. Fields marked hidden or transient are left out. Writes up to max and returns how many there are.
// Valid until the next call, or until a component type changes.
SPFX_API size_t spfx_inspect(spfx_inspector *inspector, const spfx_world *world, spfx_entity entity,
                             spfx_property *out, size_t max);

// The value now: info->size bytes for each of info->count elements. NULL if the entity or component is gone.
SPFX_API const void *spfx_property_get(const spfx_world *world, spfx_entity entity,
                                       const spfx_property *property);
// The value as document text; returns the length needed and truncates like snprintf.
SPFX_API size_t spfx_property_format(const spfx_property *property, const void *value, char *out,
                                     size_t size);
// Reads document text into a value. False, leaving value alone, if it doesn't fit the property.
SPFX_API bool spfx_property_parse(const spfx_property *property, const char *text, void *value);

// ---- Tuning while the game runs ----

// Writes a value into a running world at once, limited to the property's range, and remembers it as a change.
// Setting the old value again forgets the change. False if the entity or component is gone.
//
// The value is written once, not held against the game: if a script sets the field again, the game wins, and
// nothing fights it every frame. The change stays listed with the tuned value, which is what Keep writes and
// what a restarted scene gets, once. A value a script keeps setting is better tuned where the script reads
// it from, such as an @export field.
SPFX_API bool spfx_tune(spfx_inspector *inspector, spfx_world *world, spfx_entity entity,
                        const spfx_property *property, const void *value);

// Call once per frame with the running world. A scene that starts again, say after the player died, gets the
// changed values again, so tuning survives a restart.
SPFX_API void spfx_tune_update(spfx_inspector *inspector, spfx_world *world);

typedef struct spfx_tuned {
  spfx_id entity;          // The entity's lasting ID. Zero if it was made while playing.
  spfx_entity made;        // That one then, in the world it was made in. Two of them may have the same name.
  const char *entity_name; // "Fox"
  const char
      *type_name; // Of its component, the same in every world. One script may have another key in each thing.
  spfx_property property;
  const char *before, *now; // As document text.
  const char *cannot_keep;  // Why it can't be kept, in a sentence. NULL if it can.
} spfx_tuned;

#define SPFX_TUNED_ALL SIZE_MAX

// The changes that are neither kept nor discarded, oldest first. Writes up to max and returns how many there
// are. Valid until the next call on this inspector. They also outlive the world they were made in. A change
// is forgotten when the same property is edited in the project's documents: that value counts then.
SPFX_API size_t spfx_tune_list(const spfx_inspector *inspector, spfx_tuned *out, size_t max);
// Writes a change, or all that can be kept, into the project's documents as one step that can be undone. The
// documents still have to be saved. False, with the changes still listed, if a write failed or none of what
// was asked for can be kept.
SPFX_API bool spfx_tune_keep(spfx_inspector *inspector, size_t index);
// The same for `count` changes at once, in one step.
SPFX_API bool spfx_tune_keep_several(spfx_inspector *inspector, const size_t *indexes, size_t count);
// Puts the value from before the change back into the running world (NULL: none is running) and forgets it.
SPFX_API void spfx_tune_discard(spfx_inspector *inspector, spfx_world *world, size_t index);

// ---- A ready-made panel for C programs ----

// Call from `frame`. F1 opens and closes a panel over the running game that lists every property with a
// range, of components and scripts, with Keep and Discard. Kept values are saved to the project at once.
// The game goes on running beside it. It calls spfx_tune_update itself, and turns the app's UI dark. Destroy
// the inspector before the app, say in `stop`.
SPFX_API void spfx_tune_panel(spfx_app *app, spfx_inspector *inspector);

#ifdef __cplusplus
}
#endif
#endif
