// Luau scripts and compiled event sheets attached to the entities of one world.
//
// Rules that hold for every function here:
//  - One spfx_scripts belongs to one world and to that world's thread. It owns one Luau virtual machine.
//  - A script is a component type of the world. Its declared fields are that component's fields, so the
//    inspector, cooked scenes, saves and "What changed this?" need nothing special (spfx/world.h). Attaching
//    a script is adding its component; removing the component detaches it.
//  - Only cooked payloads are loaded (spfx/script_blob.h). This library cannot compile Luau. Luau does not
//    check bytecode, so a payload is trusted exactly as far as the program that ships it.
//  - No function exposes a lua_State: no caller's C frame can ever be unwound by a Luau error.
//  - A mistake in a script is reported in plain English through the diagnostic sink and stops that callback
//    only. Nothing a script does ends the program.
//  - load, restart, destroy, tick and frame must not be called from inside a callback of spfx_script_host or
//    from a schema function a script called. get, set and call may be.
//
// Call order without spfx_app: create, load, instantiate the scene, then each tick
//   spfx_world_tick_begin -> your code -> spfx_scripts_tick -> physics -> spfx_world_tick_end
// and each frame spfx_world_frame_begin -> spfx_scripts_frame -> spfx_world_frame_sync.
#ifndef SPFX_SCRIPT_H
#define SPFX_SCRIPT_H

#include <spfx/reflect.h> // spfx_kind, and through world.h: spfx_world, spfx_entity, spfx_type

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_scripts spfx_scripts;

// ---- What the program provides ----

typedef enum spfx_script_press {
  SPFX_SCRIPT_HELD = 0, // Down now.
  SPFX_SCRIPT_PRESSED,  // Went down since the last tick.
  SPFX_SCRIPT_RELEASED  // Went up since the last tick.
} spfx_script_press;

// Services scripts use that live outside this module. A NULL function makes the matching call report "not
// available here" and return false or zero. spfx_app fills all of them.
typedef struct spfx_script_host {
  void *user;
  bool (*action)(void *user, const char *name, spfx_script_press press);
  float (*axis)(void *user, const char *negative, const char *positive); // -1 to 1
} spfx_script_host;

// ---- Lifetime ----

typedef struct spfx_scripts_desc {
  spfx_allocator allocator; // Zero: the C heap.
  spfx_diag_sink diag;      // No function: stderr.
  spfx_script_host host;
  size_t memory_limit;    // Bytes of script heap in use. 0: 64 MiB. See below.
  uint32_t step_limit;    // Longest a single callback may run, in VM safepoints. 0: 10,000,000.
  uint32_t time_limit_ms; // Wall-clock backstop for the same. 0: 1000.
  uint32_t gc_budget_us;  // Garbage collection per frame. 0: 1000.
  uint64_t seed;          // For math.random. The same seed and input give the same run. 0: 1.
} spfx_scripts_desc;

// Two numbers bound the script heap. A script that still uses more than memory_limit after its garbage was
// collected is stopped with an error. Until it can be collected, garbage may take the heap beyond that, but
// never beyond twice memory_limit (128 MiB by default): the allocator refuses it, whatever a script does.

// Scripts run on the stack of the thread that calls these functions, which should have 512 KB left. Scripts
// that call themselves, or each other through functions of the program, are stopped with an error before that
// is used up. What the program's own functions take in between counts as well.

// Makes the VM, installs the sandbox and binds every type and function of the world's registry. NULL desc
// means all defaults. NULL, with a diagnostic, if memory runs out. The world must outlive the result.
SPFX_API spfx_scripts *spfx_scripts_create(spfx_world *world, const spfx_scripts_desc *desc);

// Drops every sequence and frees the VM. Components and their values stay in the world. NULL is
// ignored.
SPFX_API void spfx_scripts_destroy(spfx_scripts *scripts);

// ---- Modules ----

typedef struct spfx_script_report {
  bool ok;                        // False: nothing changed and the old code keeps running.
  uint32_t modules;               // Modules run.
  uint32_t instances;             // Attached scripts that now use the new code.
  uint32_t fields_added;          // Took their default.
  uint32_t fields_removed;        // Values dropped.
  uint32_t fields_reset;          // Changed type and could not be converted.
  uint32_t defaults_applied;      // Values still equal to an old default that took the new one.
  uint32_t sequences_on_old_code; // Keep running the previous version until they end or restart.
} spfx_script_report;

// Loads new modules and replaces changed ones as one transaction: every top level must run before anything
// is switched. Declares a component type per script, so load before instantiating scenes that use them.
// The bytes are copied. report may be NULL. Call between ticks. False, changing nothing, on any failure.
SPFX_API bool spfx_scripts_load(spfx_scripts *scripts, const spfx_bytes *payloads, size_t count,
                                spfx_script_report *report);

// The component type of a loaded script or sheet, for spfx_add, spfx_has, spfx_next and spfx_remove. Zero if
// none is loaded with this id.
SPFX_API spfx_type spfx_scripts_type(const spfx_scripts *scripts, spfx_id script);

// Cancels the sequences of every instance of a script and runs `start` again on the next tick.
// Field values stay. Returns the number of instances. Use it when a reload left old sequences running.
SPFX_API uint32_t spfx_scripts_restart(spfx_scripts *scripts, spfx_id script);

// Switches a script back on after it was stopped for running too long. If that happened in `start`, it runs
// again on those entities. Saving its file does the same.
SPFX_API void spfx_scripts_resume(spfx_scripts *scripts, spfx_id script);

// ---- Fields and calls ----

// A value crossing between C and Luau. SPFX_KIND_NONE is nil. Numbers of every kind arrive as F64.
typedef struct spfx_script_value {
  spfx_kind kind;
  union {
    bool boolean;
    double number;
    spfx_vec3 vector;
    spfx_color color;
    spfx_entity entity;
    spfx_id asset;
    spfx_str string; // STRING, and ENUM by value name. Valid until the next call into this module.
  } as;
} spfx_script_value;

// Reads a declared field of a script on an entity. False, without a diagnostic, if the entity does not have
// the script or the script has no such field.
SPFX_API bool spfx_script_get(spfx_scripts *scripts, spfx_entity entity, spfx_id script, const char *field,
                              spfx_script_value *out);

// Writes a declared field, attributed to the current spfx_author. False, reported, if the entity lacks the
// script, the field is unknown or the value has the wrong kind.
SPFX_API bool spfx_script_set(spfx_scripts *scripts, spfx_entity entity, spfx_id script, const char *field,
                              const spfx_script_value *value);

// Calls `function Name.method(self, ...)` of a script on an entity, with at most 8 arguments. It runs at
// once; if it waits, it carries on as a sequence and result is nil. result may be NULL. False if there is no
// such method or it raised an error, which is reported. An entity made during a tick may be called at once;
// its `tick` begins with the next one.
SPFX_API bool spfx_script_call(spfx_scripts *scripts, spfx_entity entity, spfx_id script, const char *method,
                               const spfx_script_value *args, size_t count, spfx_script_value *result);

// ---- Schedule: spfx_app calls these ----

// Runs one tick: `start` of new instances, sequences that are due, `tick` of sheets then scripts.
// dt is the fixed tick length in seconds.
SPFX_API void spfx_scripts_tick(spfx_scripts *scripts, float dt);

// Runs `frame` callbacks, then collects garbage within gc_budget_us. `frame` is for how things look. It may
// write plain values, such as a position or a field, but not despawn, teleport, add or remove components,
// switch entities on or off, start sequences, or call engine functions that return nothing. Replays stay
// exact only if ticks never read what `frame` wrote, because the number of frames differs between runs.
SPFX_API void spfx_scripts_frame(spfx_scripts *scripts, float dt);

// ---- Inspection ----

typedef struct spfx_scripts_stats {
  size_t heap_bytes, heap_peak_bytes;
  uint32_t modules, modules_stopped; // Stopped: over a limit and not yet saved again or resumed.
  uint32_t instances, sequences;
  uint32_t tick_us, frame_us, gc_us; // Last tick and frame.
  uint32_t gc_over_budget;           // Frames since creation that had to collect beyond the budget.
} spfx_scripts_stats;

// Fills out with current figures. Never allocates.
SPFX_API void spfx_scripts_get_stats(const spfx_scripts *scripts, spfx_scripts_stats *out);

#ifdef __cplusplus
}
#endif
#endif
