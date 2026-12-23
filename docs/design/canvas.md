# Canvas

**The game is the window.** Every control appears beside the thing it changes and leaves when you're done.
Common rules are in `../design.md`. This file says only what is different here.

## What changed since the mockup

* The full-width top bar is gone. Project, scene and "unsaved" are in the window's own title bar, which takes this
  theme's colour. The rest is one pill at the bottom, near the hand and off the sky.
* The inspector at the right edge became a **card beside the thing**. It opens with what matters and grows when asked.
* The light theme is paper white. The beige one looked aged beside purple art.
* Name tag, tool strip, script excerpt, notches and leader lines are gone. They said again what the card says.

## The screen

* The scene fills the window, always. While editing, dragging empty scene pans.
* **Pill**, bottom middle, 40 high: Outline with the name of the scene, Add | Play | problems, grid, zoom.
  Playing: "Playing a copy" | Stop, Pause, Step | problems. Play and Stop are the same button in the same place, exactly in the middle of the window.
* **Card**, 304 wide, as high as its content, at most the window minus the pill. It never touches the outline of the
  thing it is about, with 12 points between them: where it stands above the thing it ends early and its values scroll,
  also when a tried value adds a line. "All 32 values" stays in view under them. Its ground doesn't answer to the pointer. It opens on selection,
  beside the thing or in a corner, wherever it hides least: each thing counts by how much of it would vanish,
  the chosen one and the last jump most, backdrops not at all. The middle counts against a place, because a card there
  cuts the picture in two. **The place is chosen once.** The card stays there while
  the same thing is chosen, while values change and while the game runs, because a hand goes back to where a thing was.
  Dragging its header moves it, and it opens there from then on, until a double click on the header sends it back.
  Its ground takes the pointer: a click on it neither chooses nor lets go of anything in the scene.
  * Header: kind icon, name (click to rename), "..." for the rest.
  * First the position, then the script's fields. Without a script, what was set of the thing's first component, such
    as a model's file. Every other component is one closed line, "Sprite, 4 set". "All 32 values" opens everything.
* **Outline**, a card of 264 at the left, by O or the pill. Choosing something keeps it open. Escape or O closes it.
* **Add**, a card above the pill with pictures of what can be added. Choose, then click the scene. Escape stops.
* Several things selected: one card with what they share, beside their common outline.

## Playing and problems

* While the game runs the card stays where it is and shows running values.
* A changed value says so under its own field: "Tried 3.4 m, Discard, Keep". Changes the open card doesn't show gather
  in **one bar** above the pill, one line each. From three on it folds to "3 changes", Keep all, Discard all, and opens
  on click.
* A problem with a thing shows **at the thing**: a small sign on its outline, with the sentence in a card beside it when
  it is new or clicked. Problems with no place, or off the screen, are counted in the pill. F8 brings each into view.

## Motion

Cards fade in over 120 ms while moving 8 points away from the thing they belong to, and leave by fading only. While you
drag the thing, its card fades out, and returns to its place when you let go. The view pans in 200 ms.

## Theme

Warm dark by default. Surfaces #211F28 and #2E2B37, text #EFEAE2, accent #F5C07A, filled #E9A34A. Light: #FFFFFF and
#F0EEE9, text #221D17, accent #8A4B00, filled #F0A63C. Changed is a cool blue-green (#86D3DE, #00606C), because the
usual amber is the accent here. Comfortable density. Floating surfaces: `RADIUS_M`, one shadow, hairline edge.

## Sizes

1280 × 720: the same, at most one card and the outline fit beside each other. From 1900 wide, cards keep their size and
the scene gains. Under 900 wide the card docks to the bottom as a sheet.

## What it pays with

* At rest nothing shows what is in the scene except the scene. Tiny, hidden and unseen things need the outline.
* The card's place changes with the selection, so the hand can't learn where "Speed" is.
* Comparing two things means switching between them.
