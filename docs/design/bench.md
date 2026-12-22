# Workbench

**Idea:** every tool has one fixed place, so finding things is memory, not search.

## Layout rules
* Four places: outline (left, 240), scene (centre), properties (right, 320), strip (bottom). Plus a 44px top bar.
* Outline answers "what is there", properties "what is this", the strip "what does it do", the scene "how it looks".
* Nothing docks or stacks. No modal windows. Menus, the command palette and tooltips are the only overlays.
* Play and Stop share one slot in the top bar. Pause and Step appear to its right and move nothing.
* The outline has the same rows while editing, on a sheet and playing. Only the end notes change. Counts stay
  in the right-most place; row references carry a sheet icon and the word "row".
* Under the outline, one slot holds Files or Variables, at the same height on every screen. Play selects Variables.
* Playing never reorders properties. Live values replace saved ones where they are.
* A context line under the scene toolbar says when the scene is showing something special, with a way to stop.
* 4px grid. List rows 28, property rows 32 (a 28 control plus 4), targets at least 24.
* Borders mean "you can type here or press this". Read-only values are plain text.
* Tabular figures. One number field: axis letter, value on the left, unit on the right. Choices have a chevron.
* Help text shows only under the focused field.
* Accent means focus, selection or the one main action. Error and changed colours always come with words.

## Small laptop to large screen
* Below 1280 wide: outline 208, properties 280; bar buttons drop their key hints, strip hints hide.
* Below 1100: the outline narrows to icons with names on hover (⌘\ reopens it). Properties never hides itself.
* Sheet columns are proportional and sentences wrap between words that belong together.
* Above 1700 the scene takes the extra width. Above 2200 the strip may be pinned beside the scene.
* Columns scroll and show a scroll bar. An open strip is at most 60% of the height, remembered per tab.

## How panels appear and disappear
* Columns are always there and follow the selection; an empty selection shows level settings.
* The strip is closed to 36px of tabs, each with a chevron. It opens by click or ⌘1 to ⌘4, upward, in 160ms
  (instant with reduced motion). The order never changes.
* Problems opens itself once for a new error during play, unless another tab is open: then only its count changes.
* Mistakes that can be known early (a missing file) show in the sheet and the Problems count before play.
* Advanced things appear in place: jump arc with the fox selected, the choice list while editing a word,
  Keep and Discard only after a live change, "What changed this?" under the value that was asked about.

## Keyboard
* ⌘K runs any command. Tab moves between controls; F6 jumps between the four places.
* Scene: V select, G move, B tiles, A add, F frame, arrows nudge.
* Play: ⌘R play or stop, ⌘P pause, ⌘→ one frame, ⌥⌘K keep in file, ⌥⌘⌫ discard.
* Sheet: ↑↓ rows or choices, Enter edits or accepts, Tab next word that can change, ⌘Enter new row.
* Problems: F8 next, Enter applies the suggested fix.
* Esc closes one thing, innermost first: choice list, field or word edit (value restored), explanation,
  highlight. Esc never stops the game, so games can use it.
* Windows and Linux show Ctrl for ⌘. Single-letter keys are off while a text field has focus.

## What it gives up
* The scene is never as large as in a canvas-first design: about 61% of the width at 1440.
* No custom arrangements: no Sheet beside Script, no two properties panels.
* It looks like a tool before it looks like a toy; the first run relies on the big Play button for warmth.
* An open sheet leaves a short, wide scene and a short outline. A node graph would not fit this strip well.
* Values are edited far from the object, and long property lists scroll.

## The toolkit must support
* Fixed columns with draggable splitters, clipping, scrolling with a visible bar, virtualised lists and rows.
* Rectangles with per-corner radius, sharp 1px borders at any scale, flat fills, gradients, inset edge bars.
* Text: system fonts, two weights, tabular figures, underline, wrapping, mixed styles in one line, measuring.
* Sentence rows: each editable word is a focusable, hit-testable span, at least 24px tall, never split.
* Fields with caret, selection, IME, drag-to-scrub numbers and units; checkbox; choice list.
* Line icons from SVG paths, images and thumbnails, soft shadow for the few overlays.
* Scene overlays: outlines, handles, dashed curves, and labels pinned to a world point, sized from their text
  and kept inside the viewport.
* System accent colour, darkened or lightened as needed to keep 4.5:1.
* Light, dark, reduced motion, screen-reader tree and a visible focus ring on every control.
* The sky, glow and art in the mockups are game rendering, not toolkit features.
