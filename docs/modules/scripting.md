# Scripts and event sheets

> The whole design. The headers declare only what is built so far.

Luau scripts and event sheets for the entities of a world. `src/script` runs them; `libspfx_tools` reads,
checks and compiles them. Nothing here has been compiled or measured. `UNVERIFIED` marks what was not
confirmed. Luau facts were read from the pinned 0.751 source.

Files: `include/spfx/{script,script_blob}.h`, `include/spfx/tools/script.h`, `src/script/`, `tools/script/`,
`tools/sheet/`. Examples: `examples/` (generated definitions, scripts, sheets with their Luau).

## 1. Model

1. **A script is a component type.** Its declared fields are the component's fields, stored in the world.
   Attaching a script is adding that component, and the inspector shows it like any other. An entity can carry
   many.
2. **An instance is `self`**: one script on one entity.
3. **A sequence is a function that can wait.** It belongs to one instance and ends with it.
4. **An event is a small message about an entity**, delivered once per tick.
5. **An event sheet is a script written as rows.** It compiles to Luau that a person can read, and from there
   on it is a script: same fields, same runtime, same errors.

There is one Luau VM per world. Worlds share nothing, so the editor's play world cannot leak into its edit
world. C code never sees a `lua_State`.

## 2. A script file

```luau
-- spfx:id 4kdjwbhp1g20
--!strict
local fields = spfx.fields({
    -- How fast you run.                      <- the tooltip
    speed = spfx.range(6, 0, 20, "m/s"),
    jump_sound = spfx.sound("sounds/jump.wav"),
    body = spfx.need.body,                    -- adds a body when attached
})
type Self = typeof(fields)

local Player = { fields = fields }

function Player.tick(self: Self, dt: number)
    self.body.velocity_x = input.axis("move_left", "move_right") * self.speed
end

return Player
```

The module returns a table holding `fields` and callbacks. The field table is separate from the module table:
declaring callbacks on the same table would make strict mode reject `function X.tick` on an intersection type.

### Fields

| Written | Kind in the world | Type of `self.x` |
|---|---|---|
| `6`, `spfx.range(d, min, max, unit?)` | number (f64) | `number` |
| `spfx.int(d, min?, max?)` | whole number (i32); writing a fraction is an error | `number` |
| `true`, `false` | bool | `boolean` |
| `vector.create(..)`, `vector.zero` | vec3 | `vector` |
| `color.rgb(..)`, `color.hex("#..")`, `color.red` | color | `Color` |
| `"text"`, `spfx.text(d, bytes)` | string, 128 bytes unless given | `string` |
| `spfx.choice("idle", "walk")` | enum | `string` |
| `spfx.entity()` | entity, starts as none | `Entity` |
| `spfx.sound/image/prefab(path?)` | asset, by id once cooked | `Sound`, `Image`, `Prefab` |
| `spfx.state(value)` | not a field: kept in Luau, not shown or saved | type of value |
| `spfx.need.<component>` | not a field: the component, added with the script | that component |

Wrappers: `spfx.hidden(v)` (not in the inspector), `spfx.unsaved(v)`, `spfx.synced(v)` (networked),
`spfx.was("old_name", v)` (renamed). Names match `[a-z][a-z0-9_]*`, the schema's rule; `entity`, `run`,
`run_once`, `stop` and names starting `spfx_` are taken. At most 256 fields and 4,096 bytes per script.

The declaration is read from the syntax tree, never by running code, so it must be literal: constants,
`vector`/`color` constructors, markers. Anything else is an error naming the line. The inspector therefore
shows fields of a script whose functions have errors, and attaching in the editor runs nothing.

`self` is a userdata. Reading or writing a declared field goes to the world's column, so there is one copy.
Writing an undeclared name is an error even without type checking: `Player has no field "sped"`.

### Callbacks

| Function | When |
|---|---|
| `start(self)` | once, before any other callback; may wait |
| `tick(self, dt)` | every fixed tick |
| `frame(self, dt)` | every drawn frame; looks only (section 11) |
| `on_<event>(self, event)` | an event about this entity, or a broadcast; may wait |

There is no destroy callback: sequences, tweens and state end with the entity by themselves, and
`on_despawned` (a world event) covers "drop loot when it dies". A module table may set `order = n`; lower
ticks first (default 0). The tools warn about near-miss names (`update`, `on_touhc`) and unannotated `self`.

### Types

`project.d.luau` is generated from the registry's reflection and meta tables plus every script's declaration
(`examples/project.d.luau`). `spfx.fields<F>(F): F & ScriptSelf` types `self`, so a misspelled field is a
compile error (verified for a typed function with `typeof`; the intersection form is UNVERIFIED and is the
first thing to try in the checker). Autocomplete is Luau's `autocomplete` over the same files. Which type
solver (`SolverMode::New` or `Old`) checks these definitions correctly is UNVERIFIED; the new one is the
starting choice. If the intersection fails, `self.entity` and the `run` functions become a declared field
`me = spfx.self` and free functions; nothing else changes.

## 3. Values in Luau

| Value | Luau form | Allocates | Access cost (estimate) |
|---|---|---|---|
| `self` | tagged userdata (entity, type) | once per instance | field 15-30 ns |
| entity | tagged userdata, one per entity, so `==` and table keys work | once | property 20-35 ns |
| component | tagged userdata (entity, type), cached | once | property 20-35 ns |
| vector, position | native `vector` (3 floats) | no | 1-5 ns |
| colour | tagged light userdata, packed 8-bit RGBA | no | channel read ~15 ns |
| asset | tagged light userdata, index into the VM's asset table | no | - |
| Luau tables in `spfx.state` | ordinary | as written | native |

* Full userdata works unchanged on wasm32, where a 64-bit handle does not fit a light userdata.
* A vector cannot be changed in place. Every vector property `p` therefore also has `p_x`, `p_y`, `p_z`
  (`body.velocity_x = 5`); on entities they are `x`, `y`, `z`, and `angle` is `rotation`'s z in degrees.
* Script colours have 8 bits per channel. A component colour above 1 cannot be kept through a script.
* `entity.sprite` is the component or `nil`, so strict mode asks for a check. A `need` field is never nil.
* Where a component is named like something every entity has, such as `position`, `entity.position` is the latter. The
  component is still reachable with `spfx.need`.
* A dead entity is reported once and reads give zero values; writes do nothing (world rules). An unset entity
  field is the none entity: `alive` is false.
* **The none entity counts as true**, as everything but `nil` and `false` does in Luau, and so does a despawned
  one. Write `if self.target.alive then`, never `if self.target then`; the checker warns about the latter, and
  sheets ask it in every condition. What can be `nil` (`find`, `nearest`, `parent`) needs
  `if found and found.alive then` once it was kept over a wait.
* `entity:get("value")` and `entity:set` reach a variable declared by any script or sheet on that entity.
  `script_of(entity, Guard)` returns its instance, typed, or `nil`.

Bindings are one generic implementation over reflection: engine, project, script and C-module types take the
same path, and no Luau binding code is generated. Properties are found by string atom through Luau's direct
userdata access (marked experimental in `lua.h`; the fallback is ordinary `__index`, slower and identical).
Schema functions become globals, or methods when their first parameter is an entity. Those that return a text
or a choice are not offered to scripts or sheets yet, because the reflection says only the kind of a result;
`test_offered` compares what the tools offer with what the runtime binds.

## 4. Sequences, timers and tweens

```luau
self:run_once("flash", function()
    self.sprite.color = color.red
    wait(0.1)
    self.sprite.color = color.white
end)
```

| Call | Meaning |
|---|---|
| `self:run(fn)` | start; runs now up to its first wait (at the depth limit of section 9: at the next tick) |
| `self:run_once(name, fn)` | unless one of that name is running |
| `self:stop(name)` | cancel; a running one ends at its next wait |
| `wait(s)` | at least `s` of game time, rounded up to ticks; `wait()` is one tick |
| `wait_until(fn)` | until `fn()` is true, tested each tick |
| `wait_for.damage()` | until this entity gets the event; returns it |
| `tween:wait()` | until the tween is over for any reason |

* A chain in which each sequence starts the next before its first wait, as dominoes or a row of explosions
  do, may be any length: links past the depth limit go on in the next tick.
* There are no timer objects: a timer is `wait` in a loop, started with `run`.
* Waiting is allowed in `start`, event handlers and sequences. In `tick`, `frame`, at top level or inside a
  coroutine the script made, it is a plain error saying to use `self:run`.
* The owner is the `self` that was used, not the caller: `Guard.alert(script_of(e, Guard), who)` starts a
  sequence that belongs to the guard.
* A sequence of a despawned entity, or of a removed script, is never resumed. Code after
  `self.entity:despawn()` runs until the next wait. A switched-off entity's sequences and tweens pause.
* More than 100 running on one instance warns once: "did you mean run_once?".

`entity:tween(goal, seconds, ease?, loop?)` and `component:tween` take target values
(`{ y = self.entity.y + 2 }`), check them against the type, and run in C. A tween owns its fields until it
ends; a new tween on the same field, or a script write to it, ends it. So the last command wins.

## 5. Events and other scripts

Events are the schema's (`[event.damage]` in the project schema, plus the engine's `touch`, `despawned`...).
`send.damage(target, { amount = 1 })` sends about one entity; `broadcast.damage(..)` to every handler. A dead
target is reported and nothing is sent, so a lost reference never turns into a broadcast. The world delivers
events at the end of the tick, in send order, in up to 8 waves. The script module hears each type once and
calls `on_damage` on the target's scripts in run order. Handlers run on pooled coroutines. Dead or
switched-off targets are skipped, except by `on_despawned`, so two players cannot both collect one coin.

Direct calls go through `require` and `script_of` (`examples/scripts/spawner.luau`).

## 6. Modules

`require` takes a literal string, `./x`, `../x` or `@game/x`, resolved by the tools and recorded in the blob;
the runtime never looks for files. A module runs once per VM and returns a table. Cycles are reported with
the chain. Top-level code may not touch the world (spawn, find, send): it runs before the scene exists.

## 7. Instances and the tick

Each script or sheet file is a component type named `script:<asset id>`, so renaming the file loses nothing.
Instances are that type's rows. A transient column `spfx_started` marks whether `start` has run, so removing
and re-adding a script, or loading a save, runs it again with the loaded values already in place.

`spfx_scripts_tick`, between the C tick and physics:

1. Walk each script type's pages; note new, moved and gone rows. Drop what belonged to gone ones.
2. `start` for new instances (add `need` components first).
3. Resume due sequences in (wake tick, creation serial) order; test `wait_until`.
4. `tick`: sheets, then scripts; each by `order`, then script id; instances in storage order.
5. Step tweens.

Rows added during a callback are visited next tick. Despawned, removed and switched-off rows are skipped at
once: the dispatcher reads the world's skip byte through `self`.

**One entry into Luau per script, not per instance.** A dispatcher of a few lines, compiled ahead and shipped
as bytes, loops over the selves and writes its index into a buffer. After an error C reads the index, reports,
resets the thread and continues at the next instance.

**Budget: 10,000 units in 2 ms.** Estimated per unit: dispatch 25 ns, four to six property accesses at
20-30 ns, so 1.0-2.1 ms. That is tight, and `bench_script10k` is built and measured on the fanless M5 before
anything is layered on the bindings. If it misses, in order: cache the field slot per instruction
(`cachedslot`), direct field getters for the fixed entity properties, and last a per-type mirror of fields in
Luau tables synced at the start and end of the tick. The script surface is the same in all three; the mirror
is two copies of one value and is built only if the numbers force it. Scripts over 8 ms in a tick are named
in a warning at most once a second.

## 8. Hot reload

Saving a script reaches the running game in under 100 ms: 30 ms settle, compile, then one transaction between
ticks. Type checking runs afterwards and never blocks. In order:

1. Run the new module and every module that requires it in fresh tables. Any error: nothing changes.
2. Re-declare the component type; the world converts rows by field name (world design, section 16).
3. Fields still equal to their old default take the new default (what people mean by editing `speed = 6`; a
   value the game had changed back to the old default follows too).
4. Swap the callback tables. `self` objects, state tables, event handlers and tweens stay.

| Change | Result |
|---|---|
| function body, new function | effective at once |
| field added, removed | default; dropped |
| default changed | instances that had not overridden it follow |
| field renamed with `spfx.was` | value kept; without it, old dropped and new defaulted, and said so |
| field retyped | converted where the world can, else default, naming the entity |
| `need` added | components added |
| `start` edited | not re-run; said. Where a limit had stopped it, it runs again |
| a sequence already running | **keeps running the old code** until it ends; the report counts them |
| module-level `local` changed by the game | **reset**; the message names it |
| `spfx.state` | kept |
| syntax error, top-level error, bad declaration | old code keeps running; error shown |

Luau cannot move a suspended function onto new code, so the engine says so plainly and offers Restart
(`spfx_scripts_restart`: cancel that script's sequences and tweens, run `start` again). A script stopped by a
limit starts again on the next successful save. Compiled sheets avoid endless sequences (section 12.7), so
they reload completely.

## 9. Sandbox, limits, memory

**Libraries:** `base`, `coroutine`, `table`, `string`, `math`, `bit32`, `utf8`, `buffer`, `vector`. Removed:
`getfenv`, `setfenv`, `newproxy`, `gcinfo`, `collectgarbage`, `math.randomseed`. Replaced: `math.random`
(seeded from `spfx_scripts_desc.seed`; a second stream in `frame`), `print` (a note with the entity),
`require`. `luaL_sandbox` freezes globals and each module gets its own environment. Userdata metatables are
locked. No file, process, network or clock access exists to remove.

**Time.** A script runs at most `step_limit` VM safepoints (loop back-edges and calls, default 10 million) per
callback per instance, counted by the interrupt, so the same run stops at the same place on every machine.
A wall clock (1 s) backs it up. Once tripped, every later safepoint raises again, so `pcall` cannot swallow
it. The whole script is then stopped (all instances) with a message naming the line, until saved or resumed.
Also, after 100 failures of one callback in one tick the rest of that batch is skipped. Gap: library calls
such as `string.rep`, `table.concat` or `table.sort` with the default order have no safepoint; they are
bounded only by the memory limit.

**Stack.** Scripts run on the stack of the program's own thread, which may be only 1 MB (Windows). At most 32
entries (`spfx_script_call`, `start`, `self:run`) lie inside one another, the same number in every build. A
`self:run` or `self:run_once` beyond that begins at the start of the next tick, as if it had waited, so an
honest chain goes on and a chain without end costs a bounded piece of every tick instead of an error.
`start` and `spfx_script_call` are refused, because their result is needed at once. A chain that branches
(each link starting two) grows until script memory is full; the script is then stopped, the links that wait
are dropped, and the error says that chains of `self:run` filled the memory.
Behind that, every safepoint compares the stack with where the outermost entry began and raises beyond 128 KB;
this also catches coroutines, from which Luau's own limit of 200 counts anew. 512 KB are enough for
everything. The parser, the compiler and the type checker need more for deeply nested code, so the tools run
them on a thread of their own (`tools/script/deep.c`).

**Memory.** Our own allocator, pooling Luau's 16 KiB and 32 KiB pages, with a limit (64 MiB) on what is in
use. Nothing can be collected inside an allocation, so one that passes the limit is granted and everything is
collected at the next safepoint. What is still over the limit then is a Luau error naming the script that holds
most (memory categories per module). Twice the limit (128 MiB) is a hard wall in the allocator, which also
counts pages kept for reuse and both copies of a block that grows.

**Collection.** Automatic collection is off. After each frame it is stepped for at most 1 ms; a cycle starts
when the heap is 1.5 times its size after the last one (at least 4 MiB). If scripts allocate faster than
that can follow and the heap passes 75% of the limit, automatic collection is switched back on until a cycle
completes, and a warning names the script. The atomic phase cannot be split; its cost is UNVERIFIED.

**Trust.** Luau does not check bytecode. The runtime therefore loads script blobs only from the cooker in the
same process or the game's own pack, which is trusted exactly as far as the executable beside it. A project
never supplies bytecode. Packs from third parties (mods) may not contain scripts.

**C code.** The rules for bindings under `longjmp` are in `src/script/script.h`; the tests fail every
allocation in turn under ASan.

## 10. Errors and "What changed this?"

One `spfx_diag` per error: code, a plain sentence, a hint, script path and line or sheet row and block, and
the entity. Then one `SPFX_NOTE` per caller. Common Luau messages are translated:

| Luau | Shown |
|---|---|
| attempt to index nil with 'position' | You used `.position` on something that is nothing (nil). Check it first: `if target then` |
| attempt to perform arithmetic (add) on nil and number | You added a number to nothing (nil). |
| attempt to call a nil value | You called something that is not a function: it is nil. Check the spelling. |

Unknown messages pass through unchanged. For a sheet, the message starts with the row as a sentence (kept in
development payloads). Repeats of one error are counted and summed once a second. Error values are read
without calling script code.

**Authorship** is the world's: every write goes through `spfx_edit`, so field history covers script fields
like any other. The module only says who is writing (`spfx_author_begin` with script path and line, or sheet
row), per callback batch always and per write when `record_lines` is set (`lua_getinfo`, development only).
Writes to `spfx.state` tables are not recorded.

## 11. Determinism, saves, web

* Fixed `dt`, waits counted in ticks, seeded random, no clock, fixed run order. `frame` may change how things
  look but may not spawn, despawn, teleport, add, remove, set `active`, send, run, wait or call an engine
  function that returns nothing (an action), and has its own random stream.
* `frame` may write plain values (positions, fields), because cameras and visuals need it. Replays stay exact
  only if ticks never read them: the number of frames differs between runs.
* Not deterministic: `pairs` over a table keyed by entities or other userdata (ordered by address). Keep a
  list. The reference says so.
* Saves are the world's: script fields are saved unless `unsaved`. **Running sequences are not saved.** After a
  load `start` runs again with the saved values present, so start sequences from `start` and keep progress in
  fields, not in where a function had got to. A world snapshot restore likewise cancels sequences. Saving
  them would need the VM heap copied from a fixed arena; all VM memory already goes through our allocator, so
  nothing blocks it (UNVERIFIED).
* Web: no threads or files are needed; the collector is stepped; userdata work on wasm32. Luau errors use
  `longjmp` there too (cost UNVERIFIED).

## 12. Event sheets

### 12.1 The document

The documents module fixes the layout: `[variable]`, `[row]`, `[if]`, `[do]` blocks with 12-character ids,
order by block order, `parent` for children. This module defines the words and provides the schema rules.

```toml
[row.5t4c4qm0q25n] # touch
on = "touch"
with_tag = "player"
once = true

[if.42x642xpqpjx] # compare
parent = "5t4c4qm0q25n"
op = "compare"
left = "game.coins"
is = ">="
right = "coins_needed"

[do.3std8henv1kd] # tween
parent = "5t4c4qm0q25n"
op = "tween"
target = "self.y"
by = "open_height"
seconds = "0.5"
wait = true
```

A string in an expression slot is one Luau expression (`"\"hi\""` is the text hi); a number or bool is itself.
Text slots are text, with `{expression}` inserted. Every expression is parsed alone; a second statement
cannot be smuggled in.

### 12.2 Rows

A row runs its actions when its trigger fires and all its conditions hold.

| `on` | Also | Fires |
|---|---|---|
| (none) | | every tick |
| `start` | | once |
| `every` | `seconds` | on an interval |
| `touch`, `touch_end` | `with_tag`, `as` | contact; `as` names the other entity |
| an event's name | `as` | the event; its fields are names (`amount`) |
| `click` | | the entity is clicked |
| `becomes` | | when its conditions turn from false to true |
| `function` | `name`, `params`, `returns` | when called |
| `else` | | section 12.5 |

`once = true`: only the first time for this instance (remembered and saved). A trigger filter (`with_tag`) is
part of the trigger, not a condition.

Conditions: `compare` (`left is right`), `test` (a yes/no expression), `input_pressed`, `input_held`,
`input_released`, `has` (`of`, `name`), `chance` (`percent`), the pickers and loops below, and every schema
function returning a bool. `not = true` negates any of them.

Actions: `set`, `add`, `subtract`, `toggle`, `spawn` (`prefab`, `at`, `as`), `destroy`, `wait`,
`wait_until`, `tween` (`to` or `by`, `ease`, `loop`, `wait`), `send` (`event`, `to`, fields), `call`,
`return`, `stop` (a waiting row), `log`, `sound_play`, `script` (one call expression, the way out to Luau),
and every other schema function.

The vocabulary is generated: each schema field with a `sheet` phrase gives set, add and compare; each function
an action, condition or value; each event a trigger and a send; each script's fields are reachable on other
entities. A C module that declares a function in its schema gets a sheet block with no more work.

### 12.3 Names

| Written | Means | Compiles to |
|---|---|---|
| `score` | this sheet's variable | `self.score` |
| `self` | this entity | `self.entity` |
| `self.score` | the variable again | `self.score` |
| `self.sprite` | a component (added with the sheet) | `self.sprite` |
| `self.x` | an entity property | `self.entity.x` |
| `coin.value` | a variable of the picked entity | `coin:get("value")` / `coin:set` |
| `coin.sprite.color` | its component | `(coin.sprite :: Sprite).color` |
| `game.coins` | a project global: the `game` component in the schema | `game.coins` |

The compiler rewrites by syntax tree, never by text. A variable name that no script or sheet declares is an
error with the nearest match. Globals live on one entity with a fixed id, so saves and the inspector see them.

### 12.4 Picking and filtering

**Nothing is selected implicitly.** A row acts on `self`, on the entity its trigger names, or on entities a
picking condition names. Conditions run top to bottom, and each sees the names bound above it.

| `op` | With | The row runs |
|---|---|---|
| `each` | `of`, `as`, `where?` | once per matching entity |
| `any` | `of`, `as`, `where?` | once, with the first match |
| `nearest` | `of`, `as`, `where?` | once, with the closest match to `self` |
| `random` | `of`, `as`, `where?` | once, with one match at random (seeded) |
| `none` | `of`, `where?` | once, only if nothing matches |

`of` is a tag or component. `where` filters candidates: "the nearest enemy that is hurt" is `as = "enemy"`
with `where = "enemy.health < 2"` on the picker itself. A condition below it only tests the one already
picked. Order within `each` is storage order: repeatable, but not meaningful.

### 12.5 Else, sub-rows, loops

* `on = "else"` follows the previous row at the same level. It runs when that row's trigger fired and its
  conditions failed or picked nothing. It may have conditions of its own (else-if). It cannot follow a row
  without conditions. `once` does not count as a condition.
* A sub-row has `parent` = a row. It runs after its parent's actions, only if its own conditions hold, and
  sees the parent's names. Sub-rows may have their own else.
* Loops are conditions: `repeat` (`times`, `as`), `each`, `while` (`left is right`). Actions and sub-rows run
  per pass. A runaway loop meets the step limit and names the row.

### 12.6 Variables and functions

`[variable.ID]`: `name`, `value`, `show` (inspector, default true). The type comes from the value (number,
bool, text, `[x,y,z]`) or `type` (`color`, `entity`, `sound`...). Without `parent` it is one per entity, saved,
and a field like any script's. With `parent` = a row it is local to one run of that row.
Comment lines right above the header do what comments above a script's field do: the one with `{}` in it is how
the value reads as a sentence, and the others explain it.

A function is a row with `on = "function"`; `params = ["amount: number", "who: entity"]`. `call` refers to the
row by id (so renaming is safe), passes `args`, and may name the result with `as`. A function that waits
cannot return a value; the compiler says so.

### 12.7 Timed actions

A row containing `wait`, `wait_until` or a tween with `wait` runs as `self:run_once(<row id>, ...)`.
`busy` says what a second firing does: `ignore` (default), `restart`, or `parallel`. Conditions are tested
when the row fires, not again after a wait; but after each wait the compiler checks that picked entities used
later are still alive, and ends the row if not. `every` and `becomes` compile to a hidden counter and flag,
and repeating motion is a `ping_pong` or `repeat` tween, so common timing holds no suspended code.

### 12.8 Sentences, output, line map

Each verb has a phrase; a row reads `trigger[, if a and b]: action, action.`

> When self touches a player, if game coins >= coins_needed (only once): move self y by open_height over
> 0.5 s and wait, play door.wav, set self body disabled to true.
> Otherwise: log "Need {coins_needed - game.coins} more coins".

The compiler emits one callback per trigger with its rows in sheet order, one condition or action per line,
and a comment with row id and sentence above each row (`examples/sheets/`). There is no runtime helper
library. The payload maps every line to (row, block); for `examples/sheets/door.luau`:

| Line | Row | Block |
|---|---|---|
| 18 | 5t4c4qm0q25n | trigger filter |
| 19 | 5t4c4qm0q25n | 42x642xpqpjx |
| 23-25 | 5t4c4qm0q25n | 3std8henv1kd, 87nfanvf0tw3, 2daq7reqws6f |
| 27-28 | 9kebjkktezyv | 9mdyzhtta83j, 5j32gdjx4h6a |
| 33-34 | 58rdzt3fmr0v | (else), 5p2tefknj4e8 |

An error on a line therefore opens the sheet with that block highlighted. "Convert to script" writes the Luau
to a file and swaps the component's source. It is one way.

### 12.9 A beginner's three rule sets

`examples/sheets/platformer.sheet.toml` (run, face, coyote-time jump: six rows), `coin.sheet.toml` (bob, and
on touch score, sound, vanish: two rows) and `door.sheet.toml` (open when rich enough, else say how much is
missing: three rows), each with its Luau beside it.

## 13. What people dislike elsewhere

From general knowledge of these tools, not re-checked here.

| Complaint | Here |
|---|---|
| Construct, GDevelop: which instances does this action affect? | only `self`, the trigger's entity, or a named pick |
| Construct, GDevelop: "wait" and triggers lose track of objects | names are variables; liveness checked after waits |
| Construct: "else" and OR are limited and surprising | else is defined by the row above; `test` takes `or` |
| Sheets that cannot be diffed or merged | one block per object, merged per field |
| Dead end when the sheet cannot express it | `script` action, schema functions, one-way convert |
| Sheets are slow or a second engine to debug | they are the script runtime, same errors and limits |
| Unity Visual Scripting: node spaghetti, hard to review | rows read as sentences and diff as text |
| Godot VisualScript (removed in 4.0): nodes as low-level as code | rows are game words from the schema |
| Unity C#: recompile and reload wait; state lost | 100 ms reload that keeps field values |
| Godot and Unity: a destroyed object's coroutine or signal throws | it ends with its owner |

## 14. From C

```c
spfx_scripts *scripts = spfx_scripts_create(world, &(spfx_scripts_desc){.host = my_host});
spfx_scripts_load(scripts, payloads, count, NULL);       // before the scene
spfx_add(world, hero, spfx_scripts_type(scripts, PLAYER), NULL);
spfx_script_set(scripts, hero, PLAYER, "speed",
                &(spfx_script_value){.kind = SPFX_KIND_F64, .as.number = 8});
/* each tick */ spfx_scripts_tick(scripts, 1.0f / 60);
```

Scripts call C through schema functions (`[function.x]`, generated trampolines); there is no second
registration API, so C functions appear in scripts, sheets and definitions alike. C calls scripts with
`spfx_script_call`, or better, sends an event.

## 15. Limits and failures

| Limit | Default |
|---|---|
| script heap | 64 MiB |
| entries inside one another (`spfx_script_call`, `start`, `self:run`) | 32 |
| safepoints per callback per instance; wall clock | 10,000,000; 1 s |
| failures of one callback per tick | 100 |
| fields per script; bytes per instance | 256; 4,096 |
| script and sheet types | about 3,000, shared with tags |
| payload; sheet lines | 16 MiB; 200,000 |
| collection per frame | 1 ms |

| Failure | Behaviour |
|---|---|
| runtime error | report, skip that instance's callback, continue |
| endless loop | script stopped, named; game continues |
| out of script memory | that callback fails, naming the biggest holder |
| `self:run` past the depth limit | begins at the next tick |
| `start`, `spfx_script_call` past the depth limit | refused and reported |
| a branching chain of `self:run` fills the memory | script stopped, its waiting links dropped |
| damaged payload | refused whole; old version keeps running |
| reload fails | nothing changes |
| unknown component in `need` | load refused with the name |
| missing host service | call reports "not available here" |
| dead entity, missing component | one report; zero value; write ignored |
| C caller misuse (load inside a callback) | refused and reported |

## 16. Test plan

1. Every field kind: declaration reading (AST), defaults, column round trip, wrong-type write, undeclared name.
2. Bindings with an allocator failing at allocation N, all N, under ASan; no leak, no half-attached script.
3. Sandbox: each removed name absent; globals frozen; metatables locked; hostile loops, deep recursion,
   giant strings, `pcall` around a limit.
4. Dispatch: error in the middle instance; despawn, remove and switch-off of later ones mid-batch; spawn.
5. Sequences: wake order, owner despawn and removal, `run_once`, stop from inside, wait in the wrong place.
6. Events: order, waves, two collectors, dead target, broadcast, handler that waits.
7. Reload: one test per row of the table in section 8; a failed reload changes no byte of the world.
8. Sheets: golden output for the three examples; every verb compiles and type checks; each line maps back;
   else, pickers, once, busy modes; hostile expressions; fuzz the sheet importer.
9. Fuzz `spfx_script_blob_check` and the declaration reader.
10. Determinism: 1,000 ticks twice from one seed give identical cooked bytes.
11. `bench_script10k`: the gate of section 7; a steady tick allocates nothing in the engine or the VM for a
    script that makes no tables or closures.
12. Every example script and compiled sheet passes `spfx_script_check` against `project.d.luau`.

## 17. What other modules provide

| Module | Needed |
|---|---|
| world | as designed: `spfx_registry_declare` and conversion, pages with skip bytes, `spfx_author_begin`, events including `despawned`. Also: `spfx_send` about the zero entity is delivered to any-entity listeners; runtime types may have any default; the upgrade rule "write old defaults into documents" excludes script fields; schema function names may not shadow `wait`, `spawn`, `input` and the other script names; component names may not shadow entity members (`name`, `x`, `angle`...) |
| documents, tools | importer registration, document kinds for sheets, rename of asset paths in `spfx.sound("..")` and `require`, project schema loaded into a registry at run time (for `game` and events) |
| assets | asset kind `prefab`; a loaded prefab by id; declared assets listed as dependencies |
| physics | `body` with `velocity`, `on_floor`, `disabled`; `touch` and `touch_end` events with `other`; a script or tween write to a body's transform moves the body |
| audio | play a sound asset |
| app | load scripts before scenes; call tick and frame as in `script.h`; fill `spfx_script_host`; a C module's reload keeps its schema functions registered |
| base | nothing new |

## 18. Unverified and open

* The 10,000-unit budget. Strict typing of the intersection `self`, `script_of`, `each` in a `for`, and the
  declaration file under either solver. None of the examples has been run or checked.
* The atomic collection phase's length; `longjmp` cost on wasm; direct access staying in future Luau.
* Line attribution of a condition split over lines; the exact safepoint coverage of new library functions.
* Lists in the inspector (patrol points) and fixed-array component fields are not visible to scripts in the
  first version; use children or tags.
* `nearest`, `each` with `where` and pick rows scan every candidate. Many askers times many candidates needs
  the physics module's spatial queries; the docs must say so.
* Third-party mods would need a bytecode verifier or source in the pack; neither is planned.
