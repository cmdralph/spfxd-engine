# Architecture

SPFXD Engine is one engine with two equal ways in: an editor that needs no code, and a C17 library that
needs no editor. Both work on the same project folder. This file holds the rules every module follows.
Reasons live in `decisions/`, checked facts in `verified.md`, current state in `progress.md`.

## Shape

```
                  programs/  (spfx, editor, player)     one folder per program
                        |
                  tools/  (libspfx_tools)              import, documents, commands, shaders, export
                        |
                  src/  (libspfx)                      everything a shipped game needs
                        |
                  deps/ (pinned, static)
```

* Programs include only `include/spfx/*.h`. A program needing a private header means the public API has a hole.
* `libspfx` never parses text formats, never compiles shaders or scripts, and never depends on tools.
* `libspfx_tools` may use everything in `libspfx` through its public headers, and `base/base.h`.
* The code generator builds without `libspfx`, because it writes part of it. Its output is committed.
* Inside `src/`, a module may include only modules listed before it:
  `base → platform → gfx → text → ui → world → assets → render → physics → audio → script → app`.
  `ui` draws through `gfx` and knows nothing about worlds. `render` reads worlds and never changes them.

## The three forms of a project

| Form | Lives in | Used by |
|---|---|---|
| **Files**: TOML, Luau, images, sound | project folder | people, git |
| **Documents**: trees of objects with stable IDs | `tools/` | editing, undo, search, checks |
| **World**: dense component arrays | `src/world` | running, rendering |

Files load into documents. Documents *cook* into packed binary blobs. The runtime only ever loads cooked
blobs, from memory while developing and from a pack file once exported, so a game behaves the same in both.

Editing changes documents, never worlds. An open world is a projection of its documents: each document change
is also applied to every live world that shows it.

## One command system

A document is a tree of objects. An object has a stable ID, a schema type, ordered children and only the
fields that differ from their defaults. There are four primitive edits: **set** a field, **insert** an
object, **remove** an object, **move** an object. Each has an exact inverse. Everything else (paste, rename,
convert to prefab) is a named transaction of primitives.

Undo, the crash journal (Phase 5), the command line, live editing and editor tests all consume that one stream. A
feature that changes a project any other way is a bug.

## One schema

`schema/*.toml` describes components, properties, events, functions, enums and document types. The generator
writes the C headers, reflection tables, Luau bindings and type definitions, event-sheet blocks, inspector
layout and reference docs. Hand-written code never repeats a fact the schema holds. Projects add their own
components through the same format, and a script's declared fields become a schema type at run time.

## Conventions

* **Handles**: `spfx_entity` and friends are structs wrapping a `uint64_t` (index + generation). Zero is none.
  Using a dead handle is reported once, in plain English, and does nothing.
* **Descriptors**: creation takes a `const spfx_x_desc *`. A zeroed field always means the default.
* **Space**: right-handed, +Y up, −Z forward, in 2D as well. Transforms are always 3D. One unit is one metre
  by default; `pixels_per_unit` is a project setting, not a chore repeated for every sprite.
* **Angles** are degrees in files, in the editor and in every public function.
* **Colours** in the public API are sRGB with straight alpha, exactly as a colour picker shows them. Lighting
  is computed in linear space.
* **Text** is UTF-8. Public functions take NUL-terminated strings.
* **Time**: `tick` runs at a fixed rate (60 Hz) for logic and physics. `frame` runs once per rendered frame
  for cameras and effects. Rendering interpolates between the last two ticks.
* **Errors**: functions that can fail for reasons outside the caller's control return `bool` or a zero handle
  and file a *diagnostic*: a code, a plain-English sentence, a suggested fix, and the asset, object and line
  responsible. Programming mistakes assert in development builds and are ignored safely in release builds.
* **Writes carry an author**: development builds remember which script line, sheet row, behavior or C callback
  last wrote each property.

## Memory, threads and state

* No mutable globals or statics. State hangs off `spfx_app`, `spfx_world` or an explicit context.
* All memory comes from the `spfx_allocator` given at creation. Frame data lives in per-frame arenas. A
  steady frame makes no heap allocation.
* Public calls belong to the thread that created the object. Parallelism is internal: the job system splits
  work and joins before returning. With zero worker threads the same code runs inline.
* File access is asynchronous with completion on the owning thread, because the web allows nothing else.
* The program never owns the main loop. The engine calls `start`, `event`, `tick`, `frame` and `stop`.

## Trust

A project folder, a pack and a network packet are hostile input. Parsers check every length, reject what they
don't understand, and are fuzzed. Luau source is compiled by us; bytecode is accepted only from our own
exporter's output and never from a project. Scripts have time and memory limits and no access to files,
processes or the network. C modules run only after the user trusts that project.
