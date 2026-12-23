// A component field's bytes and the document text for them: the one conversion between the two, shared by the
// inspector, tuning, the scene cooker and live links.
#ifndef INS_VALUE_H
#define INS_VALUE_H

#include "document/model.h"

#include <spfx/reflect.h>

#define INS_WHY_SIZE 128

// The bytes of all of a field's elements.
static inline size_t ins_field_bytes(const spfx_field_info *info) {
  return (size_t)info->size * (info->count ? info->count : 1);
}

// What references in the text stand for. A zeroed struct resolves assets by their ID alone and refuses
// references to entities; NULL does the same and also takes handles back, as spfx_property_parse does.
typedef struct ins_resolve {
  // The asset meant. NULL: ref->asset, or for a part of a file the ID derived from its name. False refuses.
  bool (*asset)(void *user, const spfx_ref *ref, spfx_id *out);
  // The entity meant by "#id". False refuses; true with a zero entity is allowed.
  bool (*entity)(void *user, const spfx_ref *ref, spfx_entity *out);
  void *user;
  bool live; // Accept "live:<handle>": only for text that never left this program.
} ins_resolve;

// Reads TOML value text into a field (ins_field_bytes at out). A list may be shorter than the field, and the
// elements it leaves out keep what out held. False, with out untouched and a sentence in why ("must be true
// or false"), if the text does not fit. Ranges for people are not checked here.
bool ins_value_read(const spfx_field_info *info, spfx_str text, const ins_resolve *resolve, void *out,
                    char why[INS_WHY_SIZE]);

// The lasting ID of an entity, for writing a reference to it.
typedef bool (*ins_entity_id_fn)(void *user, spfx_entity entity, spfx_id *out);

// Appends the text for a field's value, the shortest that reads back to the same bytes. An entity with no
// lasting ID is written as "live:<handle>", which no file may hold. NULL entity_id: all of them are.
void ins_value_write(const spfx_field_info *info, const void *value, ins_entity_id_fn entity_id, void *user,
                     doc_text *out);

// The 8 bits per channel a document keeps of a colour.
void ins_color_round(float rgba[4]);

#endif
