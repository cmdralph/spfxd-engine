# World, schema and cooked data

> The whole design. The headers declare only what is built so far.

The world module holds the running game: entities, their tree and transforms, components, events, what changed,
who changed it, and the binary form of scenes, prefabs and saves. The schema format and its generator are part
of it because every other module learns its types from them.

Files: `include/spfx/{world,reflect,cooked,meta}.h`, generated `include/spfx/<name>.h`, `src/world/`,
`schema/*.toml`, `tools/schemagen/`. The module uses `base` only, sits below `assets`, and never loads a file.

Numbers marked (est.) are estimates that have not been measured; section 21 names the benchmark for each.

## 1. The model

1. **Entity**: a handle. It always has a transform and a place in the tree, and may have a name.
2. **Component**: plain data described by a type. Tags, engine, project and script types are one thing.
3. **Write**: every change goes through `edit`, `add` or a helper built on them. That one choke point feeds
   drawing, physics, networking, snapshots and "What changed this?".
4. **Flush**: the only moment memory moves. It happens at the end of a tick and of a frame.
5. **Event**: a small message about an entity, delivered at one point in the tick.

There are no query objects, command buffers, system registration or lifecycle callbacks.

## 2. Handles, identifiers and limits

`spfx_entity` (declared in `base.h`) is a `uint64_t`: bits 0-23 slot + 1, bits 24-31 world serial, bits 32-63
generation. Zero is none. The serial comes from the registry's counter (1-255, repeating), so a handle used on
the wrong world is caught without a global. A slot whose generation would wrap is retired (`bas_slots`).

`spfx_type` is a small integer, not a generational handle: 1-127 engine types (fixed ids in the schema),
128-1023 project types (numbered by the generator in name order), 1024-4095 tags and script types (given at
run time). Ids are never written to a file; files and cooked data name types.

`spfx_id` (from `base.h`) is the permanent name of an entity for saves, editing and networking. Zero is none.
Entities made by code have none unless given one; entities from cooked data keep theirs. Giving an id that
is taken is reported, and the entity gets none.

| Limit | Value |
|---|---|
| entities | 16,777,214 (memory runs out first) |
| types | 4,096 |
| component size | 4,096 bytes |
| tree depth | 256 |
| tags in a spawn description | 4 |
| queued events per tick | 65,536 |

## 3. Storage

**Entities** are pages of 1,024 indexed by slot: a record (tree links, flags, name, stable id, the list of its
component types) and a pose (local transform, previous pose, world and drawn matrices). About 300 B per entity
(est.): 50,000 entities take 15 MB, 100,000 take 30 MB.

**Components**: one sparse set per type per world. The sparse index maps slot to row in pages of 1,024. Rows
live in pages that never move: 8, 16, 32, 64, 128 rows, then 256 each, so a script type used by one entity
costs 8 rows, not 256. Each page holds the data, the owning entity per row, a skip flag per row and change
stamps. Tags have no data.

Transforms are not a pool. They are indexed by slot, so "a component and its transform" costs no lookup.

Why sparse sets: behaviors, sheets and scripts add and remove components constantly. Archetype storage
(Unity Entities, Bevy's default) moves all of an entity's data on each change and forbids doing it during a
loop. The price here is one lookup per extra component in a join.

Component structs hold no pointers, have explicit zeroed padding and are the same bytes on arm64, x86-64 and
wasm32. Variable-sized data (tiles, curves, lists) is an asset, never a component.

## 4. Structural change and iteration

Spawning, despawning, adding and removing are allowed at any time, including inside loops and handlers.

| During a loop or callback | Effect |
|---|---|
| despawn | not alive at once; loops skip it; handlers can still read it; freed at the flush |
| remove | absent at once; the row is skipped; freed at the flush |
| spawn, add | usable at once; a loop already running does not visit the new row |
| remove, then add the same type | the same row, reset to defaults plus the new value; a loop already running passes over it |
| spawn after despawn | a new slot; slots are reused only after a flush |
| ending a tick or frame inside a loop | programming error: asserts in development, ends the loop in release |
| destroying the world in a handler, or a registry before its worlds | programming error: asserts in development, is reported and ignored in release |

**Pointer rule: a component pointer is valid until your callback returns.** Nothing moves before that. Kept
longer, it may point at another entity's row.

```c
for (spfx_row c = {0}; spfx_next(w, coin, &c);)          { ... c.entity ... }   // any type or tag
for (game_patrol_row r = {0}; game_patrol_next(w, &r);)  { ... r.patrol->speed ... }
```

The cursor is a zero-initialised stack struct: no cleanup, no allocation, nesting is fine. A join calls `get`
inside the loop (iterate the rarer type). Loops over thousands use `spfx_page`, which gives contiguous
arrays. Switched-off entities are skipped (`row.include_off` visits them). Order is storage
order: the same history gives the same order, but it means nothing. Anything that needs order, such as 2D
drawing, sorts by its own keys and breaks ties with `spfx_tree_order`.

`spfx_components` lists what an entity has (the inspector and copy-as-text need it).

## 5. Reading and writing

* `get` returns `const *`, or NULL if the entity lacks the component or is gone. It never reports, so it is
  the "does it have one" test. The compiler rejects writes through it.
* `edit` returns a writable pointer and marks the row changed. `add` makes the component hold a value.
  **Neither returns NULL.** On a mistake they report once and return a zeroed scratch block, so
  `spfx_sprite_edit(w, gone)->frame = 2;` cannot crash.
* `add` with a value sets it, adding the component if needed. `add` with NULL adds defaults if missing and
  otherwise changes nothing.

**Zero means default, in exactly one place**: a C value passed to `add`. A field left zero whose schema default
is not zero gets the default (an all-zero colour becomes white). The generator only allows such a default where
zero is not a value anyone would ask for (section 11). Loading, reflection writes and `edit` store what they
are given.

**Dead and zero handles.** Reads that test for existence are silent: `alive`, `has`, `get`, `find`, `parent`,
`name`, `distance` (infinity). Writes are reported, as is `world_position`, whose zero answer would look real.
Despawning a dead handle is silent, because two bullets hitting one enemy is normal.

Reports are diagnostics, never asserts: a beginner's bug must not end the editor's Play session. Each
(code, file, line) is delivered once; where no line is known, as in release builds and for calls that take
none, it is each (code, message). In development builds the world remembers recent despawns:

> coins.c:31 wrote to the sprite of "Coin", which coins.c:36 despawned. Check spfx_alive first.

The C site arrives through `SPFX_SITE` as `spfx_diag.path` and `line`. A script or sheet sets an author
(section 10) that replaces the C site, so its errors jump to the script line or sheet row.

## 6. Tree and transforms

Position, **rotation in degrees** and scale, relative to the parent; right-handed, +Y up, -Z forward.
Rotation turns around Y, then X, then Z (`spfx_quat_from_euler`). What you write is what you read back: there
is no flipping of angles, and 2D is `position.x`, `position.y` and `rotation.z`.

The world matrix is parent x translate x rotate x scale. Writing a transform marks the entity dirty. The flush
walks only dirty subtrees, parents first and without recursion, so cost follows what moved and a still level
costs nothing. Reading a world value through a dirty chain composes it on the spot, so reads are never stale.
Independent subtrees can be split across jobs; with zero threads the same code runs inline.

* **Reparenting** keeps the world pose by default. Shear (non-uniform scale under rotation) cannot be held in
  position, rotation and scale; it is approximated. Either way the entity is shown under its new parent at once.
* **Physics poses** (`spfx_set_world_pose`) keep the exact rotation and fill in the matching angles. The exact
  rotation stays until someone writes different angles.
* Reads here follow `get`: nothing for a dead entity, except inside a handler (section 8).
* **Non-finite values** never reach a matrix. The entity keeps its last good one and a diagnostic names the
  entity and the line that last wrote it.
* **Switched off** (`spfx_set_active`) applies to the subtree: loops, drawing, physics and scripts skip it.

## 7. Tick, frame and interpolation

`app` owns the schedule. The world only marks its boundaries.

```
tick:  tick_begin -> app tick (C) -> behaviors -> sheets -> scripts -> physics step and write-back
       -> tick_end { deliver events; flush }
frame: frame_begin(alpha) -> app frame -> behaviors' frame -> frame_sync -> render -> frame_end { flush }
```

The flush frees removed rows and slots, compacts pools (swap with last), updates world matrices, runs the
development write check and settles authorship.

Drawing sits between the last two ticks. `tick_begin` remembers where moved entities were. `frame_sync` blends
position and scale linearly and rotation along the shortest arc, **in local space**, then composes, so spinning
things do not shrink and children follow their parent's arc. Only entities that moved are recomposed.

* Spawned and teleported entities do not slide: previous equals current.
* **A write during a frame shows exactly as written**, per channel: squashing a sprite's scale in `frame` does
  not stop its position being smoothed. A follow camera uses `spfx_render_position(target)`.
* A rotation of more than 180 degrees in one tick (30 turns a second) is blended the short way.
* Any write outside a tick (`start`, input handlers, frames, the editor) is shown as written, never smoothed.

## 8. Events

An event is a schema struct whose first member is the entity it is about. `X_send` queues a copy; `X_on`
subscribes to one entity or, with a zero handle, to all.

* **Delivery happens once, in `tick_end`**, in send order, to subscribers in subscription order. Which script
  or behavior ran first does not matter: everyone hears at the end of the tick.
* Events sent by handlers are delivered in the same pass, up to 8 waves; the rest wait for the next tick and a
  diagnostic names the event.
* Events sent outside a tick (in `start` or `frame`) are delivered at the end of the next tick.
* An event nobody subscribes to is dropped at once, so an editor that never ticks does not collect them.
* Handlers may spawn, despawn, add, remove, send, subscribe and unsubscribe. A new subscription first hears
  events sent after it was made.
* **Inside a handler, a despawned entity can still be read**, so "when a coin is collected, add its value"
  works whoever despawned it. It is not alive and writes to it are reported. For that, a flush does not
  reclaim an entity that a still-queued event is about. Its world position is the one it had at that flush.
* `despawned` is sent for every despawned entity, parent first (not by `spfx_world_clear`).
* Subscribing the same function and user twice gives the same subscription, so subscribing inside `tick` does
  not pile up handlers. Finding an event's subscribers costs the same with ten thousand as with ten.
* A subscription ends by itself when its entity is reclaimed. Subscriptions are not saved or snapshotted.
  `spfx_off_all` drops all of them before C code is unloaded.

The script module turns events into `self:on_x(e)`; compiled sheets are Luau, so they hear the same way.

## 9. Change tracking

Every write stamps its row and page with the world's change epoch; transforms are stamped when the world matrix
changes. A reader (render, physics, audio, networking, the editor) keeps one zero-initialised
`spfx_change_cursor` per type. `spfx_changes_next` returns rows written since the reader's last pass and
removals from a per-type log. Switching entities off or on stamps their rows. There is nothing to register or
clear, any number of readers can follow, and a page whose newest stamp is old is skipped with one compare.

The removal log grows to 65,536 entries per type. A reader that falls behind gets `RESET`, forgets what it
knew, and receives everything again. Physics calls `spfx_changes_skip` after writing bodies back, so it never
reacts to its own writes. A flush restarts a pass that was in progress.

## 10. "What changed this?" and write checks

With `record_authors`, `edit` keeps a copy of the row and the author. At the next write to the same row, or at
the flush, the copy is compared field by field using the reflection offsets and each changed field is credited.
So C assigns struct members directly and still gets per-field history; there is never more than one pending
copy per row. Helpers (`spfx_move`, `add`, `remove`, `set_parent`) credit their field directly.

The last two different writers of each field are kept, with the tick. That answers the usual question:
"position is written by physics and by player.luau:12 every tick".

Authors are the C file and line, or what `spfx_author_begin` set: script line, sheet row, behavior, physics,
animation, load, network, editor. Cost (est.): 50,000 writes of 36 B, about 1 ms per tick in development.
Not seen: writing the value already there, and writes through a kept pointer.

**Write check** (development builds of the engine, on unless `skip_write_checks`): a copy of every component is
compared at each flush against rows not written through `edit`. A difference is reported with the type and
entity: "Something wrote to the sprite of 'Coin' through a pointer kept from earlier."

## 11. Schema files and the generator

One TOML format describes engine, project and, at run time, script types. See `schema/`. Field order is struct order (tomlc17 appends table keys in file order).

```toml
energy = { type = "f32", default = 1, range = [0.001, 100], was = ["intensity"], net = "smooth" }
```

| Key | Meaning |
|---|---|
| `type` | `bool i32 u32 f32 f64 vec2 vec3 color rect string entity asset<kind>`, or an enum or flags name |
| `default` | see the rules below |
| `count`, `max` | fixed array length; string capacity including the NUL |
| `was` | earlier names, on fields, enum values and components |
| `net` | `true`, or `"smooth"` if clients blend it |
| `save` | `false` leaves it out of saves (default: saved) |
| `transient`, `hidden` | run time only; not in the inspector |
| `doc`, `label`, `unit`, `range`, `step` | tooltip and reference, name shown, unit, editor limits |
| `says` | a sentence with the value in it, such as "Jumps {} high", for views that explain a thing in words |
| `sheet` | event-sheet phrase; a field gets set, add, compare and changed blocks from it |

`[enum.x]` and `[flags.x]` list named values. `[event.x]` has `doc`, `sheet` and fields after the implicit
`entity`. `[function.x]` names a C function with `params`, `returns` and a phrase: no return makes an action,
`bool` a condition, anything else an expression. `intrinsic` marks the transform, `base` the script fields.

**Rules the generator enforces**, each error naming file, line and column:

* Unknown keys are errors with the nearest known key suggested.
* Names match `[a-z][a-z0-9_]*`, are not C or Luau keywords or reserved (`entity`, `row`), and no two produce
  the same C identifier.
* `was` never lists a name in use.
* Defaults: an enum's first value and no flags are the defaults (no `default` key). A bool cannot default to
  true (so fields are `hidden` and `disabled`, not `visible` and `enabled`). A number may have a non-zero
  default only if `range` excludes zero. Vectors, colours and rectangles may; all zero then means default.
* Engine types declare ids below 128. Project types declare none.
* Project schemas are hostile input. Names are checked by the rule above; all other text is escaped in string
  literals, and control characters and backslashes are removed from comments, so a newline or a trailing `\` in
  `doc` cannot turn into code or swallow the next field. The generator is fuzzed once it reads project files.

**Outputs per schema file:** `<name>.h` (public struct, enums, static inline `add has get edit remove next`,
`send on`, size and offset asserts), `<name>_reflect.c` (ships: names, kinds, offsets, flags, `was`, defaults,
function trampolines) and `<name>_meta.c` (tools only: labels, tooltips, units, ranges, phrases). The wrappers
are casts over one generic core, so forty types add little code to a game. `include/spfx/sprite.h` is the exact
output for `schema/sprite.toml`.

Script bindings, `.d.luau` definitions, sheet blocks, the inspector and reference docs are built from the
reflection and meta tables at run time or by tools, not generated per type: script and C-module types only
exist at run time, so one path serves all. Engine outputs are committed, so cross builds need no host step; a
test regenerates them and compares. A project build runs `spfx_schemagen` over its `schema/*.toml`.

## 12. Types at run time

A **registry** holds type descriptions and is shared by worlds (the editor's edit and play worlds).
`spfx_registry_add` registers a schema as a unit (C modules); `spfx_registry_declare` registers one type and
computes its layout (tags, scripts). Everything is copied, so code may be unloaded. Project ids may differ
between two builds of a module: types and events are matched by name and re-keyed, and subscriptions and
queued events move with their event. An event whose id is taken by one of another name ends, with its
subscriptions. A schema cannot replace an engine type, event or function with something else.

**Script types.** Fields a script declares become a component type, one per script file, so one entity can
carry many scripts. Kinds come from the values: number is `f64`, boolean, vector is `vec3`, string (128 bytes
unless a size is declared), entity, asset. The type is named `script:<asset id>`, not after the file: renaming
or moving a script never loses data. Declared fields live in world columns, so there is one copy, and the
inspector, saves, networking, snapshots and authorship work with no special case. Fields a script does not
declare stay in its own Luau table and are not saved.

**Changing a layout** (reload) converts every attached world at once by the rules of section 16. Surviving
values stay, new fields take defaults, handles and subscriptions remain, rows are stamped, and prefabs rebind.
It is refused while any attached world is inside a tick or frame; adding a new type is always allowed. Queued
events of a changed type are dropped. A changed default, `was` or transient flag, or a new type with `was` or
that takes a name listed in one, also makes prefabs rebind; it changes no data in a world, so it is not refused
inside a tick. A reload that fails to compile registers nothing and the old code keeps running.

## 13. Strings, names and references

* `string`: inline `char[max]`, always NUL-terminated, so `snprintf` works and nothing is freed. When the
  engine writes one (load, conversion, reflection) it cuts at a UTF-8 boundary and warns. Long text is a
  localization key or an asset.
* Entity names: stored once per world with a use count, so spawning `bullet_1..n` does not leak. `/` is not
  allowed. `spfx_find` is for wiring things up, not for every tick.
* There is no identifier "name" type: tags group entities, enums and flags name choices.
* Asset references: typed wrappers around `spfx_id` (`spfx_image_ref` and so on). The world never loads them.
* Entity references: handles in memory. Cooked scenes store the entity's index in the blob; saves store its
  `spfx_id`. A missing target becomes zero with a warning.

## 14. Cooked format

One little-endian format for scenes, prefabs and saves. It describes its own layouts, so old data loads into
new code. Every value is read with `memcpy`; no pointer into the input is ever cast.

```
header (32 bytes)   "SPFC", u16 format = 1, u16 kind (1 scene or prefab, 2 save), u32 total size,
                    u32 section count, u64 blob id (the asset; for a save, the scene it patches), u64 zero
section table       { u32 tag, u32 offset, u32 size, u32 count } each
STRS                UTF-8, each string NUL-terminated; offset 0 is ""
TYPE  (24 bytes)    name, version, row size, first field, field count, zero
FLDS  (24 bytes)    name, u8 kind, u8 zero, u16 count, offset, size, first value, value count
VALS  (8 bytes)     name, value                                  (enum and flags values)
ENTS  (56 bytes)    parent index + 1, name, u64 stable id, position, rotation, scale, flags (1: off)
COMP                per type: u32 type, u32 rows, u32 entity[rows] ascending, rows x row size, pad to 4
TOMB  (16 bytes)    saves: u64 stable id, type name (0: the whole entity), zero
```

Names are offsets into `STRS`. Entities are in tree order, so a parent's index is below its child's. The writer
(`spfx_cook`) is the only one: tools build a scratch world from documents and cook it. It sorts types by name,
stores each string once, writes transient fields and padding as zero, and gives equal bytes for equal state.
Events, subscriptions and history are not cooked.

## 15. Safe loading

All input is hostile. Loading is check, convert, then commit; a failed load changes nothing.

* Magic, format and total size match. At most 8 sections, each known tag at most once, inside the file, after
  the table, not overlapping. A newer format or an unknown tag rejects with "made by a newer version".
* Offsets and `count x size` are computed in 64 bits and checked against the section before any allocation.
* Strings start inside `STRS`, are terminated and valid UTF-8. Type names and each type's field names are
  unique. Kinds are known, sizes match kinds, fields lie inside the row.
* Type indices are in range. Entity indices in a column strictly ascend (so no duplicates) and are below the
  entity count. Parent index is below the entity's own (so no cycles). Depth is at most 256. Stable ids are
  unique.
* Limits: 256 MiB per blob, 1,048,576 entities, 4,096 types, 256 fields per type, 4,096 bytes per row, 256
  values per field, and 512 MiB of component data after conversion (a small blob must not be able to ask for
  gigabytes through large new types).
* Bools are 0 or 1 (any other byte in a C `bool` is undefined behaviour), enum values are declared, unknown
  flag bits are dropped, floats are finite, inline strings are cut to terminated valid UTF-8 and padding is
  zeroed. These apply even when the layouts match and rows are copied whole.

**Damaged structure rejects the whole blob. A bad value takes the default** with a diagnostic naming the
entity and field. The fuzz target runs load, instantiate, cook and load again, and compares.

## 16. Schema evolution

Fields are matched by name. One converter serves cooked data, saves and hot reload; tools apply the same names
to project files.

| Change | Result |
|---|---|
| field added | default |
| field removed | dropped; in project files kept until the upgrade command removes it, with a report |
| field or component renamed | `was` |
| enum or flags value renamed, reordered | matched by name, using `was` on the value |
| enum value removed or unknown | default, diagnostic |
| number or bool retyped | converted; out of range clamps, with a diagnostic |
| number or bool to string | formatted |
| vec2, vec3, colour, rect | shared leading parts kept, the rest default |
| array grown or shrunk | leading elements kept |
| string capacity shrunk | cut at a UTF-8 boundary, diagnostic |
| any other retype | default, diagnostic naming the entity and the old value |
| meaning changed (units, one field into two) | raise `version`, give the type an upgrade function |
| unknown component type | skipped with a diagnostic; the editor keeps the document data |

* A script field renamed without `was` is the common accident: the editor sees one field gone and one of the
  same kind added, and offers the rename, which writes `was`.
* Project files store only values that differ from defaults, so **changing a default is a project format
  change**: the upgrade writes the old default into existing documents.

## 17. Prefabs

`spfx_prefab_load` checks and converts once into current layouts; instantiating is block copies plus entity
reference remapping. The prefab keeps the checked bytes and rebinds if layouts changed since. Nesting and
overrides are resolved by the cooker, so the runtime knows no inheritance. A scene is a prefab.

`spfx_instantiate` reserves everything first, so it creates all or nothing. It returns the first root. The
spawn description overrides that root where it is not zero, and its tags are added. Stable ids: with
`desc.stable_id`, each entity's id is derived from it and the blob's id, so "the same crate" has the same id in
every run. Without, the blob's ids are kept if none is taken; otherwise the instance gets fresh, unused ids,
derived from the blob's id and how often it has been instantiated in this world, so the same start-up code gets
the same ids in every run and a save does not duplicate them. That count is part of a snapshot.
`spfx_prefab_assets` lists what to load first, so nothing pops in (on the web especially).

## 18. Saves

A save is a patch over a scene, not a copy of the world, so updating a level does not strand old saves. The app
instantiates the scene named by the save, then `spfx_save_apply`:

* Every entity with a stable id is written whole (all non-transient fields, parent, name, switched-off
  state). If it exists after the scene loads, only its `save` fields and that state are applied; otherwise it
  is created.
* Despawned entities and removed components with stable ids are recorded and removed again.
* Entities made with `spfx_spawn` and no stable id are not saved (the code that made them makes them again).
  Game state belongs in components, not in a C struct, if it is to be saved.
* Physics velocities must be component fields. Apply is all or nothing; existing handles stay valid.

## 19. Snapshots, frame stepping, replay, rollback

All state is plain data in pages. `spfx_snapshot_take` copies entities, tree, names, components, queued events
and the tick; pages unchanged since `previous` (no write, removal or compaction) are shared, so a history costs
what changed.
Restore copies back, stamps everything, sends readers `RESET` and keeps subscriptions. Handles from the moment
of the snapshot work again; handles created after it are meaningless. It is refused if layouts changed.

* Frame stepping: the editor keeps a ring capped in bytes. 50,000 moving sprites change about 15 MB a tick
  (est.), so the cap matters; still scenery costs nothing.
* Replay: a snapshot plus recorded input, same build and platform only.
* Rollback: a few snapshots and re-simulation; no format change needed.
* **Not captured:** script locals and coroutines, a C program's own structs, random state outside components,
  and physics internals. Box2D has `b2World_GetSnapshot` and `b2World_RestoreFromSnapshot` (experimental; user
  data pointers are cleared). No such pair is in `box3d.h`, which offers recording and a replay player.

## 20. Networking, web and threads

The world knows nothing of the network. The `net` module reads change cursors, compares `net` fields with what
each client last got and owns its own ids, quantisation and interest management.

No threads are needed, no files are touched, nothing uses atomics, cooked offsets are 32-bit and layouts are
identical on wasm32. A world belongs to its thread; `const` functions are safe from jobs while nothing writes
(render). The engine makes no heap allocation in a warmed-up steady tick or frame.

## 21. Budgets and how to prove them

| Claim (est.) | Benchmark |
|---|---|
| move 50,000 entities: writes 0.5 ms, world matrices 0.5 ms; blend per frame 0.5 ms | `bench_move50k` |
| 10,000 scripted units: the world's share under 0.3 ms | `bench_move50k` at 10k |
| 10,000 units, 5 field reads or writes each from Luau: 1 to 3 ms in bindings alone | `bench_script10k` |
| development authorship under 2 ms at 50,000 writes; write check under 1 ms | `bench_move50k`, dev |
| instantiate a 100-entity prefab under 20 us | `bench_spawn` |
| steady tick with spawn and despawn churn: 0 allocations | counting allocator test |
| module code and tables under 150 KB; empty world under 100 KB of heap | link map, allocator |

Measure in release on the fanless M5 MacBook Air under sustained load. Other programs change times but hardly
change cycles, so `bench_move50k` decides by the cycles of its rounds on fast cores.

Moving is cheap because most entities that move only change place. The turning part of a world matrix is kept
until its rotation, its scale or its parent's turning part changes; the drawn matrix is a place beside it unless
something turns; and the first write of a tick makes no call. All of it gives bit for bit what remaking every
matrix gives, which `tests/world/test_moving.c` proves on random trees. An entity that turns costs about five
times as much, because its sines, cosines and square roots are worked out anew.

If `bench_move50k` misses again, the next remedy is a batch move over a page, then the job system, and not a
different storage model.

The script number is the tight one: the budget is 2 ms for 10,000 scripted units and their own logic already
measured about that on a slower core. `script` must build `bench_script10k` before fixing its binding design.
If columns-only is too slow, the remedy is a per-type mirror in Luau tables with sync hooks; it is not built
until the measurement asks, because two copies of one value is a bug class.

## 22. Failure behaviour

| Case | Behaviour |
|---|---|
| dead, zero or other-world handle | section 5 |
| missing component on `edit` | reported once, scratch block |
| `add` or `edit` of an unknown type | reported, scratch block |
| parent cycle, tree too deep | refused, returns false |
| NaN or infinite transform | last good matrix kept, reported |
| event ping-pong | cut after 8 waves, named |
| event queue full | further events dropped, reported |
| too many types (tags made from data) | zero returned, diagnostic names the line |
| layout change mid-tick | refused |
| damaged cooked data | rejected whole, nothing changed |
| out of memory | the program ends with a message (`base` rule) |
| pointer kept across callbacks | write check reports writes; stale reads cannot be detected |

## 23. Against Godot and Unity

From general knowledge and a quick look at their docs; the phase-end comparisons must confirm them.

| What people feel | Godot and Unity | Here |
|---|---|---|
| "Who keeps moving this?" | print statements and breakpoints | last writers per field, with file and line |
| Destroying in a loop | deferred destroy and dead references; Unity Entities needs command buffers | just works |
| Order between scripts | priority and execution-order settings | events arrive at one point |
| Smooth motion | interpolation is a setting; teleports need a reset call | always on; `teleport` opts out |
| Renaming a script field | value lost, or `FormerlySerializedAs` if you remember | `was`, offered by the editor |
| Renaming a script file | handled by ids in both | same, in saves too |
| Saving | written by hand | marked fields; levels can still be updated |
| Several behaviours on one object | Godot: one script per node | any number |

They remain better at: an object model that tutorials already teach, and (Unity DOTS) parallel iteration.

## 24. Test plan

1. Handles: zero, dead, other world, slot reuse, generation retirement; each reports once, clean under ASan.
2. Every row of the table in section 4, plus randomized spawn, add, remove, despawn and reparent during loops
   checked against a naive model; component pointers stay put across 10,000 adds.
3. `add` and zero defaults for every kind; scratch blocks are zeroed.
4. Transforms against a naive matrix product; keep-world reparent; NaN; 1,000-deep and 300-deep refusal.
5. Interpolation: midpoints, spin, teleport, spawn, per-channel frame writes.
6. Events: order, waves, subscribe and unsubscribe in a handler, reading the despawned, despawn outside a tick.
7. Changes: two readers, write after read, removal, overrun gives RESET, skip.
8. Authorship: two writers of one field, script author, survives module unload, absent when off; write check
   catches a kept pointer.
9. Generator: golden outputs (sprite first), every rule's error with its line.
10. Cooked: round trip byte equality, one old-blob fixture per row of section 16, truncation at every length,
    every hostile case of section 15, libFuzzer target and corpus, failed load leaves the world unchanged.
11. Snapshot, run 100 ticks, restore, run again: identical cooked bytes. Zero and four job threads: identical.
12. A counting allocator sees nothing in a warmed steady tick. The coin game builds without warnings and runs
    headless with scripted input until the score is 10.

## 25. What other modules provide or must do

* Component structs own the plain names (`spfx_sprite`, `spfx_mesh`, `spfx_camera`, `spfx_light`,
  `spfx_label`): `gfx`, `text` and `ui` must name their own types differently (`spfx_gfx_mesh`).
* `base`: what `base.h`, `math.h` and `src/base/base.h` already give. `spfx_mat4` is the public matrix.
* `app`: the schedule of section 7, `spfx_app_world`, `SPFX_GAME`, schema registration for project types,
  `spfx_off_all` then re-subscription when a C module reloads.
* `assets`: ids to resources, asynchronous, placeholders. `input`: `spfx_input_vector`.
* `render`: reads pages and `spfx_render_matrix` after `frame_sync`; orders 2D by layer, order, tree order.
* `physics`: follows changes, writes poses under its author then skips, turns contacts into events.
* `script`: one userdata per entity, cached (a 64-bit handle does not fit light userdata on wasm32); sets the
  author around calls; fields by reflection offsets; declares `script:<asset id>` types.
* `tools`: cooks through a scratch world; keeps unknown fields; offers renames; maps sheet lines; must cope
  with tomlc17's limit of 16,384 entries per table or array when it lays out scene files.

## 26. Open questions

* Script binding cost (section 21) is unmeasured.
* The colour and text fields of `label` belong to the text and render designs.
* Physics must choose how snapshots rebuild Box3D state.
* Headers here have not been compiled. The TOML files parse (a TOML 1.0 parser, not tomlc17).
