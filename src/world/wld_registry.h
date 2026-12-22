// Private to registry.c and describe.c: the entries a registry holds, and how they are made and compared.
#ifndef WLD_REGISTRY_H
#define WLD_REGISTRY_H

#include "world/wld_internal.h"

// Every entry lives in an arena of its own, so replacing one frees exactly its strings and tables.
typedef struct reg_type {
  spfx_type_info info;
  bas_arena memory;
  spfx_type next; // The next type whose name has the same hash.
} reg_type;

typedef struct reg_event {
  spfx_event_info info;
  bas_arena memory;
} reg_event;

typedef struct reg_function {
  spfx_function_info info;
  bas_arena memory;
} reg_function;

// ---- describe.c ----
//
// The make_ functions copy a description and check it: NULL, after reporting, if it can't be used.

bool reg_fail(spfx_diag_sink diag, const char *hint, const char *format, ...) SPFX_PRINTF(3, 4);
bool reg_name_ok(const char *name);
reg_type *reg_make_type(spfx_allocator a, spfx_diag_sink diag, const spfx_type_info *in);
reg_event *reg_make_event(spfx_allocator a, spfx_diag_sink diag, const spfx_event_info *in);
reg_function *reg_make_function(spfx_allocator a, spfx_diag_sink diag, const spfx_function_info *in);
void reg_free_type(reg_type *t);
void reg_free_event(reg_event *e);
void reg_free_function(reg_function *f);

bool reg_same_text(const char *a, const char *b);
bool reg_same_layout(const spfx_type_info *a, const spfx_type_info *b);
// For two types of the same layout: whether data read from a file would still end up the same, which also
// depends on earlier names, defaults and which fields are kept at run time only.
bool reg_same_binding(const spfx_type_info *a, const spfx_type_info *b);
// Whether a handler of one can read the other. The ids may differ.
bool reg_same_payload(const spfx_event_info *a, const spfx_event_info *b);
bool reg_same_function(const spfx_function_info *a, const spfx_function_info *b);

#endif
