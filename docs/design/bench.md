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

* **Top bar**, 34: scene name left; Play, Pause, Step in the middle of the window, always all three (Pause and Step are
  disabled while editing, so nothing appears or moves); undo, redo, grid and zoom right.
* **Outline**, left, 232 (180 to 400). A filter field on top, always there: typing in it leaves only matching things and
  their parents. Right edge of each row: problem count, then switched on or off.
* **Scene**, middle, takes what is left.
* **Properties**, right, 344 (280 to 520). A header with name and kind, then one table over all components:
  * label | value while editing.
  * label | **Now** | **Saved** while playing. The second column was there all along, empty and unlabelled, so the values
    don't move when play starts. Where both agree, Saved is muted. Where they differ, the row gets the changed wash; a
    click on the saved value goes back to it, and a click on the check mark beside it keeps the new one.
  * Section names stick to the top while their section scrolls.
* **Strip**, bottom, 26 high when closed: the latest problem in one line, and the count. It opens to 200 (100 to half
  the window) as a list: time, what, where, what to do. Printed lines of scripts are in the same list, muted.
* The name of a missing file runs on into the second column while that is empty, because it is what to look for.
* Nothing selected: the table shows the scene's own values, without column titles. Several things: shared rows, "—" where they differ.

## Playing and problems

* The outline keeps its rows and order. Things made by the game come at the end, with a muted name.
* All changes together: the header of the Saved column says "3 changed", with Keep all and Discard all.
* A new problem never opens the strip. Its line in the closed strip turns to the danger colour and stays until seen.

## Motion

None but hover fades. The strip and the columns open at once. This is the direction for people who want nothing to wait
for, and it should feel faster than the other two.

## Theme

Neutral greys, the system's accent, light or dark as the system says: the values in `ui_tokens.h`. Compact density,
hairlines, no shadows, corners of 4 on controls and none on panels.

## Sizes

1280 × 720: outline 200, properties 312, the scene keeps 768. From 1700 the scene takes the extra width. Every divider
drags, and a double click on it puts it back.

## What it pays with

* The scene never gets more than about 60% of the window.
* Values are far from the thing they belong to.
* It looks like work before it looks like play. The sample game has to bring the warmth.
