# Handoff

State at the end of Phase 1, 22 December 2026. What each part can do is in `docs/progress.md`, the goals are in
`docs/plan.md`, the rules in `CLAUDE.md` and `docs/architecture.md`. This file only says where to go on.

## Where things stand

Phase 1 is built: the sample project Lantern Hollow opens in the editor and in a plain C program, with lit sprites
and 3D models together on Metal and OpenGL, a script and event sheets that change while the game runs, and an export
for macOS. All of it is on the branch `phase-1`, pull request 3.

**The next step is the owner's:** pick one of three arrangements of the editor, and approve the phase.

## Start here

```
./dev build program_editor && build/dev/bin/editor examples/lantern
```

Cmd+1, Cmd+2 and Cmd+3 switch between Canvas, Workbench and Pages. `docs/design/directions.md` says what each is good
at. The game alone: `./dev build example_lantern && build/dev/bin/lantern examples/lantern`.

## After the choice

1. Write what was turned down, and why, into `docs/rejected.md` the same day.
2. The design owner finishes the chosen screen completely and it is shown again. No other panel is built before that.
   What is still missing on it is at the end of `docs/design/directions.md`.
3. Remove the two other arrangements from `programs/editor/look/`, unless the owner wants to keep a part of one.
4. Then Phase 2, the 2D platformer. Freeze its shared headers and formats first.

## Decisions waiting for the owner

* The arrangement of the editor. Recommended: Canvas.
* The project format, before anything depends on it. With it: a unit and a range for variables of event sheets
  (recommended), a list of earlier names for them, so that values in scenes survive a renaming (recommended), and the
  git merge driver.
* A bundled font with several weights (recommended). It costs a download and makes programs larger.
* A public way in SDL to draw straight from upload memory. It would save about 30 MB in games where things move.
* Whether GitHub may keep a Windows build as a download, so that the check on the PC needs no compiler.

## Not tested by anyone

* A visible window with a real mouse, keyboard or controller. Every test uses a hidden one.
* A real input method (Japanese, Chinese) and accent keys.
* Any graphics card but Apple's. Vulkan and OpenGL ES have only run on software drivers.
* Windows by a person: `docs/checks/phase-1-windows.md`, 15 minutes.
* The web build, and fuzzing for longer than a minute per parser and run.
* Speeds on a quiet machine. Those in `docs/benchmarks.md` are upper bounds.

## Traps

* `./dev test` builds only the tests it runs. The tests of the editor see private headers that the editor's own
  program doesn't, so build `program_editor` too after changing `programs/editor`.
* The limit for a test program is 60 seconds, and GitHub's machines draw without a graphics card, 30 ms a picture.
  Editor tests draw every tenth frame for that reason. Split a program rather than raise the limit.
* Tests wait by the clock, never by counting updates, and never measure speed. That belongs in `bench/`.
* A name added to a hand-written public header has to be added to `tools/schemagen/names.c` too.
* `tests/script_tools/test_compile.c` holds a hash of a compiled script. It changes with Luau or with
  `walker.luau`, and has to be the same on every system.
* GitHub's Macs have no OpenGL that draws correctly, so OpenGL on macOS is only tested on a real Mac.
* GitHub sometimes has no Mac free for a quarter of an hour. A "cancelled" macOS check then says nothing.
* `references/` for the owner's example pictures doesn't exist yet. It must never be committed.

## Commands

`CLAUDE.md` lists them. The sanitizers aren't part of `./dev check`: run `./dev asan` and `./dev tsan` before a pass
ends. On a quiet Mac all programs keep their limit of a minute under `tsan`. On a busy one the slow ones (`slice`, the
four `*editor` programs, `session`, `document`, `text`, `ui_gallery`, `world`, `fuzz_sheet`) may not: run those
directly from `build/tsan/bin`, in the main folder and with `SPFX_TEST_OUTPUT` set to a folder.
