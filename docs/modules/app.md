# App, assets and programs

`src/app` joins every module into a running program. `src/assets` keeps cooked data ready to draw. `programs/`
holds the three programs. Public interface: `include/spfx/{app,input,render,app_ui}.h`; private: `src/assets/assets.h`.

## 1. One update

`spfx_run` is a loop around `spfx_app_update`, which does this in order:

1. Wait for the frame slot (`gfx_frame_begin`), then take in window and input events, so input is as fresh as possible.
   Each event goes to the UI first; what the UI doesn't take goes to the game's `event` callback and the actions.
2. `ast_update`: finished loads and changed assets. Changed scripts go to `spfx_scripts_load`, changed settings to the
   input map, both between ticks. A changed scene is not reloaded under a running game; it is said once.
3. Ticks: add the elapsed time (at most 0.25 s) and run one tick per tick length:
   `spfx_world_tick_begin` → `tick` callback → `spfx_scripts_tick` → `spfx_world_tick_end`.
4. Frame: `spfx_world_frame_begin(alpha)` → `frame` callback → `spfx_scripts_frame` → `spfx_world_frame_sync` → views →
   UI → `spfx_world_frame_end` → `gfx_frame_end`.
5. A requested scene replaces the world's contents once every asset it needs has arrived.

A steady update allocates nothing. Without a visible window the loop still ticks but doesn't draw; it then sleeps to
keep pace. A program with no tick, frame or animation of its own, such as the editor at rest, sleeps until an event or
until the time the UI asked for.

**Input edges.** Each key, button and action keeps two counters of presses and releases since the last tick and since
the last frame. `pressed` in `tick` sees everything since the last tick even if a key went down and up between two
ticks, and a second tick in the same update sees none of it again.

**Views.** `spfx_render_view` queues a view for this frame. The automatic view of the active camera comes first,
under the rules in `render.h`. All views and then the UI draw into the same window image; the first one clears it.

**Failure.** No graphics: one message naming what was tried, and exit code 1. A lost device: reported, drawing stops,
the game goes on ticking. A missing scene: reported, the world stays empty.

## 2. Input map

Built from the settings payload. An action is held while any binding is; its strength is the largest of them. Sticks
have a round dead zone of 0.15, rescaled so that motion starts at 0. Focus loss releases everything. Text typed in a UI
field never triggers actions, because the UI takes those events.

## 3. Assets

Each asset is an entry found by ID: state, version and the value for its type. The source is asked every update for
entries still loading. Placeholders: a white pixel for an image not named, a magenta checkerboard for a missing one, no
mesh, a plain material. A new version is uploaded beside the old one and swapped when complete. `ast_preload` follows the
dependency lists of blobs. The pack source reads the pack beside the program (`Contents/Resources/game.spfxpack` in a
macOS app, else `game.spfxpack`): the file is mapped or read once, and every entry is checked before use.

## 4. Programs

| Program | What it is |
|---|---|
| `player` | `spfx_run` with everything at its default: runs the pack beside it. The export copies this one. |
| `spfx` | the command line: `new`, `check`, `cook`, `pack`, `export`, `run` and every document command |
| `editor` | the editor, a normal `spfx_run` program with `manual_views`, built on public headers only |

A plain C program that works on a project folder opens it with `spfx_project_open`, passes
`spfx_project_source(project)` as `assets` and links `libspfx_tools`. Shipped, it passes nothing and finds its pack.

## 5. The Phase 1 editor

One window, fixed arrangement: menu bar on top; scene tree left; viewport in the middle with the event sheet as a second
tab; inspector right; log below. It holds one project, its commands and two worlds:

* the **edit world** follows the open scene through `spfx_project_link` and never ticks;
* the **play world** is the app's own. Play cooks the open scene from the documents, unsaved edits included, and calls
  `spfx_load_scene`; Stop empties the world. Pause and Step are the app's.

Every change goes through a command or `spfx_doc_begin` … `spfx_doc_commit`, so all of it undoes. Dragging a number is one
step. The viewport draws with an editor camera of its own (pan, zoom, orbit) or the scene's camera while playing.
Clicking selects by ray against sprite rectangles and mesh bounds; dragging moves the selection on the view plane.

Errors from every source land in the log as one line each: what, where, and what to do. Clicking one selects the
entity, or opens the sheet row, or the script at its line in the person's own editor.
