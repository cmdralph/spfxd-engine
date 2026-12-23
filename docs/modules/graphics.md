# Graphics and rendering

> The whole design. The headers declare only what is built so far.

How `src/gfx`, the shader cooker and `src/render` work. Headers are the reference for signatures; this file
holds the model, the rules, the formats, the limits and what happens when things fail. Facts marked
UNVERIFIED have not been run.

## 1. Parts

| Part | Files | May use |
|---|---|---|
| Graphics layer | `src/gfx/gfx.h` and two backends | base, platform |
| Shader container | `include/spfx/shader_format.h`, reader in `src/gfx/container.c` | base |
| Shader cooker | `tools/shader/` (Slang, SPIRV-Cross) | base sources only, never `libspfx` |
| Engine shaders | `shaders/*.slang` | the `spfx` module (`shaders/spfx.slang`) |
| Renderer | `src/render/` | everything up to assets |
| Public surface | `include/spfx/render.h`, `mesh_format.h` | public headers |

The UI draws through `gfx` with its own shaders, cooked by the same cooker. It does not use the renderer.

Three ideas carry the design:

1. **A thin, explicit `gfx`**: buffers, textures, shaders, pipelines, passes, one draw call. It offers only
   what every target including WebGL 2 can do, so nothing above it asks which backend is running.
2. **One renderer with a fixed list of passes**, not a render graph. Its input is a plain list of sprites,
   meshes and lights, so it is tested without a world.
3. **Materials are one function.** A user changes how a surface looks; the engine owns everything else.

## 2. The model of gfx

- One `gfx_device` per process serves every window and world. It is created before any window, and tells the
  platform which SDL window flags to use.
- Handles are generational. Zero is none. A dead handle is reported once and the call does nothing.
- A **frame** is `gfx_frame_begin` .. `gfx_frame_end`. At most 2 frames are unfinished at once; `begin` waits
  for the older one. This works without any window (tests, export tools). On the web it never blocks.
- Data moves only **between passes**: `gfx_stream` for this frame's vertices and instances, `gfx_*_write` for
  everything else. Writes are also allowed outside a frame (loading) and are then submitted at once.
- A **pass** has at most one colour and one depth attachment, each cleared, kept or discarded. Passes do not
  nest. Bindings start empty in every pass. Sampling a texture the pass renders into is refused.
- **Several samples per pixel** give smooth edges. `caps.samples` is 4, or 1 on a card that can't do that for
  `RGBA8`, `RGBA16F` and `DEPTH`. `RGBA8_SRGB` never has several, because OpenGL drivers disagree about averaging it. Targets and pipelines name their number, and the pass names the one-sample texture that
  receives the average when it ends (`resolve`). The samples themselves can only be drawn into. A pipeline can let
  the output's alpha choose the share of samples it covers (`alpha_to_coverage`); 0 is stored as their alpha.
- A **pipeline** is shader + vertex layout + target formats and samples + depth mode + cull + blend. It is an
  explicit object; gfx has no hidden cache. `gfx.c` drops redundant binds.
- **Draw** is `gfx_draw(first_index, index_count, instance_count)`, indexed triangles only. There is no base
  vertex and no base instance: the offset in the bound vertex slice does that job on every backend.
- **Uniforms** are 4 slots of at most 4096 bytes, each visible to both stages, kept until set again.
- **Samplers** are values (linear, repeat, compare), not objects.
- **Blend** is premultiplied alpha or nothing. An output with alpha 0 adds.
- Vertex buffer 0 advances per vertex, buffer 1 per instance. Attribute index equals shader location.
- A declared but unbound texture slot reads a dummy of the declared shape (white, or "not shadowed").

`gfx.c` owns handles, validation, bindings, stream bookkeeping and statistics once; a backend
(`gfx_backend.h`) owns API objects and may assume valid arguments. A recording backend tests `gfx.c`
without a GPU.

## 3. Coordinates

The same on every backend. Callers never flip anything.

| Thing | Rule |
|---|---|
| World | right-handed, +Y up, −Z forward (architecture.md) |
| Clip space | +X right, +Y up, Z from 0 to 1 |
| Depth | reversed: near is 1, far is 0, clear 0, test greater-or-equal |
| Images and targets | row 0 is the top; uv (0,0) is top-left |
| Viewport, scissor, fragment position, readback | pixels, origin top-left, +Y down |
| Front face | counter-clockwise as seen on screen |
| Matrices | column-major (`spfx_mat4`), `mul(M, v)` |

How each backend meets this:

- **SDL GPU** (Vulkan, Metal): nothing to do. SDL flips the Vulkan viewport itself and maps its
  counter-clockwise front face on both. SPIR-V comes from Slang unchanged.
- **OpenGL**: GLSL is cooked with SPIRV-Cross's depth fixup (`z = 2z - w`) and vertex Y flip. Images are then
  stored top row first, exactly as uploaded, so texture coordinates, viewport, scissor, fragment position,
  derivatives and `glReadPixels` all agree without further changes. Because the picture is mirrored in GL's
  window coordinates, the front face is `GL_CW`. The one flip left is the final blit to the window.
- GL has no depth-range control in 4.1 or ES 3.0, so reversed depth keeps less precision far away than on
  Metal and Vulkan. Coplanar surfaces far from the camera may show fighting there first.

A negative scale mirrors an object and reverses its winding. The renderer draws such meshes with front-face
culling. Sprites are never culled.

## 4. Colour

- Public colours are sRGB with straight alpha. Colour images are `RGBA8_SRGB`: the sampler returns linear
  values. Their pixels have straight alpha with colour bled into transparent texels (an importer job).
- **All lighting is linear**, in 2D and 3D.
- **The 2D canvas stores and blends sRGB values** (`RGBA8` target): 2D layers and UI composite the way art
  tools and every 2D engine do. The shader lights in linear, encodes, then premultiplies.
- **The 3D scene stores and blends linear values** (`RGBA16F`; `RGBA8_SRGB` where float targets are missing,
  with the same shaders), premultiplied, and in alpha **how much of what lies behind shows**: 1 where the scene is
  empty, 0 where it is opaque. It is composited over the canvas as `(encode(rgb / a) * a, a)`, with `a` one minus
  that, so an edge steps evenly between the thing and its background and gets no rim. Opaque pixels are exact.
  A blended pipeline for the scene therefore multiplies the stored alpha by one minus its own and adds nothing.
- Scene colours are clipped to 0..1 in the shader, **before** the samples are averaged. A sample far brighter than
  white would outweigh the others and leave the edge stepped. Tonemapping is off by default, so bright values clip
  and nothing shifts. Other curves will be a camera or environment setting and belong in the same place.
- **Guarantee, tested**: an unlit, untinted sprite drawn at 1:1 reads back byte for byte, for all 256 values
  of every channel.

## 5. Shaders

### What an author writes

Slang, in one file, with **no binding numbers, no stage macros and no backend switches**. Engine shaders
write ordinary entry points; materials write `Params`, images and one `surface`
function.

Rules, each enforced by the cooker with a plain-English error at the author's line:

- Only constant buffers and combined samplers (`Sampler2D`, `Sampler2DArray`, shadow variants).
- No storage buffers or images, no compute, no vertex or instance IDs, no `half`/`min16` types, no texture
  gather, no `SampleCmpLevelZero` (ES has no equivalent for arrays; use `SampleCmp`).
- A constant buffer is at most 4096 bytes. At most 16 textures per stage (12 for a material) and 15 varying
  vectors. Integer varyings are `nointerpolation`.
- `#include` and `import` reach only the project folder and the engine's modules. The cooker serves every
  file through its own file system, so a hostile shader cannot read the disk. The name `spfx` is the engine's:
  the module is served from memory wherever it is imported.
- Entry points of engine and UI shaders are `vertex_main` and `fragment_main`.

### Bindings

Engine resources have reserved names with fixed slots (`spfx_frame`, `spfx_pass`, `spfx_material`,
`spfx_params`; `spfx_albedo`, `spfx_normal`, `spfx_lights`, `spfx_shadows`; vertex `spfx_bones`). A
material's own images take slots 4 and up in declaration order. In engine and UI shaders, other resources take
the lowest free slots in declaration order. Slots go by name, so two resources of one stage that share a name,
from two modules or namespaces, are refused.

After Slang emits SPIR-V, the cooker finds each resource by name and **patches the set and binding words** to
SDL's layout (vertex textures set 0, vertex uniforms set 1, fragment textures set 2, fragment uniforms set 3).
MSL is generated with decoration bindings, so Metal indices equal slots. GL has no binding numbers in 4.10,
so blocks are renamed `spfx_u<slot>`, samplers `spfx_v<slot>` or `spfx_f<slot>` and varyings
`spfx_io<location>`; the GL backend binds by those names.

### How data reaches shaders

| Data | Path |
|---|---|
| Camera, ambient, suns, cluster scale | uniform slot 0 (`rnd_gpu_frame`) |
| View matrix, view rectangle, output mode | slot 1 (`rnd_gpu_pass`) |
| Built-in material values | slot 2 (`rnd_gpu_material`) |
| A material's own parameters | slot 3, std140 at offsets reflected by the cooker |
| Per sprite (56 B), per mesh instance (64 B) | instance attributes from the frame's stream |
| Point and spot lights, cluster tables, light numbers | one `RGBA32F` texture, read by texel fetch |
| Bone matrices (with skinning) | `RGBA32F` texture in the vertex stage; the instance holds the first bone |
| Per-object values for materials | the instance's 4 `custom` bytes, which never break a batch |

No compute, storage buffers or bindless anywhere. Integers in float texels are exact below 2^24.

### Cooking

Source → Slang (SPIR-V 1.0, column-major, one entry point and variant at a time, `tools/shader/slang.h`) →
reflect with SPIRV-Cross → assign slots and patch → SPIR-V, MSL, GLSL 410, ESSL 300 → one container.

A release build and an export keep only the targets the platform can load (macOS: MSL and GLSL 410;
Windows: SPIR-V and GLSL 410; Linux: those and ESSL 300; web: ESSL 300). Engine shaders are cooked while the engine builds, by
the host tool `spfx-shaderc`, and embedded in `libspfx`. The cooker is therefore built from tool sources and
base only; it must not link `libspfx`.

### The container (`spfx/shader_format.h`)

Header, variant table, stage table, parameter table, strings, code. A variant is (geometry, pass, cutout) →
vertex and fragment stage ids; a stage id exists once per language. At most 4 MiB.

The reader checks every offset, count, enum, terminator and size before anything is used, refuses unknown
versions and is fuzzed. A player loads containers only from its own export. The editor and tools never take a
compiled container from a project: they cook from source, as with Luau bytecode. The drivers still compile
the cooked MSL and GLSL; "libspfx never compiles shaders" means it never runs a shader compiler. The reader
cannot judge that code, so it is as trustworthy as the pack it came in: the export should record a hash of its
shaders that the player checks.

### Variants

Engine passes: sprite (plain, cutout), mesh (plain, cutout), composite. Materials add: sprite up to 3 (layer,
world cutout, shadow), mesh and skinned up to 8. Canvas against scene output is a uniform, not a variant.
The plain mesh variant has no `discard`, so early depth rejection stays on.

## 6. The renderer

### Input

`rnd_list` holds sprites, meshes and lights plus a camera and environment. `gather.c` builds it from a world:
frustum culling, interpolation between the last two ticks, billboards, sprite sheet frames and flips, offsets,
the choice of layer or world mode, and the mapping from asset handles to textures, mesh slices and renderer
materials. Slots may be filled by several jobs; an unfilled slot draws nothing.

### One view

1. Cull lights against the camera frustum **or** the 2D view rectangle, keep the 256 whose reach comes
   closest to the view's centre, assign them to clusters (16×9×24 for 3D, 16×9 for 2D layers) and write the
   light texture.
2. Sort and batch; write instances to the stream.
3. **Shadow pass** (when a light casts shadows).
4. **Scene pass** (only if there is 3D content): `RGBA16F` + depth with 4 samples per pixel, cleared transparent and
   averaged into a one-sample texture. Opaque meshes, cutout meshes and world sprites, then blended items back
   to front. Alpha chooses the samples of cutout surfaces, with an edge sharpened to one pixel, so their outlines
   are as smooth as those of meshes. With one sample everything looks the same but has hard edges
   (`rnd_desc.single_sample`, or a card without samples or without `RGBA16F` targets).
5. **Canvas pass** into the target: clear to the background (or fill the view's rectangle if the target is
   already in use), layers below 0, the composited scene, layers 0 and up, debug shapes.

A 2D game never allocates the scene or depth targets. The UI draws afterwards in its own pass, keeping the
canvas. Scene targets come from a pool keyed by size and format and are freed after 60 unused frames. With 4
samples they take 56 bytes per pixel, 116 MB at 1920 x 1080 and 464 MB at 3840 x 2160; with one, 12.

### Sprites

One sprite, tile or particle is one instance of a four-corner quad. Its two axes are full 3D vectors, so a
sprite can be rotated, scaled, sheared by its parents or placed in a 3D world. The image rectangle is in
texels of a 2D array layer, so atlas pages never break batches.

- **One linear sampler for everything.** Sharp images (pixel art) use a sharp-bilinear lookup: texel edges
  stay hard and are antialiased over one screen pixel, at any scale and in perspective; at 1:1 and integer
  scales centres are exact. The lookup is clamped inside the image's rectangle, so atlas neighbours never
  bleed.
- **Layer sprites** (2D) draw in painter's order without depth, with one pipeline.
- **World sprites** default to cutout: they write depth, hide behind and in front of meshes, are lit by the
  same lights and cast shaped shadows. Blended ones are opt-in and sorted.
- The camera for layers is an orthographic XY view: the camera's x and y, the roll of its up vector in that
  plane (none when it looks straight along it) and its `height` in metres. It equals a 3D orthographic camera
  looking down −Z. Layer z never clips.
- Mip levels are cooked, never generated at run time. An image without them aliases when drawn much smaller.

### 2D order and batches

Key: (layer, order), then tree order as a tie-break, stable. A layer with y-sorting inserts y before tree
order. The renderer **never reorders by texture**: it merges neighbours with the same texture and sampler.
Keeping draw calls low is the job of atlas pages (assets), not of guessing which overlaps are safe.

### 3D order and batches

Opaque: by pipeline, material and mesh, then front to back coarsely; equal (mesh, material) become one
instanced draw. Blended meshes and world sprites are merged into one list sorted back to front by view depth,
ties by tree order, tested against depth without writing. There is no order-independent transparency.

### Lights

- Up to 4 directional lights ("suns") in the frame block, up to 256 point and spot lights per view, 32 per
  cluster. Extra lights are dropped, counted and reported once.
- 3D surfaces: Lambert and GGX. A light of energy 1 facing a white surface gives white. Falloff is
  `(1 − x)² / (1 + 10x)` with `x = (d/range)²`: 1 at the light, about half at a quarter of the range, a sixth at
  half of it, and zero without an edge at `range`. Layers and surfaces share it. Ambient is one colour.
- 2D layers: `ambient_2d` (default white, so art looks as drawn until you darken it) plus point and spot
  lights by XY distance. **Suns do not light layers.** A normal map makes the direction matter, using the
  light's height above the sprite. A spot pointing along Z acts as a point light on layers.
- `unlit` sprites skip lighting. Lights only add: with white ambient a lit sprite near a lamp gets brighter.

### Shadows

A 2048² 16-bit atlas with 4 cascades of 1024 for the first sun that casts, drawn in one depth pass with four
viewports, texel-snapped so edges do not crawl, biased in the shader, filtered with comparison samples.
Casters are meshes and cutout world sprites. Spot and point shadows and 2D occluder shadows come later.

### Pixel-perfect 2D

With a camera `pixel_height`, the factor is `max(1, floor(view_height / pixel_height))`. The canvas and scene
render at view size divided by the factor plus a one-texel border; the camera and sprite corners snap to that
grid; the upscale is nearest with the camera's sub-texel remainder as offset, so scrolling stays smooth. A
view that is not an exact multiple shows slightly more world, without bars. The UI stays at full resolution.

### Materials

A material asset is a shader plus values plus state (opaque, cutout, blend, additive; double-sided; unlit).
The cooker wraps the author's `surface(Params, inout Surface)` in the engine's templates, one per geometry and
pass, so 2D, 3D, lighting, shadows and batching keep working. `Surface` arrives filled in; `uv`, `texel`,
`world_position`, `custom` and `time` are read-only.

Parameters appear in the inspector from their types and `[Color]`, `[Range]`, `[Default]` attributes. Colours
default to white, numbers to zero. Setting by name from C or a script checks name and type and, if wrong,
lists what exists. Values survive a reload when name and type still match. Objects sharing a material batch;
`custom` varies per object for free; a cloned material is a separate batch.

Full-screen effects, vertex displacement and user passes are not part of the model.

### Debug drawing

Line, box, sphere and text with a colour and a lifetime, stored per world, drawn last in the canvas pass as
one-pixel quads on top of everything. A view can leave them out. They work in an exported game too.

## 7. Performance

Budgets (plan.md): 60 fps on a fanless M5 MacBook Air at 1080p with 50,000 moving lit sprites, or 5,000
visible meshes with shadows. `./dev bench sprites` and `./dev bench meshes` measure both, still without shadows. The
figures below are estimates until measured.

- 4 samples per pixel, measured on an M5 at 1920 x 1080 and 3840 x 2160 while other builds ran: on Metal they add 0.4
  and 0.5 ms to a frame with 500 meshes of 1,000 triangles, on OpenGL 2.9 and 4.9 ms, because its driver stores all
  samples before it averages them. With 5,000 such meshes, most of whose triangles are smaller than a pixel, they add
  about 3 ms on Metal and 3.5 and 6 ms on OpenGL.

- 50,000 sprites are 2.8 MB of instance data a frame. Interpolation, filling and sorting are split over jobs.
  CPU cost should be a few milliseconds.
- The risk is **fill**: painter's order shades every overlapped pixel. The benchmark scene must fix its
  sprite size, overlap and light count. Empty clusters cost one texel fetch, fully transparent pixels are not
  lit. If fill is still too slow, the renderer may draw opaque cutout layers front to back with depth; that
  changes nothing outside the renderer.
- Particles (100,000 in plan.md) are sprites: reserve the slots, fill them from jobs, 5.6 MB a frame. If
  sorting them costs too much, an emitter enters the sort as one run.
- 5,000 meshes that share a few models are a few draws. 5,000 *different* meshes are 5,000 draws plus shadow
  casters; if that misses the budget, static meshes are merged when the game is cooked.
- A steady frame makes no engine heap allocation: arenas, pooled targets and grown streams are reused.
- Copying a window's own texture to the screen costs 0.3 ms at 1920 x 1080 on Metal and 0.55 ms on OpenGL, the
  showing included (`./dev bench window`, M5).
- **No hitches from pipelines**: engine pipelines are made when the renderer is created (and for a window's
  format when it is first seen), material pipelines when the material loads. Nothing is created because
  something became visible. `pipelines_created` in the statistics must be 0 in a steady frame. SDL's Vulkan
  backend uses no pipeline cache, so this discipline is the only protection there.

## 8. Windows, views and worlds

- One device and one renderer serve all windows and worlds. A **view** is world + camera + target + rectangle
  in pixels. The editor's scene, game and preview panels, a minimap and split screen are all views.
- The active camera fills the main window without any call. Added views draw on top, in call order. The
  automatic view is left out when an added view already shows the active camera in the main window, or covers
  the whole window.
- Environment (background, ambient, shadows, tonemapping) and layer settings (parallax, y-sort, unlit,
  screen-fixed) are world data from the schema, so they are edited, saved and undone like everything else.
- A view rectangle is rounded to whole pixels and clipped to the target; an empty result draws nothing. A
  width or height of zero means the whole target.
- Window images are acquired per frame and sized then; a resize needs no event and no rebuild. Scene targets
  follow the view's size. A minimised or zero-sized window is skipped; the app must then pace itself. The
  first window attached with vsync sets the pace and others never add a wait.
- When a scene's targets can't be made, the views of that size go without the 3D world, and the renderer tries
  again about every 60 frames. A destroyed material that is still in use is reported once, and again only after
  another material is destroyed.
- A window image cannot be read back or sampled. A screenshot renders that frame into a target and shows it.
- Pointer events and view functions use the same unit, pixels, including on high-density displays.

## 9. Offscreen rendering and image tests

Any `RGBA8` texture made as a target can be drawn into and read back. Readback is a ticket: request inside a
frame, poll later, release. No call blocks on the web. Rows come top first on every backend.

Image tests need no window and no stored pictures: they check **probe pixels** whose values follow from the
scene, and compare the same scene **between backends** (mean difference at most 1/255 and no more than 0.1 % of
pixels differing by more than 8; convention and colour tests are exact). Failing images are written as BMP to
the test output folder.

## 10. Shader hot reload

The asset watcher sees a changed `.slang` file (also files it includes: the cooker reports them). The tools
cook only the running backend's language and only the variants in use, and publish a new version of the shader
asset. The renderer sees the version change, builds every new shader and pipeline, and swaps only if all
succeed. Otherwise the old ones stay and the errors name the author's file and line. There is no reload call.
The 500 ms budget is UNVERIFIED; the Slang compiler stays loaded between compiles, and precompiling the engine
module is the next step if a measurement needs it.

## 11. Limits

| Thing | Limit |
|---|---|
| Frames in flight | 2 |
| Uniform slots, bytes per slot | 4, 4096 |
| Textures per stage (material images) | 16 (12) |
| Varying vectors, vertex attributes | 15, 16 |
| Texture size, array layers (guaranteed) | 2048, 256 |
| Point and spot lights per view, per cluster; suns | 256, 32; 4 |
| Sprite, mesh instance, mesh vertex | 56, 64, 24 bytes |
| Light data texture | 1024 × 34 `RGBA32F` |
| Shader container | 4 MiB, 16 variants, 128 stages, 64 parameters |

## 12. Failure behaviour

| What happens | Result |
|---|---|
| No usable GPU or driver | `gfx_create` returns NULL; the diagnostic names each backend tried and why it failed |
| Device or context lost | one diagnostic; `gfx_lost` is true; every call is a safe no-op; the app saves and closes. Later: `gfx_recover` rebuilds in place, handles stay valid, owners upload again, and repeated losses give up |
| Out of GPU memory | creation returns zero with a diagnostic; what needed it is skipped |
| Dead handle | reported once; nothing happens |
| Write inside a pass, oversized uniform, sampling the pass's own target | refused with a diagnostic, the same on every backend |
| Damaged or unknown shader container | rejected as a whole; a material falls back to a plain magenta one |
| Shader error on reload | the old shader keeps running; errors point at the source |
| Missing image | white; the assets module reports it |
| A world without an active camera | the background only, and one diagnostic that says to add a Camera |
| Too many lights | the farthest are dropped, counted and reported once |
| Non-finite or senseless camera, light or transform values | clamped, or the item is skipped; never an index out of range |
| More vertices than the stream holds | a larger stream is made once and kept |

Loss is noticed through a failed submit or acquire (SDL has no query), a context reset where the GL driver
reports it (UNVERIFIED on desktop GL), and the context-lost event on the web. A runaway user shader can stall
or reset a GPU; nothing can prevent that short of not running it.

## 13. Backend notes

**SDL GPU.** Vulkan and Metal only, shader formats SPIR-V and MSL. Per-frame data uses SDL's resource cycling:
cycle on the first write of a frame, never overwrite a range already referenced; render targets are never
cycled, which would multiply their memory. A window's image is an engine-owned texture, copied to the swapchain
image at frame end. The swapchain image is held by a command buffer of its own, so a window can be detached in
the middle of a frame without handing the other windows' images over early.

Metal's driver keeps a second memory pool, about 30 MB, for as long as frames copy anything to the graphics card,
be it a hundred bytes. So on Metal a stream compares up to 64 KB with what the last frame streamed and copies
nothing if they are equal; the gaps between two pieces hold zeros, so that equal frames are equal bytes. Larger
frames are never compared, which keeps moving scenes free of the cost. A frame that differs copies everything it
streamed so far into fresh memory, because the frame before may still be drawing. `uploaded_bytes` counts what was
really copied. Streams start at 64 KB for vertices and 16 KB for indices and grow. The upload memory of
`gfx_*_write` is made by the first write, from 256 KB, doubles up to 4 MB while loading and is given back after 60
frames without a write.

Vertex and index data live in separate buffers. Uniforms are pushed to both stages. Metal compiles MSL source at load, entry `main0`.

**OpenGL.** gfx creates a hidden window for the context, so it works headless and before the first window;
all windows use the same attributes and share the context. Functions are loaded with `SDL_GL_GetProcAddress`
into the device (no loader library, no globals). One vertex array object; uniform data in a per-frame ring;
fragment slot *n* is texture unit *n*, vertex slot *n* unit 16 + *n*; sampler objects for the four sampler
values. A window's image is an engine-owned `RGBA8` framebuffer, blitted flipped at present. Desktop GL
enables `GL_FRAMEBUFFER_SRGB` for sRGB targets and disables it for the blit; the default framebuffer is
requested non-sRGB. Fences pace frames and complete readbacks.

## 14. The web later

Already honoured: ESSL 300 is cooked and tested as ES 3.0; no compute, storage or bindless; no blocking call
is needed by the renderer (frame pacing and readback poll); everything runs with zero threads; shader code
arrives as bytes from whoever loads files; float colour targets are optional. Still to build: the Emscripten
glue, context-lost events, and `glGetBufferSubData` for readback.

## 15. Tests

| Area | Checks |
|---|---|
| `gfx.c` with a recording backend | handle death, each refused call, redundant binds, stream growth, statistics, no allocation in a steady frame |
| Container reader | a valid file; truncation at every length; each field out of range; fuzz target with corpus |
| Cooker | every engine shader cooks to all four targets; reflected uniform offsets equal C `offsetof`, vertex inputs equal the renderer's attribute tables; each forbidden construct and an outside `#include` are refused with file and line |
| Conventions, on every backend | asymmetric picture, front and back faces, depth overlap, render to texture then sample, scissor, sub-viewport, asymmetric matrix, slice offsets, integer attributes, texel fetch of floats in both stages, uniforms across passes, readback row order, shares of samples at edges, their average in linear light, kept depth, alpha choosing samples |
| Colour | all 256 values per channel through sprite → canvas; linear light addition; scene composite; smooth edges over the background, over layers and next to dazzling light |
| Renderer pure functions | camera project and ray round trips, depth values, sort stability, batch merging, clusters against brute force |
| Renderer images | each feature of the render list, several views and worlds on one target, resize |
| Budgets | draw count, uploaded bytes, `pipelines_created` = 0 and no engine allocation in steady frames |

Every misuse case has a test that expects the refusal. In CI, Linux runs SDL on lavapipe and GL 4.1 and ES 3.0
on llvmpipe through SDL's offscreen driver; macOS runs Metal and GL with a hidden window, Metal validation off.
Windows needs a software driver installed for GPU tests (UNVERIFIED); unit tests run everywhere.

## 16. Unverified

- Running GLSL with both the depth fixup and the Y flip (code reading shows SPIRV-Cross applies both).
- SPIR-V binding patching; resources found by name in Slang's SPIR-V (if names differ, use Slang reflection).
- MSL with several resources under decoration binding; float texel fetch in the vertex stage and
  `GetDimensions` on combined samplers on every target (both exist in Slang's core module).
- Comparison samplers through SPIRV-Cross on ES and Metal.
- All timing figures, and Vulkan pipeline creation time without a cache.
- SDL's behaviour after a real device loss.

## 17. What this asks of other modules

- **platform**: windows created with `gfx_window_flags`; `SDL_Window` access; pointer positions in pixels;
  redraw during live resize; pacing when no window has an image.
- **world**: previous and current transforms for interpolation, a stable tree-order number, visibility.
- **schema**: sprite `unlit` (not `lit`, so zero means lit) and `custom`; an environment component; camera
  `pixel_height`; no field that the renderer does not yet honour.
- **assets**: images as (2D array texture, page, texel rectangle, size in metres, sharp or smooth) with colour
  bled into transparent texels, later packed into atlas pages; meshes as `spfx_mesh_vertex` and index slices
  with bounds; materials; versions that change on reload; shader bytes kept while in use.
- **app**: frame order (begin, acquire, views, UI, end), the public view functions, gather and draw.
- **tools**: `tools/shader` as a library that needs base only.
