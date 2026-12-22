# Progress

Updated with every commit that finishes something. Newest facts replace older ones.

## Now: Phase 1, prototype

| Part | State |
|---|---|
| Build, pinned dependencies, shared cache | done; CI passes on Linux and Windows |
| Metal and OpenGL 4.1 from one shader | proven on an M5, identical images (`verified.md`) |
| Sharp text | proven against CoreText (`verified.md`) |
| IME | composition and commit proven; a real Japanese input method is untested |
| `src/base`, job system | done, tested |
| Image import, macOS signing | done, tested on macOS |
| Module designs and shared headers | fixed (`docs/modules/`, `include/spfx/`) |
| File access for tools (safe paths, atomic writes, watching) | done, tested on macOS |
| Schema generator: headers, reflection and descriptions from `schema/*.toml` | done, tested on macOS |
| World: components, entities, tree, transforms, events, cooked scenes | done, tested on macOS; speed not yet measured on a quiet machine |
| Engine shaders cooked to SPIR-V, Metal, GLSL and ESSL, built into the library | done, tested on macOS |
| Assets: images, meshes, materials, scenes and scripts by ID, hot replacement, pack reader | done, tested on macOS |
| Project files: IDs, references, reading and writing without losing a byte | done, tested on macOS |
| Edits and undo, project folders, graphics backends, text, UI, scripts | being built |
| Renderer | being built; the part without a GPU is done and tested |
| Design of the editor, templates and games | one owner, rules in `CLAUDE.md`; three directions drafted, not yet in the engine |
| App loop, sheets, commands, tuning, editor, player, sample project, export | next; interfaces fixed |

## Needs a person to check

* Typing with a real Japanese or Chinese input method, and accents such as Option-E then E.
