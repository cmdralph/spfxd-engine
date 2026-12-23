# Pages

**The game explains itself.** Beside the scene stands a page that says in plain sentences what the selected thing is and
does. Change a word in it and the game changes.
Common rules are in `../design.md`. This file says only what is different here.

## What changed since the mockup

* The costume is gone: no paper, fold, page shadow or frame, and no four colours for kinds of things. What's left is
  the idea, set in good type with room around it.
* The scene has its half up to the window's edges, without a mat around it.
* Values are no longer boxes that chop a sentence into pieces. They stand on a quiet fill, as high as the line, in the
  weight of the text, so that the sentence still reads as one.
* The index under the scene is one list in the scene's own order, not four columns by kind.

## The screen

* Two halves with one line between them, which drags. Scene 56%, page 44%, the text at most 620 wide.
* **Left**: the scene, 16:10 or taller. Under it a line: Play, Pause, Step; then at the right the problems, +, undo,
  redo, the magnet with its step, zoom, "…" (the menu of the scene). While
  playing, everything right of the problems leaves, because nothing of it does anything then. In its place stand "Playing
  a copy 0:12" and how many values were tried. Under that the **index**:
  everything in the scene in rows of 30, in as many columns as fit, children after their parent. A scene with fewer
  than 7 things gets a lower one, but at least 90, so that finding keeps a row. Parts that are one row count one by one
  for that, or the scene would jump whenever they fold. It scrolls alone,
  between two hairlines, with 15 of room above the first row and below the last. As its height is a multiple of 30 and
  it comes to rest on one, the rows at both edges are cut in their middle where more follow, and never where nothing
  does. Nothing fades there: a pale row looks like one that is off. A chosen row comes up whole. Only an entry answers
  to the pointer, not the row across all columns; but the second click of two counts wherever the rows have gone under a
  resting pointer. Each level is 20 further in. More than six parts that are all alike, such as pieces of ground, are
  one row, "Ground, 15 parts", and links on its own page.
* **Right**, one page about one thing, read from top to bottom:
  0. Where it lies, as links in `TEXT_S`: "dusk › Coins". The first one leads to the page of the scene, so that there is
     always a way back.
  1. Its name in `TEXT_XL` (a click renames it, in a field as large as the name and as wide as the line) with "…" at the end of the column, beside the first line of a long one,
     and what it is in a line: "A sprite with the script player." If it is off, the line goes on, and no button stands
     beside the name: "It is off, so the game doesn't have it. *Switch it on*."
     If what it lies in is: "It is off because Coins is off, so the game doesn't have it. *Switch Coins on*."
  2. **Where it is**: "Stands at [2.8], [1.0]." Without letters, and in a flat view without what is 0 in depth
     for all of them. While it is being changed it stays, also at 0. Surroundings with nothing in them are everywhere, so
     their page begins with their light, and their place is under "Everything else", last and with its name.
  3. **What it does**: the script's fields as sentences. "Runs at [6 m/s]." "Jumps [2.5 m] high." With two scripts
     "What gate does" and "What solid does". What was set by hand has its dot in the page's margin, 14 before the text,
     while the pointer or the keyboard is in that part. A click on it goes back to the default, as everywhere.
  4. **How it looks**, the same way, only what was set by hand.
  5. **What is in it**: its parts as links, at most 24, then "and 12 more". Behind them "Add something".
  6. "Everything else" opens the remaining values as aligned label and value, a value at most 280 wide. The names of
     the components among them are as large as the labels, in full ink, 16 below the row above and 4 above their first.
  7. **What you can do with it**, below everything: one paragraph that says the actions as a person would, every verb a
     link (below).
* **Headings** are 20 high, between the name and the text, with far more room above than below, so that the parts of a
  page show before a word of it is read.
* **The heading of a script** has "Open" behind it as a link in `TEXT_M`, and every heading of a component its "…" at the
  end of the column, only while the pointer or the keyboard is in that part, so that the page stays a page.
* **What you can do with it**, one thing:
  "It can be *renamed*, *duplicated*, *copied*, *cut*, *switched off* or *deleted*. It could also have *another
  component*, or *something inside it*. In the list it can go *up*, *down*, *into Coins* or *out of Level*."
  If it has none yet, "It could also have *a component*". What can't be done now isn't said, so the paragraph is always
  true: a thing at the top of its list "can go *down*". Of
  several things: "They can be *duplicated*, …". The links do the same as the menu, and their tooltip has the key.
  While playing the paragraph is "Stop the game to change more than these values. *Stop*".
* **Every line of these sentences is 25 high**, with a value in it or not, also with a box to tick, so there are two
  distances and no more: 30 from line to line where a sentence goes on, 37 where the next one begins. In a window of
  900 × 700 eight sentences of the fox's script stand there whole.
* With high contrast a value that can be changed has an edge. A comma or a full stop behind it stands 2 away from that,
  or it would look like a part of it.
* A sentence comes from the field's `says` pattern, which has neither unit nor full stop: the value brings its unit.
  Without a pattern the line is "Label [value]", with values on one edge. A page may mix both and must still look
  deliberate.
* A text in a sentence is as wide as what it says, from 40, so that an empty one can be clicked, to 280, the most that
  any value gets. A longer one is cut at its end; the sentence goes on around it.
* What can't be changed here, such as a thing that is referred to or a list, is one of the words: muted, without a fill,
  and as far from its neighbours as any word. Beside a label it begins where the text in the fields does.
* What belongs together goes to the next line together: a value with its comma, its full stop or its unit, also where
  the unit is a word of the sentence ("0.9 m away"), and the links behind a sentence ("Keep Discard", "Rename to color
  Show Signpost"). Only links that are longer than a line part from each other.
* **Nothing selected: the page is about the scene.** From the top: "A scene of Lantern Hollow with 40 things in it.",
  and if so "It has changes that aren't saved. *Save* them, or *go back to the saved version*."; "Choose something in
  the scene, or in the list below it, to read about it here." with a link to the thing that is played; what has a
  script, as links; **What you can do here**: "*Add something*, *paste* what you copied, *find a thing*, or see
  *everything* at once. *Show the grid*, let things *snap to steps*, or look at it *in depth*." (or, once that is so, "*Hide the grid*, let
  things *move freely*, or look at it *flat*."); **The other scenes**,
  as links, at most 12, only if there are any; the few keys worth knowing.
* Several things: "3 things", as in the other two, with what they share. The sentences stay as they are, because their
  authors wrote them about one thing: "Jumps 2.5 m high." The headings make that true: "Where each is", "What each
  does", "How each looks".
* **Finding**: ⌘F, or "find a thing", opens a filter field on top of the index, 28 high, at most 320 wide and 8 below
  the bar's line, with the keyboard in it, and the list 8 below that without room above its first row. The scene keeps
  its size. Whoever types reads from the first match on. The
  index shows only what matches, without its parents and without indents. Enter goes to the page of the first match
  and shows the whole index. Escape or emptying it brings back the whole index. At rest there is no field, because one
  page leads to the next.
* **The index** is one stop for Tab. The arrow keys go to the entry above, below, left and right, Enter opens its page.
  Dragging an entry moves the thing, as in every list. A thing that is renamed there is a field in its place in the
  column.

## Playing and problems

* The page keeps its place and its order. On top of it, only when there is something to say, stands
  a problem as a paragraph: what, where, what to do, and the thing's name as a link that goes there. On the page of
  the thing that has it, it stands on the ground of problems. On the page of the scene it is about something else, so
  it is a sign, the sentence and its links, without a ground. The sign stands beside the first line, the problems 8
  apart, at most five of them, then "and 3 more".
* **"Next problem"** goes to the page of the thing. What is about a file has no page but the scene's, so there it is
  said in full, as on the page of a thing: on the ground of problems, with what to do and "Open fox.luau, line 12", in
  the size of the text around it. The others stay lines. If it isn't among the first five it stands in place of the
  fifth. The page scrolls to it, and to the problem at the top of a thing's page that was scrolled down, once:
  otherwise nothing seems to happen.
* While the game runs the page says so under the name: "The game is running. What you change is only tried."
* A change is said behind the sentence it belongs to, where the eye already is: "Jumps 3.4 m high. It was 2.5 m. Keep
  Discard". After Stop the sentence is true again: "Jumps 2.5 m high. You tried 3.4 m." It is added when the value is
  let go, so nothing moves under the hand. It has the same numbers as the sentence: "Stands at -6, 0. You tried -12.25,
  1.75 m", without the depth that neither of them has. How many there are in all stands in the line under the scene.
* With several things chosen a sentence never has the dash: "They were different before." while the game runs, and "You
  tried other values." after Stop, both followed by "Keep Discard".

## Motion

Choosing another thing fades the page's text over 120 ms, and it starts at its top. Sections open in 160 ms by moving
what's below. The scene only moves to
show what was chosen out of view. A link answers by its line getting stronger, nothing else.

## Theme

Ink on a warm white, or warm white on green-black. Surfaces #FDFCF9 and #EFECE4, text #1F1C18, links and focus #1B6246,
the filled button in ink. Dark: #1A1C1B and #282B29, text #ECE8DF, links and focus #8FD3AE. Text is `TEXT_L` with lines
of 1.5, further apart where values stand in it; names in weight 600. No shadows except on menus.

## Sizes

* 1280 × 720: scene 716 wide, text 483, three columns in the index.
* **The scene keeps 555**, whatever the page wants, because the line under it needs that for tried values and both ways
  out of them, once all that may leave it has. (It is 37 times the size of its text, so it grows with larger text.) At
  900 the page has 344 instead of its 396, and at 1280 it can be dragged to 700. What a person dragged is kept for a
  wider window.
* A page is 340 wide at the least. Its edges are 40 from a width of 420 on and shrink to 24 below that, evenly, so that
  nothing jumps while the line is dragged.
* **What leaves the line under the scene** when it gets narrow: while playing "Playing a copy", because "Stop" beside it
  says so too; while editing the zoom, then the step, then undo and redo, then the magnet, all of which are in "…". Then,
  in both, the word behind the number of problems, and last "values" in "2 values tried". The time of the game, the
  number of tried values and both ways out never leave.
* From 1590 the page stops growing (620 of text and 2 × 40) and the scene takes the rest. At 2560 × 1440 the index has
  eight columns and keeps its height: that is room for 56 things, and the rest belongs to the scene.
* The index is as high as its rows need, at most 240 at 1440 × 900 and above, 210 at 1280 × 720 and
  900 × 700, and 120 where the page is under the scene.
* Under 900 the page goes under the scene, with the index between them. Its first line is then 24
  below the index, and the page of the scene has no empty line where a thing would say what it lies in.

## What it pays with

* About fifteen values in view where Workbench shows forty.
* A sentence is slower to scan than a label once you know a thing by heart.
* Every pattern has to be written well, and again in each language.
