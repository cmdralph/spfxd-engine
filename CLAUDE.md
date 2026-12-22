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
