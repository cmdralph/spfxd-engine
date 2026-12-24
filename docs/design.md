# Look and feel

How the editor, the templates and the games look, move and speak. One design owner keeps this file. Everybody else
builds with the tokens and components named here and asks when something is missing. Read `rejected.md` first.

The three arrangements of the scene screen are in `design/{canvas,bench,pages}.md`. What a person can do there, with every
word, key, menu and refusal, is one list for all three in `design/actions.md`. What each round of looking found weakest,
and its fix, is one line in `design/rounds.md`.

## 1. What it should feel like

**A well-kept workshop at night, with the game as the brightest thing in it.** You sit down, see your game, and the
tool you need is within reach. Nothing blinks for attention.

* **The game comes first.** It has the most saturated colours, the most movement and the most room. The editor is quiet
  around it: near-neutral surfaces and one accent.
* **Direct.** Whatever you point at answers in the next frame. Values are dragged where they stand and the game changes
  under your hand. No Apply buttons, and no dialogs for things that can be undone.
* **Honest.** It never shows a control that does nothing, a number it doesn't know, or progress it can't measure.
* **Calm.** A mistake is a sentence with a way out. Nothing opens over the thing you are looking at.
* **The same everywhere.** One thing has one look, one name and one shortcut on every screen.

A screen is good enough when all of these are true. "It works" is not on the list.

1. Half closed eyes still show what matters most: the game, then the selected thing, then the one main action.
2. Any part, cut out alone at full size, looks finished: baselines, gaps, edges, icon weight.
3. A person who has never seen it can say what can be changed and what can't.
4. Doing the common thing feels faster than thinking about it.
5. It still looks right at 1280 × 720, in light and dark, at 1x, with long names, with nothing in it, and with too much.

## 2. Rules

**Type.** The system's own face, in few sizes. Hierarchy comes from size and weight, then from muted text, last from
lines. Never from capitals or letter spacing.

| Token | Size | For |
|---|---|---|
| `TEXT_S` | 12 | units, counts, keycaps, tooltips. The smallest text there is |
| `TEXT_M` | 13 | everything you read or change |
| `TEXT_L` | 15 | the name of a panel or section, sentences in Pages |
| `TEXT_XL` | 20 | the selected thing's name, where it leads a page |
| `TEXT_XXL` | 30 | one line on a start screen |

Weights: 400 to read, 500 to press, 600 for names. A line never changes weight when its state changes, because it would
move its neighbours. Numbers that change have digits of equal width. Text that wraps has lines of 1.4 times its size and
stays under 70 characters wide. In a line, words, fields and numbers share the baseline; what has no text (icon, slider,
swatch, picture) is centred on the height of the capital letters.

**Space.** 4, 8, 12, 16, 24 (`SPACE_XS` to `SPACE_XL`) and nothing between. Things that belong together are 4 or 8
apart, groups 16, sections 24. Prefer space to a line, and a line to a box. Left edges line up over the whole height of
a panel: labels on one edge, values on another. Controls and rows are 26 high, targets at least 24.

**Colour.** Neutral surfaces, one accent, and four meanings.

* The accent marks selection, focus, links and the one main action. At most one filled button is in view.
* Meanings: problem (`DANGER`), warning, success, and changed while playing (`CHANGED`). Each comes with a word or icon.
* Lines over the scene are white with a dark edge (`OVERLAY`, `OVERLAY_EDGE`), because no accent is visible on all art.
* Text reaches 4.5:1, and anything you must see to use the screen reaches 3:1. A test checks every theme.

**Edges and depth.** What touches shares a hairline. What floats has a shadow and `RADIUS_M`. Nothing has both a border
that can be seen from afar and a shadow. Fields are a quiet fill with a quiet edge. Hovering makes the edge strong,
focus rings it. A fill says "this is a value, and you can change it", so **plain values that can't be changed never have
one**, and neither do buttons: they are an edge around a word, and only the main one is filled. A choice is a value and
looks like a field. At one level of nesting there are no more boxes: groups inside a panel use space.

**Icons.** Line drawings on a 16-point grid, strokes of 1.5, round ends, in the colour of the text beside them. Icons
stand with a word, except where a row of them is quicker to read: play, pause, step, close, undo, redo, add, the grid, the
magnet, "…", and the kind of a thing in a list. Those have a tooltip. Filled shapes only for play, pause and stop.

**Motion.** It explains where something came from. It is never decoration.

* 80 ms for hover and press, 120 for a fade, 160 for something that moves, 200 for a panel. One curve: quick at first,
  soft at the end. A new motion starts from where the old one is.
* What follows the hand (dragging, scrolling, scrubbing) has no easing at all.
* At most one thing moves at a time, by the shortest way. Nothing bounces, pulses or loops.
* With reduced motion things appear in place. Short fades stay.

**Speed is part of the look.** Hover, press and scrubbing show in the next frame. Selecting shows its properties within
the same one. Play shows a running game in under 300 ms on the sample project, or says what it's waiting for.

**Wording.** Plain English in sentence case, no full stop on labels, no exclamation marks. American spelling on screen.

* Buttons say what happens: "Keep", "Discard", "Add sprite". Not "OK", "Apply" or "Submit".
* The person's words: thing, scene, picture, script. Not entity, node, asset or instance.
* A problem has three parts: what went wrong, where, what to do. "The gate has no picture. gate.png was moved or
  deleted. Choose another one, or put the file back."
* An empty place says what belongs there and offers the way to get it, in one line.
* Units are written out in tooltips and short in fields: m, m/s, s, °.
* Shortcuts are written as the system writes them: ⌘K, Ctrl+K.

**Sound.** The editor is silent. Sounds belong to the game, and while editing you hear only what you asked to hear.

**Input.** Everything works with the keyboard alone, and focus is always visible after a key was used. Pointer shapes
say what a drag will do before it starts. A drag can always be cancelled with Escape. Every change undoes in one step.

## 3. The screen that decides

The scene screen, on one real project, with everything real: outline, scene, properties, play controls, problems.
Same content and same commands in all three, so that only the idea differs. No drawn controls for later features: no
timeline tab, no search box, no file browser, no export button until they work.

| | Canvas | Workbench | Pages |
|---|---|---|---|
| Idea | the game is the window | everything has one place | the game explains itself |
| The scene has | all of it | the middle, about 60% | the left half, whole and never covered |
| Outline | a panel you call and dismiss | always there, left | an index under the scene |
| Properties | a small card beside the thing | a table with a column for now and for saved | sentences you can edit |
| Shows first | the few values that matter | every value | what the thing is and does |
| Tuning while playing | drag on the card, keep in one bar | keep or discard in the row itself | a paragraph per change |
| Problems | at the thing itself | a strip that lists them | the first paragraph on the page |
| Text, row height | 13, 26 | 12, 22 (compact) | 15, 30 |
| Accent | lantern amber | the system's | ink, with green for links |
| Best at | seeing, placing, small screens | many things, long days, 3D | first hours, reading, teaching |
| Pays with | no overview at rest | the scene is never large | few values in view at once |

A choice between them is a choice of structure. If someone can turn one into another by swapping colours, it has failed.

**What was weakest in the mockups, and what changes**

* **Canvas** called itself chromeless and then kept a full top bar and an inspector parked at the right edge: a docked
  editor with rounded corners. The bar goes. The title is in the window's own title bar, and the controls are one small
  pill at the bottom. The inspector becomes a card that opens beside the thing with only the values that matter. The
  beige light theme fought with the art and becomes paper white.
* **Workbench** was a well-typeset Unity: a strong box around every value, hints in four places, and no idea of its own.
  Its idea is now the table. While playing, every property shows the running value beside the saved one, in place, so
  "what did I change?" is answered by looking. Boxes, key hints and the second toolbar go.
* **Pages** dressed up as a book, with a paper colour, a fold and a shadow in it, and four colours for kinds of things.
  Costume is not an idea. The idea is prose: you read what the fox does and change a word. The dress goes, the type gets
  better, and the scene gets its half without frames around it.
* **All three** boxed every value, had two or three sentences of help in view at all times, and showed a jump arc the
  engine cannot know about. Now values are quiet, help is in tooltips and in what things are called, and instead of a
  guessed arc the scene shows the **trail** of the selected thing: where it really went, this run and the one before.

**Shared by all three**

* What can be done, its words, its keys, the menus, the reasons why not, renaming, adding, switching off, moving, scenes
  and saving are the same everywhere: `design/actions.md`. Escape belongs to the game while it plays. The grid is off at
  first and in 2D lies over the pictures, or a backdrop would hide it.
* Everything that floats over the scene in all three (the notice line, the thing that waits for its place, the axes, the
  marks, the words in an empty scene) lies in the scene's own box and is built once, by `look_scene`.
* Playing is a copy, and it shows: a 2-point accent line around the scene, the filled button turned into Stop, and the
  words "Playing a copy" once. Nothing else moves when play starts, so the hand finds everything where it was.
* While playing, dragging a value doesn't take the keyboard from the game: one hand steers, the other tunes.
* A value changed while playing is marked in place with `CHANGED` and what it was. Keep writes it to the project as one
  step. Discard puts it back. Stop changes nothing about them: they stay listed until decided.
* In a component, fields that were set by hand come first and always show. Fields still at their default fold into
  "9 more", which stays open once opened. A script's own fields come right after the position, because they are what the
  person made. A field never disappears while the thing stays selected.
* Another arrangement shows the same stretch of the scene, and a thing that F brought close as its own F would. Where
  the scene gets lower, the chosen thing, or else the one that is played, stays in view with the ground under it; if all
  of it was in view, all of it stays, smaller if need be. Going back changes nothing.
* Between 2D and 3D, what is chosen and in view, or else the one that is played, stays at the same place on the screen
  and keeps its size, wherever it stands and whatever is behind it. If it was in view as a whole, it is so afterwards;
  if a part of it was cut off, it doesn't move for that. Without either, what is in the middle of the view stays there.
  Back again before somebody moves the view is the old one exactly, or the same stretch of it if the scene has another
  width by then, unless it shows less of what was chosen or moved since.
* A thing whose file is gone keeps its place in the scene as a warning sign on a light disc, the other way round from the
  marks of cameras and lights.
* Pointing at a row lights the thing up in the scene, and the other way round.
* In the scene, a press selects and a drag moves. Shift adds, ⌘ toggles. During a drag Shift keeps to one axis and ⌘ turns
  snapping round. Dragging empty scene draws a box, in Canvas it pans and Shift draws the box. A thing that fills the
  view, like a backdrop, counts as empty until it is selected. In 3D a drag stays on the ground, not on the glass.
* While the game runs, clicks are the game's and ⌘-click selects. Paused, a plain click selects. Nothing in the scene can
  be dragged until Stop.

**From opening the editor to a running change, for someone new**

1. The editor opens on the project with the game in view and its main character selected. The one filled button on the
   screen says Play. (Under 1 s to usable.)
2. Play. The game runs where the scene was and has the keyboard at once. (Under 300 ms.)
3. Beside it stand the character's few values, named in plain words with units. They drag "Jump height" up and jump:
   higher. The trail shows the last jump and this one. (Nothing reloads.)
4. "Jump height was 2.5" with Keep and Discard. Keep. It is in the project and ⌘Z takes it back.

Under a minute, without a tour, a tip bubble or a tutorial. If a step needs explaining, the step is wrong.

**What this screen does better than Godot and Unity.** Claims from what their documentation says, not measured side by side.

* Changes made while playing can be kept one by one, or all, as one undoable step. In Unity they are lost on Stop.
* The game runs in place, with the selection, the view and the properties where they were.
* Values say what they mean with units and ranges, and those set by hand stand out from defaults.
* The trail turns "does this jump feel better?" into something you can see.
* A problem names the thing and the way out, and one key goes there.

## 4. Components

Made in `programs/editor/look/` from toolkit controls (`ui_widgets.h`), the same for all three directions. Sizes are the
comfortable density. Every one has the states normal, hover, pressed, focus and disabled where they make sense, and is
shown in the gallery.

| Component | Job | Its own states and size |
|---|---|---|
| Button | does one thing now | plain, main (filled, one per screen), quiet (no fill until hovered), danger; 26 high |
| Play control | Play or Stop, Pause, Step | starting, playing, paused; its width never changes |
| Icon button | an action that repeats in rows | 24 square, tooltip with shortcut; in rows visible on hover and focus |
| Keycap | names a key beside an action | 12-point text on a quiet fill, only where it is taught once |
| Field | one line of text | empty with a hint, editing, refused with the reason under it |
| Number | drag, type or calculate | set, default (muted), mixed ("—"), live, changed, at a limit; range line on hover |
| Choice, Switch, Color, Asset | the other kinds of value | same height, edge and states as a number |
| Property row | label, value, and what's special about it | default, set (dot before the label; a click on it, ⌘U or the menu of the line resets), changed, disabled with the reason |
| Section | one component and its fields | open, folded, "9 more"; at the right end "…", for a script "open" before it |
| Outline row | one thing in the scene | kind icon, name, crossed eye, problem sign; selected, hovered from the scene, off itself, off through its parent, made by the game, being renamed, carried |
| Name | what a thing is called, where it leads | the edge of a field when pointed at, a field while renaming; "Off" behind it; "…" at the end |
| Menu | what can be done with it | 160 to 360 wide, rows of `ROW_H`, shortcut at the right; dimmed lines say why in their tooltip |
| Pick list | choosing one of many: things to add, components, scenes | 260 wide, at most 14 rows; a filter from 13 entries on; picture or icon, name, muted note, check mark; nothing found: "Nothing is called that." |
| Notice | one sentence about what didn't happen | 32 high, or two lines in a narrow scene, 4 s, lower middle of the scene; stays while a place is looked for |
| Placed thing | what is about to be added | its picture at 60 %, dashed outline, or the mark of its kind |
| Panel | a titled surface | fixed (hairlines) or floating (shadow); title, one line of context, close |
| Problem | what, where, what to do | new, repeated (× 12), gone to with "Next problem" (on the ground of problems), fixed; goes to its cause on click |
| Change | one value tried while playing | "Jump height 2.5 → 3.4", Keep, Discard, or why it can't be kept |
| Scene overlay | outline, handles, trail, marks, axes, steps | 1.5-point white line with dark edge; same size at every zoom; left open where the view cuts the thing off; dashed (5 on, 4 off) for what is off or not there yet |
| Empty | says what belongs here | one line and one action |
| Tooltip | name, meaning, shortcut | after 500 ms, at once for the next one |

Details that make them feel right:

* **Number**: the whole field is the handle and the pointer shape says so. Drag starts after 4 points. Shift is fine, ⌘ is
  coarse. The pointer stays where it was when the drag ends. Digits don't jump while the value changes.
* **Outline**: names line up whether or not a row has children. Arrow keys select at once. A long name is cut at its end,
  with all of it in the tooltip.
* **Choosing in a list shows the thing** in all three: while editing, if less than half of it can be seen, the view moves
  to it in 200 ms, without zooming, into the part that nothing covers. It never gets closer by that, and zooms out only where
  less than half of the thing would be seen otherwise, as halfway between coins that lie far apart, or if the camera
  would stand in it. What fills an eighth of that part, such as a sky, counts as seen, and so do surroundings with
  nothing in them, which are everywhere. Adding to what is chosen moves nothing.
* **A double click in a list brings the thing close**, as F does, in all three. It is about what the first click was on,
  even if the rows have moved under a resting pointer since. Whoever moves on to another row clicks there for the first
  time, however quickly. A click that only closed a menu, or that switched something on with its crossed eye, is no first
  one either. With ⌘ or Shift held a double click only chooses. In the outline Enter brings the thing close too; on a
  page's index Enter opens the page of what is chosen.
* **Panels that float** open clear of the selected thing and of each other, stay in the window, and stay where the person
  put them, even over the thing. When there's no room they go to the edge.

## 5. Tokens and themes

Names and neutral values are in `include/spfx/ui_tokens.h`. Each direction is a theme that changes colours, a few sizes
and the density, in `look/theme_*.c`, plus its own arrangement. Code outside `src/ui/theme.c` and `look/theme_*.c` holds
no colour and no size. The system's accent replaces ours in Workbench. Canvas and Pages keep their own by default, since
the accent carries their character, with a setting to follow the system.

High contrast has black or white surfaces, full edges and no shadows. Whatever only a fill tells apart otherwise gets
an edge there: values in a sentence, chosen rows. Touch density is for games.

## 6. Games and templates

The editor steps back, and games do the opposite: each has one strong look of its own. These rules hold for all of them.

**Look**
* One idea per game, in one sentence, kept on the first line of its design note. Lantern Hollow: "A fox carries the only
  warm light through a cold dusk." Whatever weakens that sentence goes.
* A palette of at most 16 colours, with one that only the player and the things that matter to them may have.
* You can tell player, danger, goal and ground apart in a small grey screenshot. Background has less contrast than what
  you play with, always.
* Light comes from somewhere. One size of pixel or one line weight in the whole game, never mixed.
* The game's menus and score are drawn in the game's own style, never with the editor's theme, and work with a gamepad.

**Feel**
* A press shows in the tick that sees it. Then comes the animation.
* Every action has three answers: something moves, something sounds, something in the world reacts.
* Forgiving by default: 0.1 s to jump after leaving a ledge, 0.12 s to press too early, hit areas kinder than the art.
* Speeds up fast, stops faster. Falls faster than it rises. Lets go of the button, jumps lower.
* The camera leads where you go, lags a little, never shows what's outside the level, and shakes rarely and briefly.
* From failing to trying again: under half a second, with no screen between.
* All of these numbers are fields with a name, a unit, a range and a sentence of explanation. They can be tuned while
  playing and kept. None is a number in code.

**Kindness**
* The first level teaches by its layout. Text appears only when a player is stuck.
* Nothing depends on colour or sound alone. Shake and flashes can be switched off. Keys can be changed.
* A template is a small finished game, not a demonstration of features. It's fun for five minutes before anything is
  changed, and its files are named so that a beginner finds what to change.

## 7. How visual work is judged

1. Run it on the real project and use it: drag, type, tab, resize, play, stop, undo.
2. Look at full size at 1x and 2x, in light and dark, beside `references/` and beside the system's own programs.
3. Name the single weakest part in one sentence. Fix that one. Look again.
4. Write the sentence and the fix into `design/rounds.md`. At least five rounds before it is shown.
5. What is turned down goes into `rejected.md` the same day, with the reason as it was given.
