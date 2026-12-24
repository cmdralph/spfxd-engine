# Handoff

State of 24 December 2026, with the scene screen finished in all three arrangements. What each part can do is in
`docs/progress.md`, the goals are in `docs/plan.md`, the rules in `CLAUDE.md` and `docs/architecture.md`. This file
only says where to go on.

## Where things stand

Phase 1, the prototype, is approved and on `main`: the sample project Lantern Hollow opens in the editor and in a plain
C program, with lit sprites and 3D models together, a script and event sheets that change while the game runs, and an
export for macOS.

On the branch `editor-screens` (pull request 4) the scene screen is finished in Canvas, Workbench and Pages, each judged
in several rounds (`docs/design/rounds.md`). All three are shown before any other panel is built.

## Start here

```
./dev build program_editor && build/dev/bin/editor examples/lantern
```

Cmd+1, Cmd+2 and Cmd+3 switch between Canvas, Workbench and Pages. `docs/design/directions.md` says what each is good
at, `docs/design/actions.md` everything that can be done, with its keys. The game alone:
`./dev build example_lantern && build/dev/bin/lantern examples/lantern`.

## Next

1. Show the three screens. What is rejected goes into `docs/rejected.md` the same day.
2. Then the system's C library goes, in favour of lib-spfxd: "Our own C library" in `docs/plan.md` says what
   done means and what is known. It comes before the project format is frozen. Pushing anything back to lib-spfxd needs
   a yes first.
3. Then Phase 2, the 2D platformer. Freeze its shared headers and formats first. Designs for physics and sound are
   written on two local branches (`worktree-agent-a8f0cebb4ea54cea9`, `worktree-agent-a54298425aeff01a0`) and wait for
   decisions.

What the design owner still finds weakest: in Canvas at 900 x 700 the open outline and the card take two thirds of the
width, and at 900 x 600 with the outline pinned the card hides half of the fox; in the Workbench at 900 x 700 the fox is
out of view when the game starts, because a camera has no least width yet; in Pages at 900 x 700 a long page has to be
scrolled.

## Open decisions

* The project format, once our own number printing is in and before anything depends on it. With it: a unit and a range
  for variables of event sheets (recommended), a list of earlier names for them, so that values in scenes survive a
  renaming (recommended), and the git merge driver.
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
* The view follows one thing, and one function decides which (`followed_in` in `programs/editor/look/view.c`).
  `look_need` says what has to hold of a new view, and `look_nearest` finds one (`view_find.c`). Change those rather
  than add a case.
* The limit for a test program is 60 seconds, and GitHub's machines draw without a graphics card, 30 ms a picture.
  Editor tests draw every tenth frame for that reason. Split a program rather than raise the limit.
* Tests wait by the clock, never by counting updates, and never measure speed. That belongs in `bench/`.
* `desk_do` in the editor's tests presses the action's key and fails if it has none. Use `look_ask` for those.
* `tests/view_editor/wander.c` does things at random and asks what `design/canvas.md` promises. After a change of
  how the view is kept, try thousands more than the few it runs with, in several processes at once:
  `SPFX_WANDER_SEEDS="600000 100" build/dev/bin/test_view_editor as_many_walks`.
* A file that is put back with its old date isn't built again, so the program keeps the version before. `touch` it.
* A name added to a hand-written public header has to be added to `tools/schemagen/names.c` too.
* `tests/script_tools/test_compile.c` holds a hash of a compiled script. It changes with Luau or with
  `walker.luau`, and has to be the same on every system.
* GitHub's Macs have no OpenGL that draws correctly, so OpenGL on macOS is only tested on a real Mac.
* GitHub sometimes has no Mac free for a quarter of an hour. A "cancelled" macOS check then says nothing.
* `references/` for example pictures doesn't exist yet. It must never be committed.

## Commands

`CLAUDE.md` lists them. The sanitizers aren't part of `./dev check`: run `./dev asan` and `./dev tsan` before a pass
ends. Long programs run in parts (`parts_<name>` in `tests/CMakeLists.txt`). If one still reaches the minute under
`tsan`, look at what else the Mac is doing first, then give it another part.
