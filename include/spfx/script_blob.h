// The payload of an SPFX_BLOB_SCRIPT (spfx/blob.h): one compiled script or event sheet. Written by
// libspfx_tools, read by the script module.
//
// Little-endian. Offsets count from the start of the payload. Records are read with memcpy. Every size,
// offset, count, kind and string is checked before anything is created. The bytecode inside cannot be
// checked: see docs/modules/scripting.md, "Trust".
#ifndef SPFX_SCRIPT_BLOB_H
#define SPFX_SCRIPT_BLOB_H

#include <spfx/reflect.h> // spfx_kind

#ifdef __cplusplus
extern "C" {
#endif

#define SPFX_SCRIPT_MAGIC   0x43535053u // "SPSC"
#define SPFX_SCRIPT_VERSION 1
#define SPFX_SCRIPT_LUAU    751 // The pinned Luau release. A test keeps it equal to deps/.
// spfx_blob_header.layout for this payload: a runtime with another value refuses the blob.
#define SPFX_SCRIPT_LAYOUT ((uint64_t)SPFX_SCRIPT_VERSION << 32 | SPFX_SCRIPT_LUAU)

#define SPFX_SCRIPT_MAX_BYTES   (16u << 20)
#define SPFX_SCRIPT_MAX_FIELDS  256u
#define SPFX_SCRIPT_MAX_CHOICES 256u // Of one field.
#define SPFX_SCRIPT_MAX_NAME    64u  // Bytes of a field, choice or component name, without the NUL.
#define SPFX_SCRIPT_MAX_LINES   200000u

typedef enum spfx_script_section {
  SPFX_SCRIPT_SECTION_NONE = 0,
  SPFX_SCRIPT_STRINGS,  // UTF-8, each NUL-terminated; offset 0 is "". count is 0.
  SPFX_SCRIPT_INFO,     // exactly one spfx_script_info
  SPFX_SCRIPT_CODE,     // Luau bytecode. count is 0.
  SPFX_SCRIPT_FIELDS,   // spfx_script_field[], in declaration order
  SPFX_SCRIPT_CHOICES,  // uint32_t string offsets: the values of choice fields
  SPFX_SCRIPT_NEEDS,    // uint32_t string offsets: component names added when the script is attached
  SPFX_SCRIPT_REQUIRES, // spfx_script_require[]
  SPFX_SCRIPT_LINES     // spfx_script_line[]; entry i is generated line i + 1. Sheets only.
} spfx_script_section;

enum {
  SPFX_SCRIPT_IS_SHEET = 1 << 0 // header flags
};

typedef struct spfx_script_header { // 16 bytes, then section_count entries
  uint32_t magic;
  uint16_t version;
  uint16_t flags;
  uint32_t size; // the whole payload
  uint32_t section_count;
} spfx_script_header;

typedef struct spfx_script_entry {
  uint32_t kind; // spfx_script_section, each at most once
  uint32_t offset, size, count;
} spfx_script_entry;

typedef struct spfx_script_info {
  spfx_id script; // the script or sheet asset
  uint32_t path;  // string offset: project path, for diagnostics
  int32_t order;  // lower ticks first; ties by script id
} spfx_script_info;

// One declared field. It becomes one field of the script's component type, after `source`, `disabled` and
// `started`, which every script's component has (schema/script_component.toml).
//
// `was` is the name before, or in event sheets `spfx_id_` and the variable's ID, so that a running game keeps
// the value of a variable that is renamed.
//
// name, was, asset_kind and the names in NEEDS match [a-z][a-z0-9_]*. No two fields share a name, and these
// are taken: entity, run, run_once, stop, source, disabled, started and everything starting with spfx_.
// Together the fields take at most SPFX_MAX_COMPONENT_SIZE bytes. Parts a kind does not use are zero.
typedef struct spfx_script_field {     // 72 bytes
  uint32_t name, was;                  // string offsets; was is 0 unless renamed
  uint8_t kind;                        // BOOL, I32, F64, VEC3, COLOR, ENUM, STRING, ENTITY or ASSET
  uint8_t flags;                       // SPFX_FIELD_* from spfx/reflect.h
  uint16_t capacity;                   // STRING: bytes including the NUL
  uint32_t first_choice, choice_count; // ENUM: range in the CHOICES section
  uint32_t asset_kind;                 // ASSET: string offset, "image", "audio", "prefab"...
  double number[4];                    // default: number, bool or index of the choice in [0], vector, colour
  spfx_id asset;                       // default asset
  uint32_t text;                       // default string: string offset
  uint32_t zero;
} spfx_script_field;

typedef struct spfx_script_require {
  uint32_t path, zero; // as written in the require call
  spfx_id module;
} spfx_script_require;

// Where a generated line of a compiled sheet came from. Zero ids: lines the compiler added.
typedef struct spfx_script_line { // 24 bytes
  spfx_id row;
  spfx_id block;  // the condition or action, or zero for the row itself
  uint32_t label; // string offset: the row as a sentence, for messages; 0 in release builds
  uint32_t zero;
} spfx_script_line;

SPFX_STATIC_ASSERT(sizeof(spfx_script_header) == 16, "spfx_script_header layout");
SPFX_STATIC_ASSERT(sizeof(spfx_script_info) == 16, "spfx_script_info layout");
SPFX_STATIC_ASSERT(sizeof(spfx_script_field) == 72, "spfx_script_field layout");
SPFX_STATIC_ASSERT(sizeof(spfx_script_line) == 24, "spfx_script_line layout");

// Checks everything about a payload except the bytecode. False, with a diagnostic, if it is damaged.
SPFX_API bool spfx_script_blob_check(spfx_bytes payload, spfx_diag_sink diag);

#ifdef __cplusplus
}
#endif
#endif
