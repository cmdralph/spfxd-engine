// Private to src/script (and its tests). Each block names the file that implements it.
//
// ---- Rules for code that touches Luau ----
// Luau is built with LUA_USE_LONGJMP: an error is a longjmp that skips every C frame up to the nearest
// lua_resume or lua_cpcall. It runs no cleanup. Every function here that takes a lua_State obeys:
//
//  1. Read and check all arguments before taking anything that must be given back.
//  2. Hold no heap block, lock, author, iterator or half-made change across a call that can raise. That is
//     any luaL_ check, lua_call, and any call that may allocate (push of a string, table or userdata).
//     spfx_author_begin and end surround world calls only, never Luau calls.
//  3. C enters Luau only through lua_resume or lua_cpcall, pushes of arguments included. No plain lua_call
//     from a frame that is not already inside one.
//  4. Schema functions and host callbacks never see a lua_State.
//  5. The interrupt raises only when gc < 0 (never during a collection step).
//  6. A change to both world and VM (attach, reload) runs under lua_cpcall and is undone if it fails.
//  7. Out of script memory is a Luau error like any other. Never call luaL_tolstring or any metamethod on
//     an error value; read it with lua_type and lua_tolstring only.
//  8. No C++ file includes lua.h: C++ destructors must never sit under a Luau frame.
//
// Tests run every binding with an allocator that fails at the Nth allocation, for every N, under ASan.
#ifndef SCR_SCRIPT_H
#define SCR_SCRIPT_H

#include "base/base.h"

#include <spfx/script.h>
#include <spfx/script_blob.h>

#include "lua.h"
#include "lualib.h"

// Userdata tags and light userdata tags.
enum { SCR_TAG_ENTITY = 1, SCR_TAG_SELF, SCR_TAG_COMPONENT };
enum { SCR_LTAG_COLOR = 1, SCR_LTAG_ASSET }; // colour: 0xRRGGBBAA; asset: index into scr_assets

// Payload of the entity userdata: one per entity, kept until the entity is despawned.
typedef struct scr_entity {
  spfx_entity entity;
} scr_entity;

// Payload of self and component userdata: one per (entity, type).
typedef struct scr_ref {
  spfx_entity entity;
  spfx_type type;
  const uint8_t *skip; // self only: this tick's skip byte for the row, read by the dispatcher
} scr_ref;

// One property of a type, found by the string atom of its name. Vector fields also give _x, _y, _z.
typedef struct scr_prop {
  int16_t atom;
  uint8_t kind;  // spfx_kind
  uint8_t flags; // SPFX_FIELD_*, SCR_PROP_*
  uint32_t offset;
  uint16_t size;  // element size, string capacity
  uint16_t extra; // enum or asset details, index of a state field
} scr_prop;
enum { SCR_PROP_READONLY = 1 << 8, SCR_PROP_STATE = 1 << 9 };

typedef struct scr_module scr_module;
typedef struct scr_task scr_task;

// ---- blob.c: the payload reader ----

// What every script's component starts with (schema/script.toml), before the fields the script declares.
typedef struct scr_base {
  spfx_id source;
  bool disabled, started;
} scr_base;

// The registry's limit less the fields of scr_base.
#define SCR_MAX_FIELDS (SPFX_SCRIPT_MAX_FIELDS - 3)

// A checked payload.
typedef struct scr_blob {
  spfx_script_info info;
  const char *path; // Points into the payload, as does every string.
  uint16_t flags;
  spfx_bytes strings, code;
  const uint8_t *fields, *choices, *needs,
                                       *
    requires, *
            lines; // Records; read them with the functions below.
  uint32_t field_count, choice_count, need_count, require_count, line_count;
} scr_blob;

// Checks a payload and points `out` into it. False, with a diagnostic, if anything is damaged.
bool scr_blob_open(spfx_bytes payload, spfx_diag_sink diag, scr_blob *out);
spfx_script_field scr_blob_field(const scr_blob *blob, uint32_t index);
const char *scr_blob_string(const scr_blob *blob, uint32_t offset); // offset has been checked by open
const char *scr_blob_choice(const scr_blob *blob, uint32_t index);
const char *scr_blob_need(const scr_blob *blob, uint32_t index);
spfx_script_line scr_blob_line(const scr_blob *blob, uint32_t index);

// The bytes a field of this kind takes in the component; 0 for a kind scripts cannot declare.
uint32_t scr_field_size(const spfx_script_field *field);
uint32_t scr_field_align(const spfx_script_field *field);

// ---- declare.c: the component type of a script ----

#define SCR_TYPE_NAME_SIZE 20 // "script:" and an id

void scr_type_name(spfx_id script, char out[SCR_TYPE_NAME_SIZE]);

// Describes the component type of a payload. Memory comes from the arena, except strings, which stay in the
// payload.
spfx_type_info scr_describe_type(bas_arena *arena, const spfx_registry *registry, const scr_blob *blob);

// Declares that type. Zero, with a diagnostic from the registry, on failure.
spfx_type scr_declare_type(const scr_blob *blob, spfx_registry *registry);

// ---- heap.c: the VM's allocator ----
// Pools Luau's two page sizes (16 KiB - 24, 32 KiB - 24), enforces the limit and keeps totals.
typedef struct scr_heap {
  spfx_allocator base;
  size_t used, peak, limit;
  void *free_small, *free_large;
  uint32_t free_small_count, free_large_count;
} scr_heap;

void scr_heap_init(scr_heap *heap, spfx_allocator base, size_t limit);
void scr_heap_free(scr_heap *heap);
void *scr_heap_alloc(void *heap, void *ptr, size_t old_size, size_t new_size); // a lua_Alloc

// ---- vm.c: state, sandbox, limits, garbage collection ----
typedef struct scr_limits {
  uint64_t steps, max_steps, max_ns, started_ns;
  uint32_t cursor_seen; // steps restart when the dispatcher moves to the next instance
  bool tripped;         // every later safepoint of this entry raises again
} scr_limits;

lua_State *scr_vm_open(spfx_scripts *scripts);  // sandboxed; NULL out of memory
void scr_vm_begin_entry(spfx_scripts *scripts); // resets the limits before a resume or cpcall
void scr_vm_collect(spfx_scripts *scripts);     // at most gc_budget_us

// ---- script.c: the public functions ----
struct spfx_scripts {
  spfx_world *world;
  spfx_registry *registry;
  spfx_allocator allocator; // engine memory; running out ends the program (base rule)
  spfx_diag_sink diag;
  spfx_script_host host;
  scr_heap heap; // script memory only
  lua_State *L;
  scr_limits limits;
  BAS_ARRAY(scr_module *) modules; // in run order: order, then sheets first, then script id
  BAS_ARRAY(scr_task) tasks;       // a binary heap on (wake_tick, serial) for SCR_WAIT_TICK
  bas_map entity_refs;             // entity -> registry ref of its userdata
  uint64_t tick, serial, random_state, frame_random_state;
  uint32_t step_limit, time_limit_ms, gc_budget_us;
  bool in_entry, in_frame;
  spfx_scripts_stats stats;
};

// ---- report.c: errors into spfx_diag ----
// Reports the error on top of thread: translated message, script line or sheet row, entity, then one
// SPFX_NOTE per caller. Repeats of (module, line, code) are counted and summarised once a second.
void scr_report_error(spfx_scripts *scripts, lua_State *thread, const scr_module *module, spfx_entity entity);
void scr_report(spfx_scripts *scripts, lua_State *L, const char *code, const char *hint, const char *format,
                ...) SPFX_PRINTF(5, 6); // from inside a binding: finds the calling line

// ---- value.c: conversions ----
void scr_push_entity(spfx_scripts *scripts, lua_State *L, spfx_entity entity);
void scr_push_field(spfx_scripts *scripts, lua_State *L, const void *component, const scr_prop *prop);
// Checks the value at index against prop and returns its bytes in out (size >= prop->size). Raises on a
// wrong type, naming the property.
void scr_check_field(spfx_scripts *scripts, lua_State *L, int index, const scr_prop *prop, void *out);
void scr_push_value(spfx_scripts *scripts, lua_State *L, const spfx_script_value *value);
bool scr_to_value(spfx_scripts *scripts, lua_State *L, int index, spfx_script_value *out); // never raises

// ---- bind.c: entity, self, component, colour, asset; libraries ----
bool scr_bind_open(spfx_scripts *scripts, lua_State *L);                 // inside lua_cpcall
bool scr_bind_type(spfx_scripts *scripts, lua_State *L, spfx_type type); // builds scr_prop tables

// ---- module.c: load and reload ----
struct scr_module {
  spfx_id script;
  const char *path;
  int32_t order;
  spfx_type type;
  uint16_t flags;    // SPFX_SCRIPT_IS_SHEET
  int exports_ref;   // the table the module returned
  int callbacks_ref; // tick, frame, start
  uint8_t memcat;
  bool stopped; // over a limit
  const spfx_script_line *lines;
  uint32_t line_count;
  scr_prop *props;
  uint32_t prop_count;
};

scr_module *scr_module_find(spfx_scripts *scripts, spfx_id script);

// ---- instance.c: which entities carry which scripts ----
// Mirrors each script type's rows in page order, so the dispatcher gets a dense array of selves.
typedef struct scr_rows {
  spfx_entity *entities;
  uint32_t count, capacity;
  int selves_ref;
} scr_rows;

// Walks the pages, updates the mirror, queues instances whose spfx_started is 0 and drops the sequences
// and state of instances that are gone.
void scr_instances_sync(spfx_scripts *scripts, scr_module *module);
// Pushes self for (entity, module), creating it, and running start first if it has not run.
bool scr_instance_push(spfx_scripts *scripts, lua_State *L, scr_module *module, spfx_entity entity);

// ---- task.c: sequences ----
typedef enum scr_wait { SCR_WAIT_NONE, SCR_WAIT_TICK, SCR_WAIT_UNTIL } scr_wait;

struct scr_task {
  uint64_t serial, wake_tick;
  spfx_entity entity; // the owner: a task of a dead owner is never resumed
  spfx_type type;
  int thread_ref, until_ref;
  uint32_t name; // interned; 0 for run()
  uint8_t wait;  // scr_wait
};

// Starts the function on top of L as a sequence of (entity, type) and runs it to its first wait.
void scr_task_start(spfx_scripts *scripts, lua_State *L, spfx_entity entity, spfx_type type, uint32_t name);
void scr_tasks_wake(spfx_scripts *scripts); // due ones, in (wake_tick, serial) order
void scr_tasks_cancel(spfx_scripts *scripts, spfx_entity entity, spfx_type type); // type 0: all of entity

// ---- schedule.c ----
// dispatch.luau, compiled ahead (dispatch_code.h), runs one callback over a module's selves:
//   for i = first, count do
//     local self = selves[i]
//     buffer.writeu32(cursor, 0, i)
//     if self.__live then fn(self, dt) end
//   end
// After an error C reads the cursor, reports, resets the thread and resumes it from i + 1.
void scr_dispatch(spfx_scripts *scripts, scr_module *module, const char *callback, float dt);

#endif
