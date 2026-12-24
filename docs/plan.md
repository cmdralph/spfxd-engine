# Plan

What the engine must become. `architecture.md` says how it is built, `progress.md` how far it is.

## Goal

A complete 2D and 3D game engine with two equal ways in: an editor where a beginner builds, plays and exports
a finished game without writing code, and a C library for programmers who may never open the editor. Fast,
lightweight and minimal: few systems that each go deep, many quality-of-life features, good enough to ship real
games. The standard to beat is Godot and Unity on what people feel every day: how fast it opens, how quickly an
idea becomes playable, how clear the errors are, how little gets in the way. Every design should know how they
do it, what annoys people about it, and why this is better.

## Fixed decisions

**Foundation**
* One repo, build, version and release for runtime, tools, editor, exporters, templates, proof games, docs, tests.
* C17, SDL3, CMake, Ninja, Clang on every platform. C++ only in dependencies and thin shims.
* Editor and library: macOS 14+ (Apple silicon), Windows 10+, Linux (x86-64); also build for ARM64 Windows and
  Linux. Games also export to the web and Android, and to iOS as experimental. So everything is callback-driven,
  file access is async, and the job system works with zero threads.
* Two libraries: a small runtime that ships in games, and a tools library. The editor uses only public headers.
* No global state; several worlds run side by side. Every edit is a command with an inverse. One schema.
* Projects are diff-friendly TOML with stable IDs: moving or renaming a file never breaks a reference. Exported
  games use a packed binary format.
* Scenes are trees of entities with densely stored components. Transforms are always 3D; 2D is layers on top.
* Logic and physics share one fixed tick (60 Hz) with interpolated rendering, plus a per-frame hook.
* `spfx_` prefix, generational handles, zero means none or default. A tiny complete game (move, collect coins,
  keep score) takes about 40 lines of C, and fewer of Luau.

**Graphics**
* One small graphics layer, two backends: SDL's GPU API (Vulkan on Windows and Linux, Metal on macOS) and our own
  OpenGL (4.1 core on desktop, WebGL 2 / ES 3.0 elsewhere). Both support every feature; no compute shaders in v1.
* Shaders are written once in Slang and compiled offline. Games ship without a shader compiler.
* One forward renderer for 2D and 3D. Sprites are 2D layers, or objects in the 3D world sharing its depth, lights
  and shadows. Pixel art is pixel-perfect with an orthographic camera; in perspective, edge-antialiased sampling
  is used and the editor says so.

**Gameplay**
* Scripting is Luau only, interpreted. Hot-reloadable C modules cover the rest.
* No-code logic is ready-made behaviors plus event sheets, not node graphs. Sheets compile to readable Luau;
  converting a sheet to a script is one-way.
* Box2D for 2D and Box3D for 3D, behind one set of concepts and names.
* Networking is server-authoritative, with synced properties marked in the schema.

**UI and editor**
* One custom UI toolkit in C for the editor and in-game UI. It redraws only when something changes. All styling
  comes from design tokens.
* One design everywhere with each system's manners: menu bar, shortcuts, fonts, accent colour, dark mode, IME,
  reduced motion, keyboard and screen-reader support.
* One calm, minimal, carefully designed product. No beginner mode: advanced tools appear when relevant.
* Play runs a copy of the world inside the editor, and the user chooses which live changes to keep. Projects with
  C modules play in a separate process.
* A new user plays a template within two clicks and exports their own changed version within ten minutes.

**Safety**: other people's projects are untrusted. Scripts are sandboxed with time and memory limits and touch
storage only through the save API. C modules need explicit trust per project. Every parser is fuzzed. No
telemetry, and no network use without asking.

**Out of scope**: consoles, hardware ray tracing, anything that must be hosted, the editor on phones or in a
browser.

## Features

* Create: prefabs, materials, tilemaps with auto-tiling, sprite slicing, skeletal and sprite animation, a
  timeline, particles, 2D and 3D lighting, character controllers, navigation, input mapping, audio mixing,
  in-game UI, saves, localization, a script editor with autocomplete, templates, placeholder art and sounds.
* Comfort: hot reload for everything, autosave, command palette, frame stepping, debug drawing, profiler, offline
  docs, one-click export, project upgrades with a backup.
* What matters most beyond the basics:
  * Plain-English errors that jump to the entity, sheet row or script line responsible.
  * "What changed this?" on any property: which script, sheet row or behavior last wrote it.
  * Smart import: a sprite sheet proposes its grid, numbered images become an animation, glTF becomes a prefab.
  * Game feel built into behaviors: coyote time, jump buffering, hit-stop.
  * Every value behind that feel can be tuned while playing, in the editor and in a C program, and then kept.
  * Copy and paste entities as text, find every use of an asset, a pre-export check for real problems.

## Phases

1. **Prototype.** One project opens in a bare-bones editor and in a plain C program, showing a lit sprite and a 3D
   mesh together on both backends, with a hot-reloading script, a working event sheet and a running macOS export.
   The same commit passes on Linux and Windows. Ends with three clearly different directions for the editor, shown as
   the same real screen running in the engine. All three stay (`decisions/0004-three-arrangements-of-one-editor.md`):
   that screen is finished completely in each and shown again before any other panel is built.
2. **2D platformer.** 3. **3D third-person game.** 4. **Pixel art in a 3D world.**
5. **Production quality.** Every budget met, docs complete, crash recovery survives killing the editor at random
   moments, first run works from a clean install on each platform.

Each game is small but finished: title screen, three levels, saves, sound, gamepad support, an ending. Each is
built twice, once only in the editor and once only in C, and exported to all three desktop systems.

Later parts, in order, each behind a build flag until finished: web, networking, large worlds, high-end lighting,
packages and Luau editor plugins, mobile, replay. Nothing in phases 1–5 may block them.

* Web: the platformer plays in headless Chromium.
* Networking: a four-player co-op arena stays playable at 150 ms latency and 5% packet loss.
* Large worlds: crossing 16 × 16 km at 100 m/s never takes more than 25 ms for a frame.
* Lighting: lightmaps from our own path tracer, probes, ambient occlusion, reflections, fog, temporal
  anti-aliasing.
* Mobile: the platformer plays by touch in the Android emulator, and the iOS project builds.
* Replay: rewind the last 30 seconds, and bug reports that replay a session.

## Our own C library

The pass between phases 1 and 2, before the project format is frozen, because the way numbers are printed ends up in
saved files. Engine, tools, editor and games stop using the system's C library on every platform. The portable parts of
[lib-spfxd](https://github.com/cmdralph/lib-spfxd) take its place (MIT, commit `1acdc4916d16`).

**Done means**
* None of that code includes a header of the system's C library or calls one of its functions, and the build fails if
  that changes. Only the platform module may, to talk to the system where SDL can't. `memcpy` and its like that the
  compiler inserts by itself may stay.
* The portable parts are a base module here, with their tests and the source commit: reading and printing numbers,
  formatting, strings, sorting, maths. The allocator comes along only if it measures better. Every name has our prefix.
  System calls, program start and the dynamic linker stay out.
* SDL, the inside of Luau, other dependencies and graphics drivers keep the system's library. No process ever loads two.
* Simulation gives the same bits on every platform, on processors with and without FMA. So does the maths of scripts, as
  far as Luau allows it without a patch. A test compares exact results on all of them.
* Rendering, animation and particles have fast versions of the trigonometry with a stated error.
* Measured before and after. What gets slower in a hot path is fixed in our version. All budgets still hold.
* Nothing is pushed to lib-spfxd without the owner's yes.

**Known before the start** (read in its documentation and in the sources, not tried yet)
* It was written for 64-bit Linux. `long` has 32 bits on Windows, and `long double` is a plain `double` there and on
  Apple silicon, 80 bits on x86-64 Linux and 128 on ARM64 Linux. Every use of either has to go or be checked.
* Clang joins `a * b + c` into one FMA instruction on ARM64 and not on x86-64, and nothing in the build says otherwise.
  Simulation, Luau and the physics libraries need `-ffp-contract=off` before any result can match.
* `exp`, `log`, `pow` and `atan` are correctly rounded, so they can't differ. `sin`, `cos` and `tan` are only close to
  it (0.6 ulp) and have to take the same steps everywhere.
* Luau: the functions in `math` can be replaced by ours, with `disabledBuiltins` so that the compiler neither inlines
  nor precomputes the old ones. What that costs has to be measured. The operator `^` and `vector.angle` call the system's
  `pow` and `atan2` directly, so they need another way or stay the documented exception.
* SDL's own headers include some of the system's. The check therefore looks at the includes we write and at the
  functions our object files ask for.
* The tests and benchmarks follow too. Only those that compare with the system's library may still call it.

## Budgets

Measured under sustained load on a fanless M5 MacBook Air. A change needs a measurement that justifies it.

* Editor usable in 1 s, 350 MB with a proof game open, under 0.5% of a core with no redraws when idle.
* 60 fps with 50,000 moving lit sprites, or with 5,000 visible meshes and shadows, at 1080p.
* 10,000 scripted units in 2 ms per tick; 100,000 particles in 2 ms.
* Script changes live in 100 ms, shader changes in 500 ms.
* Empty game: 15 MB on disk, 80 MB of memory, 5 MB compressed on the web.
* No engine heap allocations in a steady frame. Luau has its own pool, with collection capped at 1 ms per frame.

## Testing

* Fixed scenes render offscreen and are compared with approved images and between backends.
* A gallery shows every widget in every state, theme and scale, and is part of the image tests.
* The editor is driven from the command line: run commands, simulate input, dump the UI tree, take screenshots.
* Each phase ends with common tasks timed in this editor against its budgets, reporting misses as plainly as hits. No
  other editor is downloaded or installed to compare with. What is said about others comes from their public
  documentation and is marked as read, not measured.
* CI runs only on pull requests, one short job per platform, on software drivers.
