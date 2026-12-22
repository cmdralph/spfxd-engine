# Progress

Updated with every commit that finishes something. Newest facts replace older ones.

## Now: Phase 1, prototype

| Part | State |
|---|---|
| Build, pinned dependencies, shared cache | done; OpenGL and Vulkan draw on Linux and Windows with software drivers; GitHub's Macs can only test Metal, because Apple's software OpenGL loses triangles (`verified.md`) |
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
| Edits, undo, comparing and reloading project files | done; thousands of random edits undo to identical bytes |
| Graphics on Metal and OpenGL 4.1 | done; the same conformance tests pass exactly on both, on macOS |
| Graphics on Vulkan and OpenGL ES | done; every drawing test passes on Linux with software drivers; no real graphics card tried yet |
| Text: shaping, mixed directions, wrapping, fallback fonts, glyph atlas | done, tested on macOS; the Windows and Linux font code hasn't run yet |
| Choosing the graphics backend | done; prefers a real graphics card with OpenGL over software Vulkan, tested only with a stand-in |
| Renderer: lit and unlit sprites, meshes, cut-out materials, lights, several views, editor grid | done; checked pixel by pixel on Metal and OpenGL, on macOS |
| Script tools: declared fields, type checks in plain words, compiling | done, tested on macOS |
| Event sheets: rows as sentences, compiled to Luau people can read | done; compiled sheets are played in the runtime in tests; words for touch, sound and tweens say "not yet" |
| Project folders: finding files, saving safely, cooking with a cache, packs, changes by other programs | done, tested on macOS |
| Importers for images, glTF models, materials, settings and scenes; worlds that follow every edit | done, tested on macOS; no prefabs, skinning or animation yet |
| Opening a project with its scripts and event sheets known everywhere | done, tested on macOS |
| Interface: layout, text input, controls, lists, trees, menus, light, dark and high contrast themes | done, tested on Metal and OpenGL on macOS, faults of a review being fixed; drawing 2,000 boxes takes 2 to 3 ms on a busy machine, the goal is 1 ms |
| App loop: window, input, scenes, scripts, views, capture, drawing only on demand, tool overlays with their own look | done, tested hidden on Metal and OpenGL; no visible window, gamepad or input method tried yet |
| Live tuning: F1 panel in C programs, values survive restarts and can be kept in the project | done, tested in a hidden running app on Metal and OpenGL |
| Script runtime: sandbox, time and memory limits, bindings, fixed order of callbacks, reload | done, tested on macOS; faults from a review are being fixed; sequences and speed not yet tested |
| Commands, the `spfx` program and macOS export | done; a new project checks, packs, exports and runs; tests pass on Linux; exporting for macOS from Windows stops with a reason until exports can be zip files |
| Editor logic: scenes, selection, properties, playing, tuning, viewport tools, problems with fixes | done, tested without a window; how it feels is for the design owner to judge |
| Sample project | runs, checks, packs and exports, with smooth edges and its final light |
| Design of the editor, templates and games | one owner, rules in `CLAUDE.md`; controls approved, art for the sample drawn; three directions in the engine |
| Benchmarks: `./dev bench`, results in `benchmarks.md` | run on a busy M5; a changed script is live in 77 ms (goal 100); moving 50,000 entities takes twice its goal and an empty game uses 101 of 80 MB: both being worked on |
| Editor screen in three directions | first round runs in the engine; the 3D mesh is missing in the editor, being fixed |

## Needs a person to check

* Typing with a real Japanese or Chinese input method, and accents such as Option-E then E.

## Decisions waiting for the owner

* The bundled font has one weight, so bold headings look like normal text on the web, on Linux without fonts and in
  test pictures. Recommended: bundle a variable font. It costs one download and makes programs larger.
* Whether variables of event sheets get a unit and a range, so they can be tuned like script fields. It adds four
  optional keys to the project format. Recommended: yes, together with the approval of the format.
* The project format as a whole, and the git merge driver, before anything depends on them.
