# SPFXD Engine

A 2D and 3D game engine with two equal ways in: an editor that needs no code, and a C17 library that needs no
editor. Both work on the same projects.

It is in early development and not ready for games yet. See [the plan](docs/plan.md),
[the architecture](docs/architecture.md) and [what works today](docs/progress.md).

## Build

You need Clang, CMake 3.25 or newer, and Ninja. ccache is optional and makes rebuilds faster. The first build
downloads and compiles the pinned dependencies.

```bash
cmake --workflow --preset check
```

On macOS and Linux, `./dev` lists the everyday commands.

## Licence

MIT. Dependencies keep their own licences, listed in [deps/deps.json](deps/deps.json).

A build writes all their texts to `Licenses.txt` in its folder, such as `build/dev/Licenses.txt`. A C program that
links the library has to go out with that file; an exported game has it inside, and `spfx licenses` prints what
`spfx` itself contains.
