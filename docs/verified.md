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

## Graphics on a real Mac (22 December 2026, Apple M5, macOS 27.3)

* One Slang shader (textured, lit, depth-tested cube) gave byte-identical 512 × 512 images through SDL's Metal
  backend and Apple's OpenGL 4.1, with Metal API and shader validation clean.
* That needs `FLIP_VERTEX_Y` and `FIXUP_DEPTH_CONVENTION` in SPIRV-Cross for GLSL, and `glFrontFace(GL_CW)` where
  Metal uses counter-clockwise. Render targets then have the same row order on both backends.
* For MSL, `MSL_ENABLE_DECORATION_BINDING` keeps Slang's binding numbers, which is what SDL expects.
* Column-major matrices with `mul(M, v)` in Slang read correctly on both. The GLSL says `row_major`; that's right.
* Compiling Metal source costs about 0.1–0.3 s per shader the first time (measured on a busy machine), and about
  1 ms on later launches, because macOS caches it per program. Eight in parallel took 0.35 s. So keep shader
  variants few and create them in parallel.
* SDL's Metal backend needs the `cocoa` video driver; `offscreen` finds no GPU backend. No visible window is needed.
* `slangc` warns that SPIR-V 1.0 is old (E50011). The output is correct.

## Text on a real Mac (22 December 2026)

* FreeType and HarfBuzz on `SFNS.ttf` match CoreText's glyph shapes and line widths at 13 and 16 px. Blend coverage
  in display space, not linear light, and raise it by `a + a(1 − a)k` with k ≈ 0.5 to match Apple's weight. Linear
  blending makes dark text on light far too thin.
* The `opsz` axis must follow the point size, or large text gets small-text spacing.
* The system's Chinese font (PingFang) stores outlines only in Apple's `hvgl` table. FreeType reads it through
  `libhvf`, which exists from macOS 15.4, so it's linked weakly.
* One fallback font per run isn't enough: PingFang has no Japanese kana. Choose fallback per grapheme cluster.
* SDL delivers composition and commit correctly through macOS's text input protocol, and reports the candidate
  window position given to `SDL_SetTextInputArea`. `UNVERIFIED`: a real Japanese input method, and dead-key accents,
  which need a focused window.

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
