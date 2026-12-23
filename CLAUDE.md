# SPFXD Engine

A 2D and 3D game engine in C17: an editor that needs no code and a library that needs no editor, on the same
projects. Read `docs/architecture.md` before changing anything, and `docs/progress.md` for the current state.

## Commands

```
./dev check          configure, build and test everything (what CI runs)
./dev build [target] build only
./dev test [regex]   run the tests whose names match
./dev asan           everything again with address and undefined-behaviour sanitizers
./dev tsan [regex]   the same with the thread sanitizer
./dev bench [regex]  measure the promised speeds in a release build, one after another
./dev schema         regenerate the code that comes from schema/*.toml
./dev fmt            format changed files
```

`./dev` takes a machine-wide lock, so only one heavy job runs at a time. Never call `ninja` around it.
Without a POSIX shell: `cmake --workflow --preset check`.

## Rules

* C17 and Clang everywhere. C++ only in `deps/` and in thin `*_shim.cpp` files.
* Follow the module order and conventions in `docs/architecture.md`. No mutable globals.
* Zero warnings, sanitizer errors or graphics validation errors.
* No stubs, TODOs, skipped tests or loosened tolerances. Unfinished work stays on a branch.
* Files stay under about 800 lines. Split by responsibility.
* Every parser of outside data gets a fuzz target, and a test for damaged input.
* Every behaviour change gets a test, including the failure path.
* A visible change is checked by looking at a screenshot of the running program.
* Look at a new reference image before approving it. Never regenerate references to make a test pass.
* New runtime dependencies, project-format changes and dropped features need the owner's approval.

## Look and feel

Look and feel matter as much as the code. Passing tests says nothing about them, and "it works" isn't done.

* One design owner (an Opus agent) decides how the editor, the templates and the games look and move, and keeps
  `docs/design.md`. Everyone else builds with its components and tokens and never invents styling: no colours,
  sizes, icons or motion of your own. If a component is missing, ask the design owner for it.
* Judge visuals by using the running program and looking at it full size, next to anything in `references/`.
  Find the weakest part, fix it, and look again, for several rounds. Note each round's weakest part and its fix.
* `references/` holds the owner's example pictures. It lies in the main checkout only and stays out of git, because
  this repository is public and the pictures may be other people's work.
* What the owner rejects goes into `docs/rejected.md` with the reason, the same day. Read it before designing
  anything. Never bring a rejected idea back unless the owner asks for it.
* The editor keeps three arrangements, Canvas (the default), Workbench and Pages: `docs/decisions/0004-*.md`. The scene
  screen is finished completely in all three, in that order, and shown to the owner again before any other panel is
  built. What can be done in one can be done in all, with the same shortcut and words.
* Values that shape how a game feels (speeds, gravity, jump height, coyote time, camera lag, shake, hit-stop,
  timings) are named fields with a unit and a range, never numbers buried in code. They can be changed while the game
  is running, take effect at once, and can be kept or discarded.

## Style

* `.clang-format` decides layout. Public names are `spfx_snake_case`, constants and macros `SPFX_UPPER_CASE`.
  Private names drop the prefix and use the module's: `gfx_`, `ui_`, `wld_`.
* A public header explains each function in one or two sentences, saying what happens on failure.
* Comments say why, not what.
* User-facing messages are plain English: what went wrong, where, and what to do about it.

## Git

* Conventional Commits, one finished concern each, with the reason in the body.
* Work lands on an integration branch, then on `main` through one pull request per pass once CI is green.
* `docs/progress.md` changes with every commit that finishes something.
