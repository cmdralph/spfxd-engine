# Workbench

**Everything has one place, and nothing ever moves.** After a day your hand knows where each value is.
Common rules are in `../design.md`. This file says only what is different here.

## What changed since the mockup

* It was a tidy Unity with no idea of its own. Its idea is now the **table with two columns, Now and Saved**, which
  turn into Saved and Tried after Stop, so that the left one is always what the control changes.
* Strong boxes around every value are gone. The table's lines carry the structure, and a value shows its edge on hover.
* Key hints in the bars, the second toolbar, the file list and tabs for tools that don't exist yet are gone.
* It is dense: 12-point text and rows of 22, so that a whole thing fits without scrolling.

## The screen

* **Top bar**, 34, on one line:
  * Left: the scene's name (opens the scenes), then in `TEXT_S`, muted, "Unsaved" or "Playing a copy 0:12". The name is
    at most 200 wide.
  * Middle of the window: Play, Pause, Step, always all three (Pause and Step are disabled while editing, so nothing
    appears or moves).
  * Right: undo, redo; 8; grid, magnet, the step (56, always there, muted and disabled while nothing snaps), 2D or 3D,
    zoom, "…" (the menu of the scene).
* **Outline**, left, 232 (180 to 400). On top the filter field, always there, and +. Typing leaves only matching
  things and their parents; the row of the first match lights up, and Enter chooses it and empties the filter, so that
  it stands among its neighbours. Right end of each row: the crossed eye of what is off, then the sign of a problem,
  each in its own column of 22, so that they line up. While nothing is off and nothing is wrong the names have that
  room.
* **Scene**, middle, takes what is left.
* **Properties**, right, 344 (280 to 520). A header with kind icon, name (a click renames it), "Off" if it is, and "…",
  which stays at the right end when "Keep 3" and "Discard all" come before it. Then one table over all components:
  * label | value while editing.
  * label | **Now** | **Saved** while playing. The second column was there all along, empty and unlabelled, so the values
    don't move when play starts. **Saved shows a value only where it differs**, or the one that does would have to be
    searched among thirty that don't. What the game itself changed has its saved value muted. What the person changed
    gets the changed wash; a click on the saved value goes back to it, and a click on the check mark beside it keeps
    the new one. Its tooltip is "Go back to the saved value: -6, 0, 0 m". Where the game had changed the value first,
    that isn't what it was right before the change. The way back to that is "Discard" in the menu of the value, and in
    the header (`actions.md`).
  * What the game made has nothing saved. Its cell has what the value was before the change, and a click is "Discard".
  * With several things chosen that don't agree the cell has "—", and so has Tried after Stop. The tooltips are then "Go
    back to the saved values", "Forget the tried values" and "Keep the tried values", never one of the numbers.
  * The title over the values is "Value" while editing: there is nothing to tell apart, and what isn't saved yet isn't
    "Saved". With tried values left it is "Saved", beside "Tried".
  * The transform comes first, then scripts, then the rest. For surroundings with nothing in them it comes last, as a
    place means nothing there. It isn't left out as in Canvas and Pages: this table promises every value of a thing, and
    one that is missing would have to be looked for.
  * **Section names stay in view** (`SPFX_UI_STICKY`): the band with the name lies at the top of the table for as long as
    a row of its section is in view, and the next band pushes it out. It keeps its fill (`LOOK_BAND`) and gets the
    hairline under it that every row has. It never lies over the focus: what the keyboard reaches scrolls clear of it.
    At its right end "open" for a script, and "…".
  * The last row of the table is "Add a component", as high as any row, with a plus where a section has its icon.
* **Strip**, bottom, 26 high when closed. From the left: the sign and "3 problems", a hairline, the latest problem in
  one line, and at the right end its place as a link ("fox.luau, line 139"), its fix and the arrow that opens it. Only
  the sign and the number have the problem colour, until they were looked at; a single problem has no number, so then
  the sentence has it. It opens to 180 (100 to half the window) as a list with the newest on top. Two kinds of rows on
  the same three edges:
  * A problem takes two rows of 22: its sign, the sentence, and at the right end, in `TEXT_S`, the place ("dusk,
    Signpost") as a link; under the sentence, muted, what to do, and behind it the fix. A long sentence is cut, with all
    of it in the tooltip. Without anything to do there is no second row.
  * **What a script printed**: one line, muted, no sign; in front of it the time of the game in `TEXT_S` with digits of
    equal width, `12.4 s`, in the column of the signs (48 wide); at the right end the place as a link, "player.luau, line
    12". The same line again counts up, "× 12", instead of filling the list. Long lines are cut, with all of it in the
    tooltip.
  * **The one that "Next problem" went to** has the ground of problems behind its rows, from edge to edge, and a line
    around them with high contrast. Without it, going on among lines that are all in view changes nothing on the screen.
    It stays until the next one; what is wrong with a thing has it only while that thing is chosen.
    Going to a problem about a file leaves nothing chosen, as in Canvas and Pages: the table would go on about a thing
    that has nothing to do with it.
  * What is only good to know ("This file was "art/coin.png" before.") has the "i" in a circle, muted. The triangle, in
    whatever colour, says that something is wrong. It stands last, below what was printed.
  * Problems come first, newest on top, then what was printed, play by play.
  * Under everything that a play printed, a line across the list says "Played at 14:02" in `TEXT_S`, because the newest
    is on top. What the play before printed comes below that line and goes with the next play.
  * Its head says "2 problems, 14 printed lines", only what there is, or "No problems", with "Clear" at the right for the
    printed ones and the notes. A line that came twelve times is one line. The list stays at the
    top, with its newest line, unless it was scrolled away.
* The name of a missing file runs on into the second column while that is empty, because it is what to look for.
* **Nothing selected**: a scene has no values of its own today, so the table shows none and has no column titles. The
  header has the scene's name with "…", and under it stand, from the top: "37 things" in one muted line, "Choose
  something in the scene or in the outline to see its values.", the link "Start with Fox", and in an empty scene "Add
  something" instead. The day a scene gets values, they come here as an ordinary section.
* Several things: "3 things" with the shared rows, "—" where they differ, and only the components all of them have.

## Playing and problems

* The outline keeps its rows and order. Things made by the game come at the end, with a muted name.
* All changes together: "Discard all" and "Keep 3" stand in the header of the properties, before its "…" (with only
  one, "Discard" and "Keep"), also when what was changed is about other things or nothing is chosen. Nothing appears in
  the table for it, so no row moves. The name gets shorter for them, but keeps 64. In a panel narrower than 400 the
  crossed eye alone says that the thing is off, in the place of the kind icon, until nothing is tried any more.
* A value of a thing that is gone can't be kept: "Keep" is disabled and says why in its tooltip. "Discard" stays.
* A new problem never opens the strip. Its line in the closed strip turns to the danger colour and stays until seen.

## Motion

None but hover fades. The strip and the columns open at once. This is the direction for people who want nothing to wait
for, and it should feel faster than the other two.

## Theme

Neutral greys, the system's accent, light or dark as the system says: the values in `ui_tokens.h`. Compact density,
hairlines, no shadows, corners of 4 on controls and none on panels.

## Sizes

* 1280 × 720: outline 200, properties 312, the scene keeps 768.
* 900 × 700: outline 180, properties 280, the scene keeps 440. In between, up to 1280, the
  same two widths as here; from 1440, those of "The screen".
* Properties narrower than 300: the labels have 96 and the second column 68, instead of 32% and 27% of the width; the
  room beside the words of that column is 4 instead of 8, and the check mark's button 18 instead of 22 wide. So a value
  still has its unit beside it.
* While nobody plays and nothing is tried, the second column is empty. Three numbers with their letters take about
  four fifths of it then, half as much room again as their own column has. So "X -4.5" keeps its letter at 900 × 700,
  and X and Y stand above those of the rows with two. While the column is in use, a long number may go without its
  letter: the place tells which one it is.
* A box to tick and a colour begin where the words in the cells do, so that all values stand on one edge. Their labels
  get that room: "Flip horizontally" is whole in every width.
* A number in the second column is never cut in its middle, because it would look like another one. Where room lacks,
  the unit goes first; then the parts that are the same as beside it, with letters for the others: "Z 12.5"; in the end
  only the letters are left: "X, Y". A single number that doesn't fit is "…". The tooltip has all of it.
* Nothing leaves the top bar while there is room. What would come closer than 16 to Play goes: at the right the step of
  the magnet, at the left the word after the scene's name. The magnet is still in the menu, "unsaved" in the
  window's title, and the frame around the scene says that a copy plays. It is
  reckoned with the widest words there can be ("Playing a copy 1:00:00"), so that nothing comes and goes by itself.
* From 1700 the scene takes the extra width. At 2560 × 1440 nothing else changes: the panels don't grow, because the eye
  would have to travel from a name to its value.
* Every divider drags, and a double click on it puts it back. What a person dragged wins over the widths above as long
  as the scene keeps 320.

## What it pays with

* The scene never gets more than about 60% of the window.
* Values are far from the thing they belong to.
* It looks like work before it looks like play. The sample game has to bring the warmth.
