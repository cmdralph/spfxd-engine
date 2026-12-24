# UI toolkit and text

> The whole design. The headers declare only what is built so far.

One C toolkit draws the editor and in-game UI. `src/text` turns UTF-8 into positioned glyphs; `src/ui` turns a
description of boxes into input handling and a draw list. Module order: `base, platform, gfx, text, ui`, then
`world` and the rest. Neither module knows about worlds, assets or files.

| Header | Visibility | Holds |
|---|---|---|
| `spfx/ui.h` | public | surfaces, boxes, identity, input, appearance, dump and simulated input |
| `spfx/ui_widgets.h` | public | controls, editable values, virtual list and tree, popups, menus |
| `spfx/ui_tokens.h` | public | token names and the theme struct (generated from a schema) |
| `spfx/app_ui.h` | public, module `app` | the context with a painter, the game-screen surface |
| `text/text.h` | private | fonts, layouts, caret geometry, glyph atlas |
| `ui/paint.h` | internal to libspfx | draw list and painter, used by `ui` and `app` |

The toolkit is public because games build menus with it and the editor may include only `include/spfx`. The
text stack is private so that its four libraries stay replaceable. `ui_editor.h` (docking, code editor, drag
and drop) and `ui_scene.h` (UI authored in scenes) are added with their implementations in Phase 2.

## 1. The model

A program describes each **surface** (a window, the game screen, a panel in the world) with a build function
that emits nested **boxes**. It reads like immediate mode: a button is an `if`. Behind it the toolkit keeps one
**node** per box identity across builds: last rectangle, scroll offset, hover and press animation, state bytes.
There are no widget objects, no callbacks per widget, and no second copy of the program's data to keep in step.

### One update

`spfx_ui_update` does, per surface:

1. **Decide whether to build.** A surface builds if it is not `on_demand`, or it has queued input, was
   invalidated, is animating, or a timer is due (tooltip, key repeat). Otherwise its last draw list stands.
2. **Route** queued events against the last layout, which is what the user was looking at. Pointer moves and
   scrolls are merged; consecutive text is merged. Routing stops after one discrete event (press, release, key,
   text, nav, paste, composition, performed action) that produced a signal.
3. **Build** by running the user's function, which reads the signal and may change its own data.
4. **Lay out.**
5. If a signal was delivered, an edit was dropped, events remain or the build invalidated, go to 2, up to 8
   passes. The pass after a signal shows the program's new state. Events still queued wait for the next update.
6. **Record** the draw list from the final layout and hash it.

A press, release, activation or edit flag is seen by exactly one build. A build function can therefore run
several times per update; it must act on what widgets return, not on being called.

### Redraw and idle

The whole surface is rebuilt; there are no dirty subtrees or memoised scopes. Virtual lists keep a busy editor
window at a few thousand boxes, for which a full rebuild is meant to cost under 1 ms (to be measured).

* Surfaces build **every update by default**, so a HUD reading game variables is never stale. Such a surface
  asks to be woken after 16 ms, so a program with nothing to present does not spin.
* The editor sets `on_demand`. It builds only on input, `spfx_ui_invalidate`, animation and timers.
* The result says whether to present (`redraw`) and how long the program may sleep (`wake_after_ns`).
* An equal draw-list hash skips presenting, except after an explicit invalidate (a shown texture may have new
  pixels).
* Destroying a surface from inside a build takes effect when the update ends. A surface of zero size is not
  built.
* A blinking caret redraws twice a second and stops blinking after 10 s without input. An idle editor with no
  caret sleeps until an event.
* **Audit mode** (`audit_redraw`, development): on each update, `on_demand` surfaces that would be skipped are
  built anyway. A different draw list files `ui.missed-invalidate` naming the first box that differs.

## 2. Identity and state

`id = hash(parent id, name, occurrence)`. The name is `key` if set, else `id`, else `text` for a clickable or
focusable box, else the widget kind. Occurrence counts earlier siblings with the same name in this build. If two
boxes still collide, the later one is salted and `ui.duplicate-id` is reported once.

* Data rows take `key` (entity or object id), so reordering and filtering move state with the row.
* A button whose text changes ("Play" to "Stop") would be a new node. **Focus healing**: if the focused, hovered
  or pressed node is not built and a new node of the same kind appears at the same child position under the same
  parent, those move to it.
* A node missing from one finished build is dropped, with its `spfx_ui_state` bytes. Scroll offsets of the last
  1,024 dropped nodes are kept, so switching tabs and back restores them.
* The program's data stays in the program. Widgets take pointers or values and hold only presentation state,
  with two exceptions: a field or number keeps its own copy while being edited, and tree open state lives in a
  caller-owned `spfx_ui_tree`.
* Identity and dumps never contain source locations or addresses, so hot reload and saved dumps are stable.

## 3. Layout

Boxes form rows, columns and stacks. Lengths are points; `scale` (pixels per point) and the user's zoom apply
afterwards. The origin is top left and +Y is down.

| Size | Meaning |
|---|---|
| `FIT` (zero) | text or children plus padding |
| `PT` | points |
| `TOKEN` | a number token at the current density |
| `GROW` | a weighted share of the space left |
| `PERCENT` | of the parent's inner size |

`min` and `max` bound any of them. Padding and gap take `PT` or `TOKEN`.

The solver runs two passes per axis, x first: fit sizes bottom-up, assigned sizes top-down; then heights, with
wrapped text measured at its final width. Cost is linear in boxes. Edges are snapped to device pixels, so
neighbours never leave seams.

* **Overflow**, in order: `GROW` shrinks to its `min`; fitted text shrinks and takes an ellipsis; fitted
  containers shrink; `PT` never shrinks. A scrolling axis never shrinks its content. Only `CLIP` and scrolling
  boxes clip.
* `PERCENT` or `GROW` inside a parent that fits its content contributes only its `min`.
* **Stack** children are placed by `anchor` (nine points) plus `offset`, and do not push each other. A surface's
  root is a stack of the surface's size. `GROW` and `PERCENT` refer to the stack's inner size.
* **Safe area**: a `SAFE_AREA` box pads by the part of the surface's insets that it actually overlaps.
* **Scrolling**: offsets are doubles, clamped after layout. Wheel, trackpad, scrollbar drag, keyboard, focus
  movement and touch drag (8 pt slop, then momentum) all scroll. Scrollbars overlay the content.
* **Sticky headings**: a box with `SPFX_UI_STICKY` stays at the top of the nearest box around it that scrolls
  down, for as long as its parent is in view, and is pushed out by the parent's end; a child of the scrolling
  box itself stays for good. It is drawn and hit after everything else in that box, so give it a filled style.
  `spfx_ui_rect_of` says where it is seen, and moving the focus below it scrolls the focused box clear of it.

### Virtual lists and trees

A list or tree opens each row's box itself; the caller only fills it. Rows have one height, so the content
height is `count * height` and the visible range is a division. Each build makes the rows in view, four beyond
each edge and the focused or edited row, wherever it is, so an edit survives scrolling. If rows shift and that
index no longer has the same key, rows up to 256 away are searched; further than that, focus and edit end. A
list is one Tab stop; arrows, Page Up/Down, Home and End move within it.

A tree keeps a flat array of visible `(node, depth)`, rebuilt when the model's `version` or the open set
changes. With `version` 0 it is rebuilt every build, which is fine for hundreds of nodes and wrong for 100,000;
the model's `child_count` and `child` are called once per visible node per rebuild. Selection is the program's:
the tree asks `selected` and reports `select(nodes, mode)`. Range selection passes the whole range. `reveal`
follows `parent`, opens, and scrolls. Typing finds by name prefix among visible rows and resets after 1 s.
Never change the model inside the row loop; the tree does not tolerate a hierarchy that moves under it.
With the model's `no_find`, typing looks for no row and a plain letter stays a shortcut; the other keys stay
the tree's.

**Dragging rows** is on when the model has `can_move` and `move`; without them a press selects and nothing
drags. The tree never changes the hierarchy: it asks whether a place will do and, at most once per drop,
tells the program to move the nodes there, from `spfx_ui_tree_end`, after the last row is built.

* A press on a row that isn't selected selects it at once, so that choosing answers in the next frame, and
  Shift selects its range at once. A press that may begin a drag of the whole selection (on a selected row),
  that Cmd or Ctrl would add or take away, or that a finger may scroll with, waits until the row is let go
  without a drag.
* A drag starts after the usual distance. A selected row takes the whole selection, in the order of the tree
  and with what is inside closed nodes; a node inside another one that goes is not listed. Any other row goes
  alone. Dragging itself never changes the selection, and Escape gives up the move and nothing else.
* The upper quarter of a row means before it, the middle into it and the lower quarter after it; after an open
  row means its first child. Where several levels end together, the pointer's horizontal place chooses one.
  `after` is the visible sibling above, never one of the dragged nodes; "into" passes the last child.
* The place is an accent line at its indent, or an accent edge around the row for "into". A label with the name,
  or "3 things", follows the pointer. Where `can_move` says no, or the place is inside a dragged node, nothing
  is drawn and the cursor says "not here".
* A closed row opens after 0.6 s under the pointer and closes again unless the drop goes into it. Within a
  row's height of the top or bottom edge the tree scrolls, faster the nearer.
* Escape, pad cancel, losing the window's focus or a dragged node that disappears end it without a move. The
  pressed row stays built while it is scrolled away, and a frame still builds only the rows in view. The whole
  hierarchy is walked once when a selection starts to move, and again only if a dragged node changes parent.
  With `version` 0 the dragged nodes are looked up in their parents every frame.

**Fields in rows.** A field or number built inside a row has the keys while it has the focus: arrows, letters,
Home, End, Page Up and Down, Delete, Enter and Escape never reach the list or tree, and Escape doesn't close
what is around it. Enter and Escape give the focus back to the row. When the row is scrolled wholly out of view
the focus goes to the row, so a field with an edit commits it (`COMMITTED`, without `ENTERED`). Pressing a
field or a button in a tree's row neither selects the row nor opens it.

Variable row heights and rename-in-place helpers are Phase 2.

### Docking (Phase 2)

A layout is one plain struct: up to 64 split or tab nodes and 16 tabs per group, with panel ids. It is saved as
written and repaired on load (unknown or repeated panels, loops, bad indices and ratios removed). Panels keep
minimum sizes; tabs can be dragged, split, maximised and torn off into an OS window.

## 4. Input, focus and gamepad

`app` translates platform events into `spfx_ui_event` and gives the UI each one first. `spfx_ui_feed` queues it
and answers at once, from the last layout, whether the UI takes it; a game drops what the UI took.

* **Hit testing** goes front to back: popups, then boxes in reverse draw order, respecting clips. A box takes
  the pointer if it is clickable, scrollable or paints a fill, image or custom drawing, unless `PASSTHROUGH`
  (which covers its unclickable descendants too). A box with a context menu takes secondary clicks. A modal
  popup takes everything outside itself. Tooltips look at the front-most box under the pointer either way.
* A press captures the pointer to its box until release; activation needs the release inside. Releases are
  always delivered to whoever got the press. Window focus loss releases everything without activating.
* On macOS a primary press with Ctrl held, and without Cmd, is a secondary press for the UI, as everywhere on
  that system; its release stays one if Ctrl is let go in between. A press the UI does not take is still a
  primary press for the game behind it, which gets the events unchanged.
* Drag starts after 4 pt (mouse) or 8 pt (finger). Double click comes from the platform's click count, which goes on
  within half a second and 32 pt, whatever lies there. So a mouse press counts as a first click again if it lands on
  another box than the press before it and more than 4 pt away. The press after one that only closed a popup counts as
  a first one, too, wherever it lands.
* Scroll goes to the innermost box under the pointer that can move that way. An open menu swallows scroll
  outside itself. Context requests rise to the nearest box with a context menu.
* **Keys** go to the focused field, then to the focused control (Enter, Space, arrows), then to shortcuts from
  the innermost focus scope outwards, then to navigation. While a popup is open, plain keys (also with Shift) stay
  in it: shortcuts of what lies behind it fire only with Ctrl, Cmd or Alt, or as function keys.
* Events taken: pointer events over a box that takes the pointer, or while captured; keys and nav only while the
  surface has a focused box that uses them; matched shortcuts. A game keeps its movement keys unless a menu or
  field has focus. Tab with nothing focused is taken only by `on_demand` surfaces.
* Shortcuts are resolved from the registrations of the last build (innermost scope containing the focus first),
  and the matching call returns true in the next one.

### Focus

One focus per surface, shown as a ring only after keyboard or gamepad use.

* A click focuses fields, lists, trees and anything inside a focus scope. A click on a button elsewhere does not
  take focus (the macOS manner), so clicking a HUD button does not steal the game's keys.
* A press that no box of a surface takes goes to what lies below: the scene, the game or another surface. The
  surface then gives up its focus, whatever holds it, so the arrow keys steer the game again after a click on it.
  A press on an empty spot inside a panel leaves the focus of its sliders and lists alone. A menu that should keep
  its focus after any click needs a ground that takes the pointer.
* While keys or a gamepad lead, a resting pointer paints no hover, so only what the keys chose looks chosen. Its
  first real movement, press or scroll brings the hover back.
* Focus otherwise comes from `AUTOFOCUS`, `spfx_ui_focus`, or Tab. Tab follows tree order.
* Arrows and d-pad pick the candidate in that direction with the smallest `along + 2 * across` distance inside
  the innermost focus scope, falling back to the parent scope. `spfx_ui_nav_override` fixes the rare wrong one.
* Closing a popup restores the previous focus. If the focused box vanishes and cannot be healed while keys or a
  pad are in use, focus goes to the first focusable box of the nearest surviving focus scope. The root counts as
  a scope only on `on_demand` surfaces, so closing a pause menu gives the keys back to the game.

The program maps gamepads to `spfx_ui_nav`: d-pad and left stick with repeat, accept, cancel, menu. Nothing in a
widget knows about gamepads.

## 5. Text

### Pipeline

Bytes are validated (bad sequences become U+FFFD), split into paragraphs at hard breaks (shown as spaces
without `WRAP`), given bidi levels
(SheenBidi), split into runs by direction, script and font coverage, shaped (HarfBuzz, with language), broken
(libunibreak, greedy), reordered per line and cut with an ellipsis if asked. Text with no right-to-left or
direction-control code points skips SheenBidi.

Layouts are cached by their whole description (bytes, font, pixel size, width, flags, language) and compared in
full, not by hash alone. Unused entries age out by frame. A steady screen hits the cache every time.

### Fonts and fallback

Order, chosen **per grapheme cluster** so that a base and its marks, or a Japanese sentence in a Chinese face's
territory, resolve correctly: the requested font; fonts added by the program, in the order added; the system's
answer for that cluster and language; the built-in face; a missing-glyph box. Answers are cached.

| System | Provider | UI face |
|---|---|---|
| macOS | CoreText: fallback lookup and default cascade list, then FreeType on the file | San Francisco |
| Windows | DirectWrite behind a C++ shim | Segoe UI |
| Linux | fontconfig, loaded at run time; absent means built-in and added fonts only | its `sans-serif` |
| Web | none | built-in |

Asking the system for a face can take milliseconds, so a frame spends at most 8 ms on it (`TXT_SYSTEM_FONT_MS`), and
then finishes only the question under way. Letters still waiting show as boxes for a moment, and their layout is
**pending**. The next update carries on where this one stopped: `spfx_ui_update` asks to be called again at once and
builds every surface anew, so the letters come without any input, also where a tool draws only on demand. When
nothing is pending, it sleeps again. Answers are remembered, so this happens once for each new script. A single slow
question can still make a frame longer than 8 ms.

Font files are memory-mapped, never read whole (the macOS emoji font is 192 MB). If FreeType cannot use the face
the system offers, the provider is asked for the next one. PingFang stores its outlines in Apple's `hvgl`
table, which FreeType reads through `libhvf`, linked weakly and present from macOS 15.4; older systems get the
next candidate. Variable fonts get `wght` from the style and `opsz` from the size in points.

### Sharpness

* Light hinting (vertical only), so widths do not change with size. Baselines snap to whole pixels.
* Four horizontal subpixel phases up to 32 px, whole pixels above.
* Grayscale coverage only. LCD subpixel rendering breaks on rotation, transparency and unknown panel layouts.
* Coverage is blended in **display space** and raised by `a + a(1 - a)k`, `k` about 0.5. This was checked against
  CoreText at 13 and 16 px for dark text on light; linear blending makes it far too thin. `k` is per theme mode
  so light-on-dark can be tuned separately.
* No stem darkening or emboldening.
* Glyphs are rasterised at their device size. A scale change rasterises anew; world panels render to a texture
  with mipmaps rather than using distance-field glyphs.

### Atlas

One 8-bit texture, 1024 square, growing to 2048 (4 MB). Growth keeps positions. When 2048 is full the atlas is
emptied and its epoch changes, and every surface records again in the same update. Glyphs over 256 px are
rendered at 256 and scaled. Colour emoji are Phase 2 (PNG strikes through HarfBuzz and Wuffs, on a second
page); until then they draw as a missing-glyph box.

## 6. Text editing

Fields hold UTF-8. Every caret position is a grapheme boundary; offsets are bytes.

* Movement by grapheme (visual, so arrows go the way they point in bidi text), word, line and ends, following
  each system: Option and Command arrows and Ctrl+A/E on macOS; Ctrl arrows, Home and End elsewhere.
* Left and Right cross lines in one direction for the whole text: its first paragraph's, or the one asked for where
  no letter decides. If that is left to right, Right at a line's right edge goes to the left edge of the next line,
  and Left at a line's left edge goes to the right edge of the one before, whichever way those lines run themselves.
  It is mirrored for text that starts right to left. So one arrow passes every line once, and the other leads back
  the same way.
* A move by word takes the same way and stops where it leaves a word behind: at the word's end if the arrow points
  the way the word runs, else at its start. Shift selects along that way. Deleting a word goes by the order of the
  text, not by what is seen.
* Selection by shift, drag, double click (word), triple click (all). Bidi selections show several rectangles.
* Undo inside an edit session: snapshots coalesced by typing burst, 64 deep. After commit, the program's own
  undo applies.
* Copy, cut and paste go through the host. Paste is an event, so asynchronous clipboards (the web) work. Line
  breaks in a paste become spaces; text that does not fit is cut between graphemes. Passwords are never copied.
* A one-line field leaves Up and Down to its surroundings, so a search box can sit above a list.
* While an edit is running the widget's value wins over outside writes, and is written to the program's variable
  on every call. A temporary filled from the model each build therefore works.
* A field commits on Enter, Tab or focus moving away, and cancels on Escape. A click elsewhere commits in its
  own pass before the click is delivered, so undo steps never interleave.
* `spfx_ui_field` adds `ENTERED` when Enter or a pad's accept was pressed, changed or not, so a program can tell
  "take this" from an edit that merely ended. A value set by a tool is not an Enter. Numbers never return it.
* An edit whose box disappears ends silently; the program sees `spfx_ui_is_editing` turn false.

### Input methods

A focused field calls `host.text_input` with the caret rectangle and again whenever it moves, which places the
candidate window. The composition is shown inline and underlined with its own selection; the buffer is not
touched and nothing reports `CHANGED` until commit.

* While composing, the field ignores editing keys. SDL on macOS does not deliver keys the input method consumed;
  Return and Escape are also ignored in the update in which a composition ends.
* To force a commit (click elsewhere, Tab, window focus lost) the field inserts the composition itself and stops
  text input; the platform must then discard queued text events. `SDL_ClearComposition` is not used: SDL
  implements it on Windows only.
* The platform sets `SDL_HINT_IME_IMPLEMENTED_UI` to `composition` before SDL starts, so the system draws the
  candidate list.

### Numbers

Drag to change (pointer held, Shift for fine steps), or click and type. Typed text may be a sum: `+ - * / ( )`
with a `.` decimal point (a single comma between digits is read as one). At most 256 bytes and 32 levels; a
result that is not finite, or text that does not parse, leaves the value as it was. The parser has a fuzz target.
A line at the lower edge shows where the value is in its range, under the pointer or with the focus from 80
points of width on, and in narrower boxes only during a drag.

### Code editor (Phase 2)

Caller-owned `spfx_ui_code`: gap buffer, line index, undo journal and one highlight state per line. Highlighting
restarts at the edited line and stops when the state matches the old one. Only visible lines are shaped; lines
over 4 KiB are shaped in pieces. Base direction is forced left to right and direction controls are drawn
visibly, so source cannot lie about its order. Gutter marks show errors and breakpoints. Limit 64 MiB.

## 7. Popups, menus, tooltips, drag and drop, windows

* **Popups** are a per-surface stack drawn above everything, placed beside their anchor, flipped and clamped to
  stay inside, scrolling if too tall. Escape, pad cancel and an outside press close them. `MODAL` dims behind,
  centres and traps focus. Popups that leave the window use OS popup windows in Phase 2.
* **Menus** are data. Arrows, type-ahead and submenus work by key, pad and pointer; a submenu opens after
  250 ms. Shortcuts shown in the menu bar are live. The bar is drawn in the window on every system in Phase 1;
  the macOS native menu bar is Phase 2 (SDL has no menu API).
* A context menu opens at the pointer only for a secondary click (`spfx_ui_signal.at_pointer`). For the Menu key
  and the pad it hangs below the focused box, and for `SPFX_UI_ACT_MENU` (a "..." button, a screen reader) below
  the box it was asked of; a box larger than the view counts as the part that shows.
* Menus and popups that hang from a box in these ways, or through `spfx_ui_popup_open` without a pointer, keep
  `SPFX_UI_N_SPACE_S` from it, above it as well as below. The lists of selects, submenus and the menu bar's
  menus touch what they hang from, and what opens at the pointer starts at the pointer.
* An item's `tip` shows beside the menu, also when the item is disabled, so a menu can say why something can't be
  done now. Arrows reach such an item without being able to choose it; a disabled item without a tip is passed
  by. A disabled menu-bar title with a tip is walked over in the same way. Type-ahead skips disabled items.
* **Tooltips** come from `tip`, after `TIP_DELAY` of hover or on keyboard focus, on disabled boxes too. They
  never take focus.
* **Drag and drop** (Phase 2): a copied payload of type, id and text. Files from the system arrive as a payload
  and are untrusted paths.
* **Windows**: each is a surface; fonts, style classes and atlas are shared. A surface uses the context's theme and
  preferences unless it has its own, so a tool's panel can lie over a game's interface without changing its look.
* **Title bar**: the system's own. SDL's hit test cannot declare a maximise button, so a custom bar would lose
  Windows snap layouts, and each system's window manners would need imitating. The title carries the document
  name and a changed mark.

## 8. Appearance

### Tokens, themes, styles

Every colour, length and duration is a **token**. A theme gives each colour four values (light, dark, and both
high contrast), each length three (comfortable, compact, touch) and each duration two (normal, reduced motion).
A theme is a plain struct. A visual direction is more than one: a theme, components and an arrangement. A **style class** says how a
box looks in its normal, hover, pressed and disabled states, each colour being a token or a literal. Editor code
uses tokens only; game makers may use any colour. Unset hover and pressed looks are the normal look under the
`HOVER` and `PRESSED` washes. A progress bar's track is `fill` and its filled part is `text`.

In a project (Phase 2) a theme is a TOML file that `tools` cooks: a base theme, colour overrides and classes.

* **Scale**: the surface scale comes from the display; `zoom` multiplies it. `text_scale` enlarges text only,
  and rows and controls grow to the larger of their token and their text.
* **Density**: `touch` gives 44 pt controls.
* **System manners**: dark mode from SDL; accent colour, high contrast and reduced motion need a platform shim
  (SDL offers none), macOS first. An accent is darkened or lightened until it reaches 3:1 against panels, and
  text on it is black or white, whichever reaches 4.5:1.
* **Fonts**: the system UI and monospace faces in the editor; games choose with `spfx_ui_font_add`.

### Contrast rules, checked by a test over every built-in theme

Text, muted text, status, axis and syntax colours reach 4.5:1 (7:1 in high contrast) on all four surface colours;
text stays there under the hover, pressed and selection washes; accent, focus ring and control edges reach 3:1.

### Animation

`spfx_ui_animate` eases a value to its target within a duration token; a new node starts at its target. Running
animations set `wake_after_ns` to zero. Built-in motion is small: hover and press fades, popup fade, panel
slide. Under reduced motion anything that moves becomes instant.

## 9. Draw list and painter

The toolkit records **quads**, 64 bytes each: rectangle, four corner radii, texture coordinates, its own clip,
two colours, border colour, and a kind (box, shadow, glyph, image, mark, line). One vertex shader makes the
corners; one fragment shader does rounded boxes and borders, shadows, glyph coverage and the small set of marks
(check, chevron, close and so on), so the toolkit needs no icon files. Lines are round-ended quads.

Because clip is per quad, only a change of user texture starts a new draw call; a normal screen is one. Output
is premultiplied alpha into a non-sRGB target, and samples from sRGB textures are encoded again. The painter is
three functions (upload atlas, draw, destroy); `app` supplies the lookup from `spfx_texture` to a GPU texture.
It uses only what WebGL 2 has: instancing, a byte-wide texture and uniforms.

## 10. Accessibility

Every node has a role, a name, a value, states and actions from the start, derived from its widget and
overridable with `role` and `label`. Lists and trees report position and set size. Pointer, keyboard, pad, tests
and screen readers all act through the same actions (`spfx_ui_perform`), so whatever a test can do, assistive
technology can do.

The AccessKit bridge is Phase 2 and a new runtime dependency that needs approval. Its constraints: the Unix
adapter calls from another thread, so actions go through a locked queue; the Windows adapter attaches before the
window is first shown; SDL's window class on macOS needs AccessKit's focus forwarder; there is no prebuilt Linux
ARM64 library; there is nothing for the web. Phase 1 delivers full keyboard operation, contrast, high contrast
and reduced motion, not screen-reader support.

## 11. In-game UI (Phase 2)

Game makers build UI in the scene, from components declared in `schema/ui.toml`: `ui_canvas` (screen or world),
`ui_box`, `ui_text`, `ui_image`, `ui_button`, `ui_bar`, `ui_slider` and `ui_bind`. `app` walks them with
`ui.h`: one surface per canvas, one box per entity, the entity as key. It is the same toolkit, so layout, focus,
text and accessibility behave as in the editor.

* `reference_size` with `fit`, `expand` or `integer` scaling covers any resolution and pixel art.
* `ui_bind` shows another entity's field in a text or bar without any script. The path is checked when cooked.
* Buttons and sliders send `ui_pressed` and `ui_changed` events to event sheets and scripts.
* Styles are picked from the theme's class list in the inspector.
* A world canvas draws into a texture (at `pixels_per_unit`, at most 2048 square, with mipmaps) that the
  renderer puts on a quad. `app` turns a camera ray into surface coordinates for input. It redraws only when
  its draw list changes.

C games do the same by hand with `spfx_app_ui_screen`.

## 12. Tests and tools

A context from `spfx_ui_create` has no painter: it lays out, routes and dumps with no window. Tests pass their
own clock, set `bundled_fonts_only`, feed events or perform actions, and compare dumps.

Dump format, one box per line, two spaces per level:

```
surface 1280x720 scale=2
  group "scene" [0 0 300 720]
    tree "entities" [0 0 300 720]
      treeitem "Player" level=1 pos=1/3 expanded selected [0 0 300 24]
        textfield "rename" value="Playr" focused editing [40 2 250 20]
```

Fields: role, quoted name (with `\"`, `\\`, `\n` and `\xNN` escapes for control bytes), `value=`, `level=`,
`pos=`, then flags in the fixed order `disabled focused editing selected checked mixed expanded collapsed`,
then `[x y w h]` in whole points. Hover is left out, so a dump does not depend on where the mouse was. Virtual
rows appear only when built.

`spfx_ui_find` takes `a/b/c`: each part is a descendant of the previous one, matched by id, then label, then
text; `#n` picks the n-th match (from 0); `\/` is a literal slash.

## 13. Limits and failure behaviour

| Limit | Value | Beyond it |
|---|---|---|
| boxes per surface | 65,536 | ignored, `ui.too-many-boxes` once |
| nesting depth | 64 | ignored, reported once |
| surfaces, open popups, passes per update | 64, 16, 8 | refused; refused; rest next update |
| queued events per surface | 1,024 | moves and scrolls merge or drop; presses and releases never drop |
| one text event | 1 MiB | cut between graphemes |
| one line, one wrapped paragraph | 4 KiB, 64 KiB | cut, ellipsis |
| atlas; glyph size | 2048 square; 256 px | reset and re-record; scaled |
| style classes | 1,024 | 0 returned |

| Failure | Behaviour |
|---|---|
| out of memory | the program ends with a message (engine rule) |
| unbalanced begin/end, building outside a build | assert in development; release closes open boxes, ignores |
| dead surface | reported once, nothing happens |
| unreadable font | diagnostic, id 0, which draws with the default face |
| no system font service | built-in and added fonts, one diagnostic |
| painter cannot be made | diagnostic; the context works without drawing |
| NaN or negative size | treated as zero |
| hostile text or font | U+FFFD; face rejected; fuzzed |

Project text (entity names, strings from packs) is data: no markup, no `##`, no format strings. Set
`SHOW_CONTROLS` wherever a direction override could mislead, such as file names.

## 14. Cost

* A node is a few hundred bytes; 4,000 nodes about 1 MB. Atlas 1 to 4 MB. Draw list 64 bytes a quad.
* A steady screen takes nothing from the engine allocator: nodes are pooled, per-build data is in arenas,
  layouts are cached. HarfBuzz and SheenBidi use the C heap when they shape something new.
* Binary size of FreeType, HarfBuzz, SheenBidi and libunibreak is the main risk to the 5 MB web budget. It is
  unmeasured; Phase 1 measures it. HarfBuzz's tiny profiles are not an option: they drop variations and the
  Apple shaping tables that the emoji font needs.

## 15. Test plan

* **Unit (headless)**: each layout rule including overflow and stack anchors; identity under reorder, filter,
  duplicate keys and focus healing; routing order, capture, consumption, focus loss; spatial navigation; edit
  phases including vanishing box and click-elsewhere; virtualisation at 100,000 and 10 million rows; tree
  open, reveal, range select; expression parser; dump and find; audit mode catches a missed invalidate.
* **Text**: grapheme, word and line boundaries; bidi caret, hit and selection against hand-checked cases; mixed
  Latin, Arabic, Han and kana fallback with a fake provider; invalid UTF-8; atlas growth, reset and epoch.
* **Allocation**: with a counting allocator, 1,000 updates of a HUD with a changing number add nothing after
  warm-up; an idle `on_demand` surface returns `SPFX_UI_SLEEP`.
* **Images**: a gallery of every widget, state, theme, density, at scales 1, 1.5 and 2, with bundled fonts.
* **Fuzz**: number expressions; font bytes; arbitrary text and widths through layout and caret calls; random
  event streams against a fixed screen.
* **Platform checks by hand**: a real Japanese input method and dead keys on each system; trackpad scrolling.

## 16. What should feel better than in Godot and Unity

One toolkit for editor and game rather than several; text that is sharp on 1x screens and right in every
script; menus that work on a gamepad with no setup; a HUD from C in thirty lines with nothing to invalidate; an
editor that uses no processor when nothing happens; and a UI that tests and tools can read and drive. These
are aims: our own side is measured, the others are known only from their documentation.

## 17. Unverified

* Candidate window and composition behaviour with real input methods on all three systems; dead keys.
* Whether Cocoa emits a late commit when text input stops; the discard rule covers it either way.
* DirectWrite and fontconfig paths: not yet tried.
* Accent, contrast and motion preferences on Windows and Linux.
* Trackpad precision and momentum through SDL wheel events.
* `k` for light text on dark; 1x display quality.
* Frame cost, node size and binary size figures above.
* The PingFang fallback on macOS before 15.4, and finding a face in a collection by its PostScript name.
* The header drafts have not been compiled.
