# Pages

**Idea:** a project reads like a well-set book: the game on one page, and on the facing page
plain writing that explains the thing you are looking at and lets you change it.

## Layout rules
* One header, two pages, one spine. No docks, floating panels or modal windows.
* The left page is always the world (scene or running game) with an index of what is in it.
* The right page is always one subject, chosen by selection: About it, Its rules, Its script.
  A sheet is its own subject, with the tabs Rules and As script.
* The spine sits where the right page needs it: 824 + rest for reading, 520 + rest for a sheet.
* A value inside a sentence is a field. Click to type, drag sideways to scrub, arrows to step.
* Kind = word + shape + colour: Character (circle), World (square), Logic (diamond),
  Sound (three bars).
* Underline = a reference to a thing, in its kind colour. Box = a literal value. Both edit on
  click and keep their size when a rule is selected, so words never move.
* What you act on most is written as sentences. The rest sits below them in aligned
  columns (Looks, Body, Lantern light), so values can be compared.
* A broken reference is marked where it is written (icon, words, fix) before Play is pressed.
* A section appears only if the thing has it. The rest are named in one "More about it" line.

## Small laptop to large screen
* Under 1200 px wide: one page at a time plus a narrow spread. The right page overlays the left
  from the edge, Tab flips between them, and the scene keeps its full width.
* 1200 to 1728: the spread shown here. The plate keeps its aspect; the index takes spare height
  and scrolls on its own. Right page scrolls, its heading stays.
* Over 1900: the right page stops at 720 px (a comfortable line length) and the scene takes the
  rest. A third page is only offered for script beside its sheet; it is never automatic.
* Text size follows the system setting; sentences wrap, so nothing is cut at 125% or 150%.

## How panels appear and disappear
* Nothing opens on top of the world. Selecting turns the right page (220 ms cross-fade).
* Choosing rules or script slides the spine (260 ms). Reduced motion: both are instant.
* Play turns the right page into "While you play": problems first, then undecided changes,
  then live values. Stop returns to the exact page you left.
* "What changed this?" is a quiet link on the line under the pointer or keyboard focus. It
  unfolds under that line and pushes content down; Esc folds it.
* The game shows the focus ring only while it has the keyboard. Esc then gives the keyboard
  back; a second Esc stops.
* The only floating things are completion lists and the command palette.

## Keyboard
* Cmd K: find or do anything (every command, thing, rule, asset, doc page).
* Cmd 1/2/3: About, Rules, Script (shown in the tabs). Cmd R: play. Cmd I: what changed this. Esc: stop, or close the innermost thing.
* Cmd L: fold the Luau under a sheet.
* V, B, A: move, paint, place. F6 pause, F7 step, F8 go to the next problem.
* Tab moves field to field down the page, in reading order; arrows move along the index.
* In a sheet: up and down pick a row, Return edits, Tab goes to the next word that can change,
  Cmd Return adds a rule, Alt up/down reorders.
* Menu bar shortcuts follow each system; Ctrl replaces Cmd on Windows and Linux.

## What it gives up
* Density: about twenty values in view for one thing, where a classic inspector shows thirty.
  Comparing many things at once needs a table page (not drawn here).
* Canvas size: the scene gets about 57% of the width, less than a canvas-first design.
* No free arrangement of panels. Experts who want script, scene and profiler together get at
  most a third page.
* Sentences are costly to translate: each behavior needs a whole-sentence pattern per language
  with movable fields, not glued fragments.
* Sentences are slower to scan than aligned labels once you know a behavior by heart.

## What the toolkit must support
* Rich text flow with inline widgets (fields and editable words that wrap mid-sentence).
* Proportional text in several weights and sizes, tabular figures, a monospace face, syntax colour.
* Rounded rectangles, 1 px, dashed and dotted borders, linear gradients (spine), one soft shadow.
* A scrolling page with a fixed heading; a split that animates its position.
* Line icons from SVG paths; images and a live game texture with overlays in screen pixels
  (selection, jump arc, row markers stay 12.5 px or more at any zoom).
* Anchored completion lists that stay on screen; focus rings; reading order for screen readers,
  with each sentence read as one line and its fields announced by name and unit.
* Design tokens for every colour, size and duration (tokens.css), switchable at run time.
* The schema must give each property a sentence pattern, a unit and a plain name.
* The runtime must record the last writers of a property, for "What changed this?".
