# Three arrangements

The same real screen, with the sample game Lantern Hollow open in it, arranged in three ways. All three work on one
session, so switching (Cmd+1, 2, 3, or `editor --look=canvas|bench|pages`) shows the same moment. What they have in
common is in `../design.md`, the details of each in `canvas.md`, `bench.md` and `pages.md`.

Try the same thing in each: click the fox, press Cmd+R, jump with Space, change "Jump height", jump again, stop, and
keep the value or not. The last jump stays as a line and the one before as dots.

## Canvas

**Idea.** The game is the window. A card with the values appears beside what you click and leaves when you click
elsewhere. Everything else is one small bar at the bottom.

**Best at** seeing and trying the game. The scene is always as large as the window, playing changes nothing around it,
and a beginner meets one thing at a time.

**Gives up** the overview. What is in the scene shows only when the outline is opened, and the card opens where it
hides least, so for another thing it can be in another place until it is dragged to a fixed one. Comparing two things
means going back and forth. While the game runs the card stays where it is, and the level can pass behind it.

## Workbench

**Idea.** Everything has one place and never moves: outline, scene, and a table that shows the running value beside
the saved one.

**Best at** speed and large scenes. About forty values and everything in the scene are in view at once, and people who
know other editors find their way at once.

**Gives up** room and warmth. The scene gets about 60 % of the window, a beginner sees many words that don't matter
yet, and it looks the most like other programs.

## Pages

**Idea.** The game explains itself. Beside the scene stands a page that says what the selected thing is and does:
"Jumps 2.5 m high." Change the word and the game changes.

**Best at** understanding. Nobody has to know what "coyote time" means to read "Can still jump 0.1 s after walking off
a ledge". What was tried is said in the same line.

**Gives up** density. A page shows about fifteen values, a known value takes longer to find, and every sentence has to
be written well, and again in each language.

## How fast they are

One frame at 2880 × 1800 with the fox chosen, in a release build on the owner's Mac: everything the processor does,
from the input to handing the picture to the graphics card. The middle of 300 frames, while other programs kept every
core busy. How long the graphics card draws isn't in it.

| | Nothing on the screen changed | The whole screen built anew | The same while the game runs |
|---|---|---|---|
| Canvas | 0.5 ms | 0.6 ms | 0.7 ms |
| Workbench | 0.5 ms | 1.0 ms | 1.0 ms |
| Pages | 0.4 ms | 0.9 ms | 1.0 ms |

A frame at 60 pictures a second has 16.6 ms, so speed doesn't decide between them.

## Which one opens first

All three stay (`../decisions/0004-three-arrangements-of-one-editor.md`). A new installation opens in **Canvas**. It is the only one where making the game and playing it look like the same thing, and the only one nobody
would mistake for another engine. The sample shows best in it, and it asks least of a beginner.

Its price is real: people who place a hundred things a day want the outline and the values in fixed places. A card can
be dragged to a fixed place already, and the outline stays open until it is closed. Both should be able to dock at the
sides next, so that it can be worked in like the Workbench on long days.

The Workbench is the safe choice: nothing about it has to be explained to people who know such programs, and nothing
about it is remembered. Pages reads best of all three, but its sentences are the costliest to write and keep right, for
every new component and script.

## What isn't there yet

What a person can do is the same in all three and built (`actions.md`). Of each arrangement's own finish these parts are
described in its file but not built yet.

* Canvas: the panels at the sides, the sheet in a narrow window, a problem's sign at the thing, the play time.
* Workbench: section names that stay in view, times and places of printed lines, the two columns of signs in the
  outline.
* Pages: what can be done as prose, the way back to the scene, the filter over the index, the arrow keys in it.

Headings can only be larger, not bolder, because the bundled font has one weight.
