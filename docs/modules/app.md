# App, assets and programs

`src/app` joins every module into a running program. `src/assets` keeps cooked data ready to draw. `programs/`
holds the three programs. Public interface: `include/spfx/{app,input,render,app_ui}.h`; private: `src/assets/assets.h`.

## 1. One update

`spfx_run` is a loop around `spfx_app_update`, which does this in order:

1. Wait for the frame slot (`gfx_frame_begin`), then take in window and input events, so input is as fresh as possible.
   Each event goes to the UI first; what the UI doesn't take goes to the game's `event` callback and the actions.
2. `ast_update`: finished loads and changed assets. Changed scripts go to `spfx_scripts_load`, changed settings to the
   input map, both between ticks. A changed scene is not reloaded under a running game; it is said once (see
   "Broken scripts" for the one exception).
3. Ticks: add the elapsed time (at most 0.25 s) and run one tick per tick length:
   `spfx_world_tick_begin` → `tick` callback → `spfx_scripts_tick` → `spfx_world_tick_end`.
4. Frame: `spfx_world_frame_begin(alpha)` → `frame` callback → `spfx_scripts_frame` → `spfx_world_frame_sync` → views →
   UI → `spfx_world_frame_end` → `gfx_frame_end`.
5. A requested scene replaces the world's contents once every asset it needs has arrived.

A steady update allocates nothing. Without a visible window the loop still ticks but doesn't draw; it then sleeps to
keep pace. A program with no tick, frame or animation of its own sleeps until an event or until the time the UI asked
for. So does a paused one that nobody can see.

**Before the start.** `start` is called once the first scene is in place. The game's `event` callback never runs before
it: input that arrives earlier is kept and delivered right after `start`, with pointer moves joined into one. Events
about the window itself (size, focus, a request to close) aren't kept, because `spfx_get_window` tells the state, and
closing works at once.

**Drawing on demand.** With `on_demand`, for tools, `frame` runs and a picture is drawn only after input, a change in the
UI, an animation or a time the UI asked for, a changed asset, script or system preference, `spfx_step`, a capture, or
`spfx_app_redraw`; and while a mouse button or a stick is held. `spfx_app_redraw` may be called from any thread, and
many calls make one frame. `dt` is then the time since the last frame, at most 0.25 s. The app's own world counts as
playing, at full rate, while it isn't paused and has entities, or while the program has a `tick`. A world the tool made
itself is unknown to the app, so the tool asks for each frame while it moves. An idle program wakes every 50 ms to look
for changed files and draws nothing unless it finds one.

**Input edges.** Each key, button and action keeps two counters of presses and releases since the last tick and since
the last frame. `pressed` in `tick` sees everything since the last tick even if a key went down and up between two
ticks, and a second tick in the same update sees none of it again.

**Views.** `spfx_render_view` queues a view for this frame. The automatic view of the active camera comes first,
under the rules in `render.h`. All views and then the UI draw into the same window image; the first one clears it.

**Failure.** No graphics: one message naming what was tried, and exit code 1. A lost device: reported, drawing stops,
the game goes on ticking. A missing scene: reported, the world stays empty.

**Pictures without a window.** `--capture=file.png` draws hidden and ends. It returns 1 and writes nothing if the scene,
or a script, image or mesh it needs, couldn't be loaded, so a picture is never of half a scene. `scale` in the
description, or `--scale=N` beside `--capture`, gives a hidden window N pixels per point, from 0.5 to 4.

**UI layers.** The game has one surface over the window (`spfx_app_ui_screen`). A tool may put one over that
(`src/app/overlay.h`), with a look of its own. Input goes to the tool's surface, then to the game's, then to the game;
each release goes where its press went. Without a tool there is no second surface. `spfx_app_ui_system_prefs` reports
the system's dark mode, contrast, reduced motion and accent colour, and a hidden program always gets the plain ones.

## 2. Input map

Built from the settings payload. An action is held while any binding is; its strength is the largest of them. Sticks
have a round dead zone of 0.15, rescaled so that motion starts at 0. Focus loss releases everything. Text typed in a UI
field never triggers actions, because the UI takes those events, and with them every key it has no name for, such as
Shift, the number pad and dead keys. The left stick is offered to the UI when it's pushed far enough to mean a
direction; whoever takes the push has it until the stick is let go.

## 3. Assets

Each asset is an entry found by ID: state, version and the value for its type. The source is asked every update for
entries still loading. Placeholders: a white pixel for an image not named, a clear one while it loads, a magenta
checkerboard only when it failed, no mesh, a plain material. A new version is uploaded beside the old one, in pieces
of about 1 MB per update, and swapped when complete; if it's damaged or missing, that's reported and the last good one
stays. `ast_preload` follows the dependency lists of blobs. A scene is read when it's asked for, after its scripts are
loaded, because a script's component type exists only then. Settings are the asset found as `project.toml`, in a
project and in a pack. The pack source reads the pack beside the program (`Contents/Resources/game.spfxpack` in a
macOS app, else `game.spfxpack`): the file is mapped or read once, and every entry is checked before use.

**The pack.** A damaged one is reported and the program doesn't start: `spfx_app_create` returns NULL and `spfx_run`
returns 1. If there is none, a program starts without assets, as a plain C program may want. With `needs_pack`, which the
player sets, that is an error too, naming the file and the folder it belongs in.

**Broken assets.** What couldn't be loaded is reported once, by whoever knows the reason: the importer, or the source.

**Broken scripts.** Scripts are loaded one by one, so a broken one keeps none of the others from running. One that broke
while in use goes on with its last good version. A scene that couldn't get one of its scripts starts over once that
script is mended, because only then can it be attached. Nothing else starts a scene over.

**Late settings.** The program waits 10 s for `project.toml`, then says so and starts with the defaults. The settings apply
when they arrive, and the project's first scene is loaded unless the program chose one itself.

## 4. Programs

| Program | What it is |
|---|---|
| `player` | `spfx_run` with everything at its default: runs the pack beside it. The export copies this one. |
| `spfx` | the command line: `new`, `check`, `cook`, `pack`, `export`, `run` and every document command |
| `editor` | the editor, a normal `spfx_run` program with `manual_views`, built on public headers only |

A plain C program that works on a project folder opens it with `spfx_project_open`, passes
`spfx_project_source(project)` as `assets` and links `libspfx_tools`. Shipped, it passes nothing and finds its pack.

## 5. The Phase 1 editor

`programs/editor/` has two halves that only meet in `session/session.h`, so that the look can change without touching
the logic:

* **`session/`**: the open project, commands, selection, the two worlds, play state, the viewport camera, picking and
  dragging, the log, pending live changes. It draws nothing and is tested without a window.
* **`look/`**: everything seen, owned by the design owner. Components, then one screen built three ways.

The screen is the scene screen: outline, viewport, properties, play controls and problems, on a real project. The three
ways (`docs/design.md`) run in the same program on the same session, chosen with `--look=canvas|bench|pages` and
switched live with a key, so the same content can be seen in each. All three stay (`docs/decisions/0004-three-arrangements-of-one-editor.md`).
The event sheet has a plain working view made of the same components; its real design comes with its panel.

The session holds two worlds:

* the **edit world** follows the open scene through `spfx_project_link` and never ticks;
* the **play world** is the app's own. Play cooks the open scene from the documents, unsaved edits included, and calls
  `spfx_load_scene`; Stop empties the world. Pause and Step are the app's.

Every change goes through a command or `spfx_doc_begin` … `spfx_doc_commit`, so all of it undoes. Dragging a number is one
step. The viewport draws with an editor camera of its own (pan, zoom, orbit) or the scene's camera while playing.
Clicking selects by ray against sprite rectangles and mesh bounds; dragging moves the selection on the view plane.

Errors from every source are collected as one line each: what, where, and what to do. Choosing one selects the entity, or
opens the sheet row, or the script at its line in the person's own editor.

## 6. Tuning while playing

The properties of the selected entity show the play world's live values while the game runs. Changing one writes to the
play world at once, without a restart, and marks it as pending. Pending values are listed together, with what they were
before: keep one, keep all (one undo step in the documents) or discard. Script fields and components work the same way,
because a script is a component.

The interface is `include/spfx/tools/inspect.h`. A plain C program gets the same through `libspfx_tools`:
`spfx_tune_panel` is a panel over the running game, opened with F1, that lists every field with a range, of components
and scripts, and writes kept values to the project. Changed values are applied again when a scene restarts, so tuning a
jump survives the player's death. A C game therefore puts its feel values in a component of its own schema rather than in `#define`s.
