# Progress

Updated with every commit that finishes something. Newest facts replace older ones.

## Now: the scene screen is finished in all three arrangements

Phase 1, the prototype, is approved and on `main` since 23 December 2026. The scene screen is finished in Canvas,
Workbench and Pages (`decisions/0004-three-arrangements-of-one-editor.md`) on the branch `editor-screens`, and waits for
the owner's eyes. No other panel is built before that.

## What there is

Every test program passes on macOS, and on GitHub's Linux and Windows machines with software graphics drivers. On
Windows they also pass with the address sanitizer. No real graphics card but Apple's has been tried yet.

| Part | State |
|---|---|
| Build, pinned dependencies, shared cache | done; OpenGL and Vulkan draw on Linux and Windows with software drivers; GitHub's Macs can only test Metal, because Apple's software OpenGL loses triangles (`verified.md`) |
| Metal and OpenGL 4.1 from one shader | proven on an M5, identical images (`verified.md`) |
| Sharp text | proven against CoreText (`verified.md`) |
| IME | composition and commit proven; a real Japanese input method is untested |
| `src/base`, job system | done, tested |
| Image import, macOS signing | done |
| Module designs and shared headers | fixed (`docs/modules/`, `include/spfx/`) |
| File access for tools (safe paths, atomic writes, watching) | done |
| Schema generator: headers, reflection and descriptions from `schema/*.toml` | done |
| World: components, entities, tree, transforms, events, cooked scenes | done, faults of a review fixed; moving very many entities is too slow (see Benchmarks) |
| Engine shaders cooked to SPIR-V, Metal, GLSL and ESSL, built into the library | done |
| Assets: images, meshes, materials, scenes and scripts by ID, hot replacement, pack reader | done |
| Project files: IDs, references, reading and writing without losing a byte | done |
| Edits, undo, comparing and reloading project files | done, faults of a review fixed; thousands of random edits undo to identical bytes; each edit is read back before it counts |
| Graphics on Metal and OpenGL 4.1 | done; the same conformance tests pass exactly on both |
| Graphics on Vulkan and OpenGL ES | done; every drawing test passes with software drivers |
| Text: shaping, mixed directions, wrapping, fallback fonts, glyph atlas | done, faults of a review fixed; asking the system for fonts takes at most 8 ms a frame, and letters that waited for one appear without any input |
| Choosing the graphics backend | done; prefers a real graphics card with OpenGL over software Vulkan, tested only with a stand-in |
| Renderer: lit and unlit sprites, meshes, cut-out materials, lights, smooth 3D edges, several views, editor grid | done; checked pixel by pixel on Metal and OpenGL; Vulkan is only seen by the software driver in CI |
| Script tools: declared fields, type checks in plain words, compiling | done |
| Event sheets: rows as sentences, compiled to Luau people can read | done, faults of a review fixed; compiled sheets are played in the runtime in tests; a renamed variable keeps its value in a running game; words for touch, sound and tweens say "not yet" |
| Project folders: finding files, saving safely, cooking with a cache, packs, changes by other programs | done, faults of a review fixed; IDs survive copies, renames and reopening; files are handled in the same order every run |
| Importers for images, glTF models, materials, settings and scenes; worlds that follow every edit | done; a scene file can say that a thing is switched off (`active = false`); no prefabs, skinning or animation yet |
| Opening a project with its scripts and event sheets known everywhere | done |
| Interface: layout, text input, controls, lists, trees, menus, light, dark and high contrast themes | done, faults of a review fixed; drawing 2,000 boxes takes 0.9 ms at best and up to 1.6 ms in the middle on a busy machine (goal 1); the arrow keys, alone, by word and with Shift, pass every line of mixed left-to-right and right-to-left text once, and come to an end where text is cut |
| App loop: window, input, scenes, scripts, views, capture, drawing only on demand, tool overlays with their own look | done, tested hidden on Metal and OpenGL; no visible window, gamepad or input method tried yet |
| Live tuning: F1 panel in C programs, values survive restarts and can be kept in the project | done, tested in a hidden running app on Metal and OpenGL |
| Script runtime: sandbox, limits for steps, time, memory (64 MiB, never beyond 128) and nested calls, bindings, sequences, reload | done, faults of a review fixed; scripts need at most 512 KB of the program's stack; 10,000 scripted objects tick in 1.7 ms on a busy machine (goal 2) |
| Commands, the `spfx` program and macOS export | done, faults of a review fixed; a new project checks, packs, exports and runs; exported games carry all licence texts, and `spfx licenses` prints the program's; exporting for macOS from Windows stops with a reason until exports can be zip files |
| Editor logic: scenes, selection, properties, playing, tuning, viewport tools, choosing files and the models, pictures and materials inside them, problems with fixes, named by thing and field, said once and gone when solved; scripts and sheets are checked when a scene is opened | done, faults of a review fixed, tested without a window; undo takes back only steps of the open scene; lists of 5,000 files take 0.6 ms a frame; how it feels is for the design owner to judge; outlines in 3D follow a thing's own turned box and say which sides are only cut off by the view |
| Editor logic for the finished scene screen: moving several things, copy, cut and paste, a preview of what is added, switching things off, going back to the saved version, unsaved changes that survive closing, a file that is away for a while and a project that is moved, arrangement and window kept between two starts | done and tested without a window. Of several windows of one project one keeps what is unsaved, and the others say so (`decisions/0005-one-window-keeps-unsaved-changes.md`). What a killed program hadn't saved is still lost, and keeping the arrangement hasn't been tried in a visible window; with 5,000 things chosen it still answers in 7 ms, and only dragging all of them is slow (`benchmarks.md`) |
| Lists: dragging rows to another place, fields inside rows, headings that stay in view, menus that say why something can't be done | done, tested with a mouse, a finger and keys that tests send |
| Sample project | runs, checks, packs and exports, with smooth edges and its final light |
| Design of the editor, templates and games | one owner, rules in `CLAUDE.md`; controls approved, art for the sample drawn; three directions in the engine |
| Benchmarks: `./dev bench`, results in `benchmarks.md` | run on a busy M5; a changed script is live in 77 ms (goal 100); an empty game takes 61 MB (goal 80), but 92 MB once something moves (`benchmarks.md` says why and what would help); moving 50,000 entities keeps its goals (0.2 to 0.4 ms a pass, goal 0.5), while turning them all takes about 1 ms |
| The scene screen in three arrangements (Canvas, Workbench, Pages) | done and judged in several rounds in light, dark and high contrast from 900 × 700 to 2560 × 1440 (`design/rounds.md`), faults of several reviews fixed; what one can do all can, with the same keys and words; what is chosen in a list or brought close ends up in sight; each arrangement keeps its view until somebody moves it, so going to another one and back changes nothing; the view follows one thing, what is chosen or else the one who is played, and keeps it in view, at its size and with depth at its place, also between 2D and 3D, beside panels that come and go, in a window that changes its size, and with a game or a movement in between, which walks at random check, also with the ground, scattered groups and several things chosen; with depth the line of a group runs around its parts; the card covers none of the chosen things while a corner is free; not yet used by hand in a visible window |
| One list of everything a person can do on the scene screen (`design/actions.md`): menus, keys, tooltips and reasons come from it, in all three arrangements; adding by placing, renaming in place, order by dragging and by key, components, scenes, notices | done; a test goes through the list in each arrangement. 5,000 sprites cost 0.3 ms a frame and 1.1 ms while the pointer moves |
| What scripts print and what goes wrong: time, place, count, kept for one more play, can be cleared; "Next problem" leads from one to the next | done, faults of a review fixed; the list is the Workbench's, the others show problems at the thing |
| Tried values: kept, discarded (what was there before) or put back to what is saved, for one thing or for all that are chosen, as one step; a row says a value only if it is true of all of them, each number for itself | done, faults of three reviews fixed, the same in all three arrangements, also from the menu of the value |

## Needs a person to check

* Typing with a real Japanese or Chinese input method, and accents such as Option-E then E.
* Everything in a visible window, with a real mouse, keyboard and controller. All tests use hidden windows.
* The same on a Windows PC with a real graphics card: `checks/phase-1-windows.md`, about 15 minutes.

## Decisions waiting for the owner

* The bundled font has one weight, so bold headings look like normal text on the web, on Linux without fonts and in
  test pictures. Recommended: bundle a variable font. It costs one download and makes programs larger.
* Whether variables of event sheets get a unit and a range, so they can be tuned like script fields. It adds four
  optional keys to the project format. Recommended: yes, together with the approval of the format.
* What happens to a value in a scene when the variable of its event sheet is renamed. It is lost now, and a message
  says so. Keeping it needs a list of earlier names in the sheet's format. Recommended: yes.
* The project format as a whole, and the git merge driver, before anything depends on them.

## Open points for later phases

Found while building the sample:

* A sprite can't repeat its picture, so the ground is 15 copies, and the sky and the hills are pictures as wide as the
  level. A layer can't follow the camera at its own pace without a script.
* A camera has a height but no least width. In a view that is taller than wide, such as the Workbench's at 900 x 700, the
  sample's fox is out of view at the start of the game.
* A scene can't hold prefabs yet, so the coins are copies.
* Event sheets have no "any", "for each" or "where" and no tweens. Scripts can't listen to events.
* New art gets its ID when the editor or a command first refers to it. A C programmer needs a command for that.
* `spfx check` reports mistakes in scripts and sheets, `spfx_project_check` doesn't. One call should do both.
* Half of the time to reload a script is a fixed wait of 30 ms for the file to stop changing.

Found in the interface:

* Moving by word stops at the end of a word on every system. Windows programs usually stop at the start of the next.

Found in the script runtime:

* A script can read an entity's parent but not change it, so nothing can be picked up and carried yet.
* A script's `frame` may call an engine function that changes the world if that function returns a value, because
  reflection doesn't mark such functions. None of the engine's own is affected.
* Messages of the world name a script by its ID, which reads badly.
* The web build has to ask for 512 KB of stack, which scripts need. Its default is smaller (UNVERIFIED: 64 KB).

Found in the editor's logic:

* The first time the editor lists the pictures of a project with 5,000 files, one frame takes 0.1 s.
* What is wrong in several scripts is listed in the order in which they were read, which differs from run to run.

Found in project folders, all rare:

* A file was moved without its sidecar, and another program edits the old sidecar just before the editor saves the
  move: that edit is lost.
* A crash between writing a moved sidecar and removing the old one leaves two files with one ID. `spfx check` says so.
* A crash in the middle of saving several files is finished at the next open, but not if the project's folder was moved
  to another disk before that. The files are whole then, some in the new version and some in the old.
* Two copies of a project on two disks can share the record of an interrupted save, if their folders happen to have the
  same number. One could then finish or drop the other's.
* If the project's folder goes in the middle of a save, a part of it may be made again.
* Unsaved changes are also shown in a copy of the project while the folder they were made in can't be found, such as on
  a disk that is away. A message names that folder, and it keeps them too. The other limits are in `modules/documents.md`
  section 10.
* A file that another program changed and then changed back looks untouched to unsaved changes made before that, so they
  come back without a word about it.
