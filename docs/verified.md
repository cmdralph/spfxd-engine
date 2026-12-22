# Verified facts

Each entry was tested or read in the pinned source on the date shown. Anything not confirmed says `UNVERIFIED`.

## Graphics (22 December 2026)

* One Slang shader rendered identical images through SDL's GPU API (Vulkan), OpenGL 4.1 and OpenGL ES 3,
  headless on Linux software drivers with SDL's `offscreen` video driver.
* Path: Slang → SPIR-V 1.0 (`-matrix-layout-column-major`) → SPIRV-Cross for MSL and GLSL. Slang's own GLSL
  ignores the 4.10 target. SPIRV-Cross flags: `--version 410 --no-es --no-420pack-extension --fixup-clipspace`
  or `--version 300 --es --fixup-clipspace`.
* GLSL 4.10 output loses its binding numbers: bind by name. ES 3.0 matches shader stages by name and the
  generated names differ, so linking fails without `--rename-interface-variable`.
* SDL's Vulkan backend exposes only 4 KB per uniform slot. The GPU API has no timing queries and no bindless
  textures, and doesn't support the iOS Simulator.
* GitHub's hosted Mac runners can run SDL's Metal backend on their virtual GPU. Metal shader validation
  reports false errors there, so it stays off.
* Slang ships without its 150 MB LLVM library, leaving about 44 MB. It still needs `slang-glslang`.

## Scripting and physics (22 December 2026)

* Luau embeds from C with `LUAU_EXTERN_C=ON`. Errors are then raised with `longjmp`, so a binding must not hold
  a lock or unfreed memory when it raises.
* Luau doesn't validate bytecode. Never load it from a project.
* If scripts declare fields through one typed function and annotate `self` with `typeof` its result, strict
  mode catches misspelled fields.
* 10,000 units with their own scripts took about 2 ms per tick on a slow server core. Native code generation
  barely helped.
* Box3D 0.1.0 has no general continuous collision between moving bodies, and its mesh shapes are static only.
  Locked to a plane it handled 2D correctly at about 6× the cost of Box2D.

## Everything else (22 December 2026)

* HarfBuzz doesn't handle text direction or line breaking. SDL has no menu bar API. `stb_image` isn't safe for
  untrusted files.
* RAD Debugger's `src/ui` is the best reference for a dense custom UI in C.
* Changing a macOS app bundle breaks its signature. Godot's `editor/export/codesign.h` shows that ad-hoc
  signing works from any system.
* macOS blocks downloaded games unless the developer has a paid Apple Developer ID and notarizes them.
