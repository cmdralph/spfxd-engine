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
* `slangc` warns that SPIR-V 1.0 is old (E50011). The output is correct. Called as a library, the warning is
  switched off with the value `"50011"`; `"E50011"` does nothing.
* Slang as a library: about 0.7 s to load, 0.5 s for the first shader, 20 ms for each later one (busy machine).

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

## Signing macOS programs without Apple's tools (22 December 2026, macOS 27.3)

* Our signer's output passes `codesign --verify --deep --strict` and runs on Apple silicon. It has only run on macOS.
* Code directory 0x20400 with SHA-256, pages of 16 KB for arm64 and 4 KB for x86_64. The signature starts on a
  16-byte boundary and `__LINKEDIT` ends exactly where the file ends.
* Hash slots: 1 `Info.plist`, 2 requirements, 3 `CodeResources`, 5 entitlements as XML, 7 as DER. `CodeResources`
  needs only `files2`, `rules` and `rules2`.
* Plain files directly in `Contents/` or `Contents/MacOS/` can't be signed. Game data belongs in `Resources/`.
* `UNVERIFIED`: macOS is said to kill a signed program whose file was overwritten in place. Write a new file.

## Drawing on Linux without a graphics card (22 December 2026)

* Mesa's software drivers (llvmpipe, lavapipe) pass every drawing test on Vulkan, OpenGL and OpenGL ES in CI. Blended
  colours on 8-bit targets are up to 1.1 levels of 255 off, where graphics cards stay within 0.55.

## Apple's software OpenGL (22 December 2026, macOS 15 on GitHub, macOS 27.3)

* Macs without a graphics card, such as GitHub's, draw OpenGL with "Apple Software Renderer". It loses triangles that
  reach past the view, whole or in part. Of 2,000 random triangles on a 64 x 64 target, drawn by 60 lines of plain
  OpenGL, 94 came out clearly smaller than on an M5, and about 450 with perspective. Scissors make it worse. The
  engine can't work around that, so GitHub's macOS check draws on Metal only and OpenGL is tested on real Macs.

## Building on Windows (22 December 2026)

* Visual Studio 2026's C++ headers refuse Clang older than 22. GitHub's Windows image has LLVM 20 on its path, so
  the build uses the Clang that ships inside Visual Studio.
* `SystemParametersInfo(SPI_GETHIGHCONTRAST)` fills in `lpszDefaultScheme`, which Microsoft's page says to free with
  `LocalFree`. With that call our tests ended with a damaged heap (0xc0000374) on Windows Server 2025, in the one that
  reads the settings several times. The address sanitizer saw no fault of ours. Firefox and .NET never free it, and
  neither do we now.
* Clang's address sanitizer works with the static runtime and libraries that aren't sanitized, if the C++ code is
  compiled with `_DISABLE_STL_ANNOTATION` and the folder of `clang_rt.asan_dynamic-x86_64.dll` is on the path.

## Watching folders on macOS (23 December 2026)

* FSEvents hands over its paths and flags in memory that the kernel maps for them, not from malloc (`malloc_size` is 0,
  and each batch of paths begins 0x14 bytes into a page). The thread sanitizer keeps what it knew about the address, so on rare occasions
  it reports a race with whoever had it before. `watch_mac.c` copies both out without it.

## Everything else (22 December 2026)

* HarfBuzz doesn't handle text direction or line breaking. SDL has no menu bar API. `stb_image` isn't safe for
  untrusted files.
* RAD Debugger's `src/ui` is the best reference for a dense custom UI in C.
* Changing a macOS app bundle breaks its signature. Godot's `editor/export/codesign.h` shows that ad-hoc
  signing works from any system.
* macOS blocks downloaded games unless the developer has a paid Apple Developer ID and notarizes them.
