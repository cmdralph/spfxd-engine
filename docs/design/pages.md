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
* **Left**: the scene, 16:10 or taller. Under it a line with Play, Pause, Step and the zoom. Under that the **index**:
  everything in the scene in rows of 30, in as many columns as fit, children after their parent. It scrolls alone.
* **Right**, one page about one thing, read from top to bottom:
  1. Its name in `TEXT_XL`, and what it is in a line: "A sprite with the script player."
  2. **Where it is**: "Stands at [2.8], [1.0]."
  3. **What it does**: the script's fields as sentences. "Runs at [6 m/s]." "Jumps [2.5 m] high."
  4. **How it looks**, the same way, only what was set by hand.
  5. "Everything else" opens the remaining values as aligned label and value.
* A sentence comes from the field's `says` pattern, which has neither unit nor full stop: the value brings its unit.
  Without a pattern the line is "Label [value]", with values on one edge. A page may mix both and must still look
  deliberate.
* Nothing selected: the page is about the scene. Several things: "3 coins", with what they share.

## Playing and problems

* The page keeps its place and its order. On top of it, only when there is something to say:
  * a problem as a paragraph: what, where, what to do, and the thing's name as a link that goes there;
  * a change as a sentence: "Jumps 3.4 m high. It was 2.5." with Keep and Discard behind it.
* These paragraphs push the page down once and are then part of it. While a value is held, nothing above it changes, so
  the line under the hand stays still. The sentence is added when the value is let go.

## Motion

Choosing another thing fades the page's text over 120 ms, and it starts at its top. Sections open in 160 ms by moving
what's below. The scene never moves.

## Theme

Ink on a warm white, or warm white on green-black. Surfaces #FDFCF9 and #EFECE4, text #1F1C18, links and focus #1B6246,
the filled button in ink. Dark: #1A1C1B and #282B29, text #ECE8DF, links and focus #8FD3AE. Text is `TEXT_L` with lines
of 1.5; names in weight 600. No shadows except on menus.

## Sizes

1280 × 720: scene 700 wide, text 480, one column in the index. From 1900 the page stops growing and the scene takes the
rest. Under 1000 the page goes under the scene.

## What it pays with

* About fifteen values in view where Workbench shows forty.
* A sentence is slower to scan than a label once you know a thing by heart.
* Every pattern has to be written well, and again in each language.
