# Three directions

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

**Gives up** the overview. What is in the scene shows only when the outline is opened, and the card is somewhere else
each time, so the hand never learns where a value is. Comparing two things means going back and forth.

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
