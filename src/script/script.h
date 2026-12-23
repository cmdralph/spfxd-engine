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
#include "world/wld_internal.h"

#include <spfx/script.h>
#include <spfx/script_blob.h>
#include <spfx/script_component.h>

#include "lua.h"
#include "lualib.h"

// Names the bindings look for. They are the first atoms, so an atom can be compared with SCR_ATOM_<name>.
#define SCR_ATOMS(X)                                                                                         \
  X(entity)                                                                                                  \
  X(run)                                                                                                     \
  X(run_once)                                                                                                \
  X(stop)                                                                                                    \
  X(position)                                                                                                \
  X(x)                                                                                                       \
  X(y)                                                                                                       \
  X(z)                                                                                                       \
  X(rotation)                                                                                                \
  X(angle)                                                                                                   \
  X(scale)                                                                                                   \
  X(name)                                                                                                    \
  X(alive)                                                                                                   \
  X(active)                                                                                                  \
  X(parent)                                                                                                  \
  X(has)                                                                                                     \
  X(add)                                                                                                     \
  X(remove)                                                                                                  \
  X(despawn)                                                                                                 \
  X(find)                                                                                                    \
  X(children)                                                                                                \
  X(world_position)                                                                                          \
  X(teleport)                                                                                                \
  X(get)                                                                                                     \
  X(set)                                                                                                     \
  X(next)                                                                                                    \
  X(now)                                                                                                     \
  X(tick)                                                                                                    \
  X(step)                                                                                                    \
  X(r)                                                                                                       \
  X(g)                                                                                                       \
  X(b)                                                                                                       \
  X(a)
#define SCR_ATOM_ENUM(name) SCR_ATOM_##name,
enum { SCR_ATOMS(SCR_ATOM_ENUM) SCR_ATOM_COUNT };

// What every entity has. Components and schema functions of the same name are hidden by it; the type
// definitions of the tools keep the same list.
static inline bool scr_is_member(int atom) {
  return atom >= SCR_ATOM_position && atom <= SCR_ATOM_set;
}

typedef struct scr_binding scr_binding;
typedef struct scr_module scr_module;
typedef struct scr_instance scr_instance;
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

// Pools Luau's two page sizes, enforces the limit and keeps totals.
typedef struct scr_heap {
  spfx_allocator base;
  size_t used, peak, limit; // What Luau holds. Pooled pages do not count.
  // How far beyond the limit a script may go for a moment. Then `over` is set, and at its next safepoint
  // everything is collected: only what is still in use then counts as too much. Limit, burst and reserve are
  // twice the limit together, and nothing gets past that.
  size_t burst;
  bool over;
  uint64_t *next_check;  // Set to 0 along with `over`.
  size_t reserve;        // How far the engine's own work may go beyond the limit...
  uint32_t reserve_open; // ...while this is not zero.
  void *free_pages[2];
  uint32_t free_count[2];
} scr_heap;

#define SCR_RESERVE ((size_t)1 << 20)

void scr_heap_init(scr_heap *heap, spfx_allocator base, size_t limit, uint64_t *next_check);
void scr_heap_free(scr_heap *heap);                                            // After lua_close.
void *scr_heap_alloc(void *heap, void *ptr, size_t old_size, size_t new_size); // A lua_Alloc.

// ---- vm.c: the state, limits, entry and garbage collection ----

// A place in a project file.
typedef struct scr_site {
  const char *path; // NULL: unknown.
  int line;         // 0 for a sheet.
  spfx_id asset, object;
  const char *label; // The row as a sentence, or "".
} scr_site;

typedef enum scr_trip { SCR_TRIP_NONE, SCR_TRIP_STEPS, SCR_TRIP_TIME } scr_trip;

typedef struct scr_limits {
  uint64_t steps, max_steps, next_check, started_ns, max_ns;
  uint32_t heavy;   // Library calls in progress that run long between safepoints: check the clock every time.
  scr_trip tripped; // Every later safepoint of this entry raises again, so pcall cannot swallow it.
  scr_site where;   // Where it went over: a script may have caught the error and gone on from there.
  uintptr_t stack_from; // Where the stack was when the outermost entry began.
} scr_limits;

typedef enum scr_phase { SCR_IDLE, SCR_LOADING, SCR_TICKING, SCR_FRAMING } scr_phase;
typedef enum scr_callback {
  SCR_CALL_NONE,
  SCR_CALL_LOAD, // The top level of a file.
  SCR_CALL_START,
  SCR_CALL_TICK,
  SCR_CALL_FRAME,
  SCR_CALL_SEQUENCE // run, run_once and spfx_script_call
} scr_callback;

// Which script is running, for whom, and why.
typedef struct scr_running {
  scr_module *module; // NULL while a new file loads.
  const char *path;
  spfx_entity entity;
  scr_callback callback;
  scr_task *task;    // The sequence, or NULL.
  lua_State *thread; // The engine's thread; the script may have started coroutines on top.
} scr_running;

// The last error a binding raised. The error value is its message; code and hint wait here for the report.
typedef struct scr_failure {
  const char *code, *hint;
  char message[512];
} scr_failure;

typedef struct scr_collector {
  size_t next_at; // Start a cycle at this heap size.
  bool in_cycle;  // An incremental cycle has begun.
  bool automatic; // The heap passed 75% of its limit: Luau collects as it allocates.
  bool after_oom; // Collect everything before the next entry.
} scr_collector;

typedef struct scr_random {
  uint64_t tick, frame, load; // One stream each, so drawing and reloading never change the game's numbers.
} scr_random;

static inline spfx_scripts *scr_of(lua_State *L) {
  return lua_callbacks(L)->userdata;
}

bool scr_vm_open(spfx_scripts *scripts); // Sandboxed. False out of memory.
void scr_vm_close(spfx_scripts *scripts);

// Entries inside one another: a script calls C, which calls a script. The same number in every build, so that
// runs with the same input stay alike. How much stack they take is watched as well.
#define SCR_MAX_NESTED 32
bool scr_has_room(const spfx_scripts *scripts); // False if one more would go too deep.

// Resumes a thread with `args` values on its stack: the only way script code runs. Never raises. `from` is
// the state that is calling, or NULL. Returns Luau's status.
int scr_resume(spfx_scripts *scripts, lua_State *thread, lua_State *from, int args, const scr_running *who);

// Runs fn(L) with ud as its light userdata argument and catches any error, which is out of memory in
// practice. The engine's own work may use the reserve.
bool scr_protect(spfx_scripts *scripts, lua_CFunction fn, void *ud);

// Empties a finished or failed thread for its next use, replacing it if there is no memory to. *ref keeps it.
void scr_thread_reset(spfx_scripts *scripts, lua_State **thread, int *ref);

void scr_restart_steps(spfx_scripts *scripts); // The next instance of a batch gets a full allowance.
void scr_vm_collect(spfx_scripts *scripts);    // At most gc_budget_us, unless memory is nearly used up.
uint64_t scr_now_ns(const spfx_scripts *scripts);

// The number of a name, for finding properties quickly. scr_atom makes one (-1 if there are too many or the
// name is no identifier), scr_atom_find only looks. scr_atom_name gives the text back.
int16_t scr_atom(spfx_scripts *scripts, const char *name, size_t len);
int16_t scr_atom_find(const spfx_scripts *scripts, const char *name, size_t len);
const char *scr_atom_name(const spfx_scripts *scripts, int atom);

// ---- library.c: safe versions of a few library functions ----

void scr_library_open(lua_State *L); // Before the globals are frozen. Raises.

// ---- report.c: errors into spfx_diag ----

_Noreturn void scr_raise_memory(lua_State *L); // Says who holds how much.
// Raises an error in plain words. Call it only where Luau may raise.
_Noreturn void scr_raise(lua_State *L, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);

// Reports the error on top of a thread that failed, then a note per caller. Reads the error value without
// running script code. A script over a limit is stopped.
void scr_report_error(spfx_scripts *scripts, lua_State *thread, const scr_running *who);

// Reports something from inside a binding, at the line that called it. Repeats are counted. Never raises.
void scr_report(spfx_scripts *scripts, lua_State *L, spfx_severity severity, const char *code,
                const char *hint, const char *format, ...) SPFX_PRINTF(6, 7);

// Reports something that has no script line. Repeats are not counted.
void scr_report_plain(spfx_scripts *scripts, spfx_diag diag, const char *format, ...) SPFX_PRINTF(3, 4);

// The line that is running on L: the innermost frame of a script.
scr_site scr_site_here(spfx_scripts *scripts, lua_State *L);

void scr_repeats_flush(spfx_scripts *scripts, bool all); // Once a tick: sums up what repeated.

// message.c: says a Luau message in plain words. Returns its code, "script.error" if it stays as it is. *hint
// may become text or NULL.
const char *scr_translate(const char *luau, char *out, size_t size, const char **hint);

typedef struct scr_repeat {
  uint64_t key; // 0: free
  uint64_t since_ns;
  uint32_t count; // After the first.
  spfx_severity severity;
  const char *code;
  char path[128];
  spfx_id asset, object;
  spfx_entity entity;
  int line;
} scr_repeat;

// ---- value.c: conversions ----

// Beside the spfx_kind values, what a property of `self` can be.
enum { SCR_KIND_OWNER = 64, SCR_KIND_STATE, SCR_KIND_NEED };

// One property of a type. Vector fields also give p_x, p_y and p_z, each a prop of its own.
typedef struct scr_prop {
  int16_t atom;
  uint8_t kind; // spfx_kind or SCR_KIND_*
  uint32_t offset, size;
  uint32_t state; // STATE: index in the instance's table.
  const char *name, *asset;
  const spfx_value_info *values;
  uint32_t value_count;
  scr_binding *need; // NEED: the component.
} scr_prop;

typedef struct scr_entity { // userdata: one per entity while that lives
  spfx_entity entity;
} scr_entity;

enum { SCR_TAG_ENTITY = 1, SCR_TAG_SELF, SCR_TAG_COMPONENT, SCR_TAG_BATCH, SCR_TAG_TIME, SCR_TAG_EACH };
enum {
  SCR_LTAG_COLOR = 1,
  SCR_LTAG_ASSET
}; // A colour is 0xRRGGBBAA; an asset an index into scripts->assets.

typedef struct scr_asset {
  spfx_id id;
  char kind[SPFX_SCRIPT_MAX_NAME + 1];
} scr_asset;

void scr_push_entity(spfx_scripts *scripts, lua_State *L, spfx_entity entity);
void scr_push_color(lua_State *L, spfx_color color);
// Pushes the value stored at `at`. Not for SCR_KIND_*.
void scr_push_field(spfx_scripts *scripts, lua_State *L, const void *at, const scr_prop *prop);
void scr_push_zero(spfx_scripts *scripts, lua_State *L, const scr_prop *prop); // What a dead entity reads as.
// Checks the value at index and writes its prop->size bytes to out. Raises, writing nothing, on a wrong type.
void scr_check_field(spfx_scripts *scripts, lua_State *L, int index, const scr_prop *prop, void *out);
void scr_push_value(spfx_scripts *scripts, lua_State *L, const spfx_script_value *value);
void scr_to_value(spfx_scripts *scripts, lua_State *L, int index, spfx_script_value *out); // Never raises.
bool scr_field_to_value(spfx_scripts *scripts, const void *at, const scr_prop *prop, spfx_script_value *out);
bool scr_value_to_field(const spfx_script_value *value, const scr_prop *prop,
                        void *out);              // False: wrong kind.
const char *scr_kind_text(const scr_prop *prop); // "a number", "true or false" and so on.

// ---- bind.c: types and their properties, self, components ----

typedef struct scr_ref_entry {
  spfx_entity entity;
  int ref;
} scr_ref_entry;

// One userdata per living entity, kept so that == and table keys work.
typedef struct scr_ref_set {
  bas_map index; // entity -> entry + 1
  BAS_ARRAY(scr_ref_entry) entries;
  int sweep;
} scr_ref_set;

struct scr_binding {
  spfx_scripts *scripts;
  bas_arena memory;
  const char *name; // As in messages: "sprite", or the script's file name.
  spfx_type type;
  uint32_t size;
  scr_prop *props;
  uint32_t prop_count;
  uint16_t *slots; // Open addressing by atom; prop index + 1.
  uint32_t mask;
  scr_ref_set refs; // Component userdata.
};

typedef struct scr_component { // userdata: one per entity and type
  spfx_entity entity;
  scr_binding *binding;
} scr_component;

typedef struct scr_self { // userdata: one per instance
  spfx_entity entity;
  scr_module *module;
  scr_instance *instance; // NULL once the script is gone from the entity.
} scr_self;

void scr_bind_open(lua_State *L);      // Metatables and globals. Raises.
void scr_bind_functions(lua_State *L); // Schema functions registered since the last call. Raises.
void scr_bind_close(spfx_scripts *scripts);
void scr_bind_sweep(spfx_scripts *scripts); // Lets go of a few userdata of dead entities.
void scr_bind_check(spfx_scripts *scripts); // Rebuilds what a changed registry made stale.

// Makes the metatable of a userdata tag. NULL functions are left out. Raises.
typedef struct scr_access {
  const char *type; // What typeof says.
  lua_UserdataDirectAccess get, set;
  lua_UserdataDirectNamecall call;
  lua_CFunction text; // __tostring
  bool equal;         // Two userdata of one entity are equal even after it died.
} scr_access;
void scr_make_metatable(lua_State *L, int tag, const scr_access *access);
void scr_check_world(lua_State *L); // Raises while a file loads: the scene does not exist yet.
// Raises in `frame`, for what changes the game and not only its looks. The two texts together name it.
void scr_check_not_in_frame(lua_State *L, const char *prefix, const char *name);

// Fills a binding from a description. `extra` is room for that many more props, added with scr_binding_add
// before scr_binding_index. Strings are copied.
void scr_binding_init(spfx_scripts *scripts, scr_binding *out, const spfx_type_info *info, uint32_t extra);
scr_prop *scr_binding_add(scr_binding *binding, const char *name, int kind);
void scr_binding_index(scr_binding *binding);
void scr_binding_free(scr_binding *binding);
void scr_binding_anchor(lua_State *L, const scr_binding *binding);  // Keeps the names of its choices. Raises.
scr_binding *scr_binding_of(spfx_scripts *scripts, spfx_type type); // Of a component; made on first use.
const scr_prop *scr_binding_find(const scr_binding *binding, const char *name);

static inline const scr_prop *scr_binding_prop(const scr_binding *binding, int atom) {
  for (uint32_t at = (uint32_t)atom & binding->mask; binding->slots[at]; at = (at + 1) & binding->mask) {
    const scr_prop *prop = &binding->props[binding->slots[at] - 1];
    if (prop->atom == atom) return prop;
  }
  return NULL;
}

int scr_ref_find(const scr_ref_set *set, spfx_entity entity); // LUA_NOREF if there is none.
// Adds the userdata on top of L. Raises out of memory, adding nothing.
void scr_ref_add(spfx_scripts *scripts, lua_State *L, scr_ref_set *set, spfx_entity entity);
void scr_ref_free(spfx_scripts *scripts, scr_ref_set *set);
void scr_push_component(spfx_scripts *scripts, lua_State *L, scr_binding *binding, spfx_entity entity);

// ---- bind_entity.c, bind_world.c ----

void scr_entity_open(lua_State *L); // The entity's metatable. Raises.
void scr_world_open(lua_State *L);  // each, count, nearest, input, time, color, spfx. Raises.
// Reports the use of an entity that is gone or was never set.
void scr_report_dead(spfx_scripts *scripts, lua_State *L, spfx_entity entity, const char *what);
// Calls a schema function with the arguments from index `first` on. Returns how many results it pushed.
int scr_call_function(lua_State *L, uint32_t index, int first);
bool scr_is_marker(lua_State *L, int index); // A spfx.state or spfx.need value. Its table has [1] or `need`.

// Attributes world calls to the running line until scr_author_end. No Luau call may come between them.
spfx_author scr_author_here(spfx_scripts *scripts, lua_State *L);

// ---- module.c: files and their versions ----

// One loaded version of a file. Old ones stay while a sequence runs them.
typedef struct scr_code {
  struct scr_code *next; // An older version.
  uint8_t *bytes;
  size_t size;
  scr_blob blob;       // Points into bytes.
  bas_arena memory;    // Holds `type`.
  spfx_type_info type; // As declared, with the defaults of this version.
  scr_binding binding; // The properties of self.
  uint32_t state_count;
  int exports_ref, start_ref, tick_ref, frame_ref;
  int env_ref;      // The file's globals. Kept, so that `env` never names another table.
  int fields_ref;   // The table given to spfx.fields.
  int state_ref;    // Initial values of the state fields.
  int snapshot_ref; // What the file's own locals held after loading.
  const void *env;  // Tells which version a function belongs to.
  uint32_t tasks;   // Sequences running this version.
} scr_code;

struct scr_module {
  spfx_scripts *scripts;
  spfx_id script;
  spfx_type type;
  uint8_t memory_category;
  bool stopped;                        // Over a limit.
  scr_code *code;                      // The newest version, then older ones.
  BAS_ARRAY(scr_instance *) instances; // In storage order.
  int synced;                          // How many the last sync found. Ones made since stand behind them.
  BAS_ARRAY(scr_instance *) walk;      // Scratch for the next order.
  uint32_t queued;                     // Sequences put off to the next tick that have not begun yet.
  bas_map by_entity;                   // entity -> scr_instance *
};

scr_module *scr_module_find(const spfx_scripts *scripts, spfx_id script);
void scr_module_free(spfx_scripts *scripts, scr_module *module); // After lua_close.
const char *scr_module_name(const scr_module *module);           // For messages: "player".

// Checks a payload and runs its top level. NULL, reported, on any failure; nothing else has changed then.
scr_code *scr_code_load(spfx_scripts *scripts, spfx_bytes payload, uint8_t memory_category);
void scr_code_free(spfx_scripts *scripts, scr_code *code);
void scr_code_release(spfx_scripts *scripts, scr_module *module); // Frees old versions nothing runs.
// Points the properties of `self` at the layout the registry has for the type now. Properties that are no
// fields stay.
void scr_code_relayout(spfx_scripts *scripts, scr_code *code, const spfx_type_info *type);
void scr_push_state(lua_State *L, const scr_code *code); // A table of a new instance's state. Raises.
// Names the file's own locals that the game has changed since it was loaded: "a, b", or "". Raises.
void scr_changed_locals(lua_State *L, const scr_code *code, char *out, size_t size);

// ---- instance.c: which entities carry which scripts ----

struct scr_instance {
  spfx_entity entity;
  scr_module *module;
  scr_self *self;
  int self_ref, state_ref, entity_ref;
  uint8_t *row; // In the world. Good only while `rows` is the current number of scripts->rows.
  const uint8_t *skip;
  uint32_t rows, seen; // `seen`: the sync that last found its row.
  uint32_t tasks;      // Its running sequences.
  bool started, warned;
  bool cut_short; // Its `start` was stopped by a limit.
};

// Walks the pages: notes new, moved and gone rows, and drops what belonged to gone ones.
void scr_instances_sync(spfx_scripts *scripts, scr_module *module);
// The instance of a script on an entity, made if need be. NULL if the entity lacks the script or script
// memory ran out (reported).
scr_instance *scr_instance_of(spfx_scripts *scripts, scr_module *module, spfx_entity entity);
const scr_base *scr_instance_row(const spfx_scripts *scripts, const scr_instance *instance); // NULL: gone.
bool scr_instance_gone(const spfx_scripts *scripts, const scr_instance *instance); // Removed, or added anew.
bool scr_instance_runs(const spfx_scripts *scripts,
                       const scr_instance *instance);                   // Not gone, off or stopped.
void scr_instance_start(spfx_scripts *scripts, scr_instance *instance); // If it has not started.
// Ends their sequences and lets `start` run again at the next tick; returns how many. Either all, or only
// those whose `start` was stopped by a limit.
uint32_t scr_instances_restart(spfx_scripts *scripts, scr_module *module, bool only_cut_short);
void scr_add_needs(spfx_scripts *scripts, const scr_module *module, spfx_entity entity);

// ---- task.c: sequences ----

typedef enum scr_wait { SCR_WAIT_NONE, SCR_WAIT_TICKS, SCR_WAIT_UNTIL } scr_wait;
typedef enum scr_outcome { SCR_FAILED, SCR_WAITING, SCR_DONE } scr_outcome;

struct scr_task {
  scr_instance *instance; // NULL once cancelled or finished; the task is then swept.
  scr_module *module;
  scr_code *code;
  spfx_entity entity;
  lua_State *thread; // NULL once finished.
  int thread_ref, until_ref;
  uint64_t name;    // Hash of the name given to run_once, or 0.
  uint32_t ticks;   // Left to wait. Stands still while the instance is off.
  uint32_t since;   // The tick in which it began to wait.
  uint8_t wait;     // scr_wait
  uint8_t callback; // scr_callback
  bool running;
  bool queued; // Put off by the depth limit: it has not begun.
};

void scr_task_open(lua_State *L); // wait and wait_until. Raises.
// Makes a sequence of the function and `args` values on top of L, which it takes. Raises, changing nothing.
scr_task *scr_task_make(lua_State *L, scr_instance *instance, int args, uint64_t name, scr_callback callback);
// Runs it to its first wait. Never raises. When DONE its results are on its thread; then call
// scr_task_finish.
scr_outcome scr_task_run(spfx_scripts *scripts, scr_task *task, lua_State *from, int args);
void scr_task_finish(spfx_scripts *scripts, scr_task *task);
void scr_tasks_wake(spfx_scripts *scripts);                           // Those that are due, oldest first.
void scr_tasks_cancel(spfx_scripts *scripts, scr_instance *instance); // All of an instance.
void scr_tasks_sweep(spfx_scripts *scripts);                          // Forgets finished ones.
// Stops a script whose chains of sequences have filled the script memory, and drops the links that wait.
void scr_tasks_flooded(spfx_scripts *scripts, scr_module *module);
int scr_self_run(lua_State *L);                                       // The functions of self.
int scr_self_run_once(lua_State *L);
int scr_self_stop(lua_State *L);

// ---- schedule.c ----

typedef struct scr_batch { // userdata: the rows of one dispatch
  scr_module *module;
  int next, end;
  scr_instance *current;
} scr_batch;

void scr_dispatch_open(lua_State *L); // Loads the dispatcher. Raises.
void scr_dispatch(spfx_scripts *scripts, scr_module *module, scr_callback callback, float dt);

// ---- script.c: the public functions ----

struct spfx_scripts {
  spfx_world *world;
  spfx_registry *registry;
  spfx_allocator allocator; // Engine memory; running out ends the program.
  spfx_diag_sink diag;
  spfx_script_host host;
  scr_heap heap; // Script memory only.
  lua_State *L;
  scr_limits limits;
  scr_running running;
  scr_failure failure;
  scr_collector collector;
  scr_random random;
  scr_repeat repeats[64];
  uint64_t clock_offset_ns; // Tests move the clock with this.

  bas_map atom_index; // Hash of a name -> atom + 1
  bas_arena atom_names;
  BAS_ARRAY(const char *) atoms;

  BAS_ARRAY(scr_module *) modules; // In run order: sheets first, then by order, then by id.
  BAS_ARRAY(scr_binding *) bindings;
  uint16_t binding_of[SPFX_MAX_TYPES]; // Index in bindings + 1.
  uint32_t registry_epoch, function_count;
  scr_ref_set entity_refs;
  BAS_ARRAY(spfx_type) atom_types; // By atom: the component of that name, 0 if not looked up yet.
  bas_map methods;                 // atom + 1 -> index of a schema function about an entity
  // The userdata of no entity; the metatable of markers; a table that keeps the names of choices alive.
  int none_ref, marker_ref, names_ref;
  BAS_ARRAY(scr_asset) assets;
  BAS_ARRAY(scr_task *) tasks; // Oldest first.

  lua_State *dispatch_thread, *test_thread; // For batches; for the functions of wait_until.
  int dispatch_thread_ref, test_thread_ref, dispatch_ref, batch_ref;
  scr_batch *batch;

  char *text; // Holds the string of the last spfx_script_value given out.
  size_t text_capacity;
  uint32_t entry; // Counts outermost entries; a loop over entities lives within one.
  uint32_t depth, sync, tick;
  uint32_t rows, rows_counter; // The number of this tick or frame while row pointers hold, else 0.
  scr_phase phase;
  scr_code *loading; // The file whose top level is running.
  bool resolving;    // Luau is looking up globals ahead of time: values that change must not be found.
  float step;
  uint32_t step_limit, time_limit_ms, gc_budget_us;
  spfx_scripts_stats stats;
};

// Rows stay where they are until the tick or frame ends.
static inline bool scr_row_is_current(const spfx_scripts *scripts, const scr_instance *instance) {
  return instance->rows == scripts->rows; // Never 0 in an instance that has been synced.
}

// Catches up with types and functions added to the registry since the last tick, frame or load.
void scr_refresh(spfx_scripts *scripts);

// True, after reporting it, if a script is running and `what` must not be called.
bool scr_is_busy(spfx_scripts *scripts, const char *what);

#endif
