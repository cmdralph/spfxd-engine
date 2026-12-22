# Canvas

The idea in one sentence: the game is the whole interface, and every control appears beside the thing it
changes, then gets out of the way.

## Layout rules
- The scene always fills the window. Nothing docks, nothing reserves space, there are no tabs or modals.
- Always present: the 48px top bar (project, level, search, Saved, Undo, Export, Play) and, when editing,
  Outline and Add bottom left. The bar does not change shape while playing: Play becomes Stop in place.
- A selection owns a name tag, a labelled tool strip 11px under it and a property sheet.
- The sheet sits at the right edge and the camera pans so the selection and its overlays sit just left of it.
- Surfaces are content height, never full-height walls. They scroll inside and keep their header on screen.
- One header for every surface: title, one line of context, optional action, Pin, close. The Esc keycap is
  shown only where Esc will act next. A surface that did not open itself has Pin lit as "Pinned".
- One warm accent. Solid fill only for Play/Stop and the one suggested action (Use "opening", Play template).
  Keep and Done are outlined in it. Selection, focus and unkept also carry a shape or words.
- Game HUD is drawn by the game in its own pixel style and never follows the editor theme.

## Small laptop to large screen
- 1280 x 720 (checked, shots/laptop): same widths, the camera re-frames, the event sheet is 39% of the
  window, the view cluster steps left of a tall property sheet, the play strip steps left of the pinned sheet.
- 1440 x 900: as drawn.
- 2560 x 1440 and up: surfaces do not stretch; the extra room shows more level and holds more pinned ones.
- Under 1100 wide is not designed: search would have to collapse and one surface replace another.

## How panels appear and disappear
- Select: the sheet fades and slides 8px in 180ms. While dragging the object it fades out.
- Deselect or Esc: it leaves. Pin keeps it as the selection changes. Esc closes the newest surface first.
- O opens the outline as a left drawer. A opens "Add to level"; choosing something hides the selection tools
  and puts a ghost on the cursor with its instruction beside it.
- Popovers ("What changed this?", pick lists) attach to the row that opened them, with a notch.
- Problems stand beside the object at fault, with a line that ends on its outline.
- Play keeps the scene. A border, a sentence and Stop say it is a copy; the strip says keys go to the game.
  Live changes collect in one bar: Keep or Discard. Stop asks in that bar, not in a dialog.
- Placement order: stay in the window, keep clear of the bar, then of other surfaces, then of the subject.
- Reduced motion: no slide or fade.

## Keyboard
- Cmd+K search or do anything (every command and object). Cmd+P play and stop. F6 pause, F7 one frame.
- O outline, A add, F frame selection, arrows nudge (Shift: one tile), Cmd+D duplicate, Cmd+E script.
- Tab goes selection, tool strip, sheet. In the event sheet it walks the underlined words; N adds a row,
  Alt+Up/Down reorders, Cmd+F finds, Enter is Done, Esc is Cancel.
- Cmd+. shows all properties. Cmd+Enter keeps live changes, Cmd+Backspace discards: plain letters go to the game.
- Ctrl replaces Cmd on Windows and Linux.

## What it gives up
- No standing overview: hierarchy, assets, properties and script are never all on screen at once.
- Surfaces cover part of the level, so camera re-framing and placement have to be very good.
- Position is less predictable than a fixed inspector; pinning is the answer, and it costs a click.
- Long script writing fits poorly in a floating surface; it needs a full-height mode that is not drawn here.
- Comparing two objects means pinning one first. Dense 3D work may want docks more.

## The toolkit must support
- Rounded rectangles, 1px and 2px borders, dashed strokes, flat fills, linear gradients, one soft shadow.
- Text: system fonts, two weights, tabular figures, monospace, wrapping, inline word slots inside sentences.
- Line icons from SVG paths, simple paths (notch, leader line, curve), images and thumbnails.
- Surfaces anchored to world objects or rows, with collision-aware placement, z-order and camera panning.
- Scrolling inside surfaces, popover lists, drawer, drag to reorder, hover and focus row actions.
- Focus order and screen-reader names across floating surfaces. Redraw only on change.

## Sources and states
tokens.css is the single source of editor style. src/build.py inlines it, the shared CSS and src/lib.js into
each screen. Open with #light or #dark; also scene.html#dark-outline, scene.html#dark-add, sheet.html#dark-luau.
