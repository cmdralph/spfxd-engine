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
* **Pill**, bottom middle, 40 high, 16 above the window's edge. Play and Stop are the same button in the same place,
  exactly in the middle of the window, because both halves are equally wide (256 while editing, 148 while playing).
  * Left half, from the left: the outline (icon), the scene's name (opens the scenes; at most 104, the dot of unsaved
    changes behind it), + (adds), undo, redo.
  * Right half, from the left: the problems (sign and number, only if there are any), then at the right end grid, magnet
    with its step (52, only while it snaps), zoom, "…" (the menu of the scene).
  * Playing: "Playing a copy" | Stop, Pause, Step | the play time, the problems. The time is that of the game, `0:12`,
    from an hour on `1:02:03`, in `TEXT_M` with digits of equal width. Paused it has tenths, `0:12.4`, because then it is
    stepped. It is muted and needs no label: it runs.
* **Card**, 304 wide, as high as its content, at most the window minus the pill. It never touches the outline of the
  thing it is about, with 12 points between them: where it stands above the thing it ends early and its values scroll,
  also when a tried value adds a line. "All 32 values" and "Add a component" stay in view under them. Its ground doesn't
  answer to the pointer. It opens on selection,
  beside the thing or in a corner, wherever it hides least: each thing counts by how much of it would vanish,
  the chosen one and the last jump most, backdrops not at all. The middle counts against a place, because a card there
  cuts the picture in two. **The place is chosen once.** The card stays there while
  the same thing is chosen, while values change and while the game runs, because a hand goes back to where a thing was.
  Dragging its header moves it, and it opens there from then on, until a double click on the header sends it back.
  In a smaller window it is shown as far in as it has to be, and back at its place once there is room again.
  Its ground takes the pointer: a click on it neither chooses nor lets go of anything in the scene.
  * Header, 32 high: kind icon, name (a click renames it), "Off" if it is, "…" for its menu. The rest of the header
    moves the card.
  * First the position, then the script's fields. Without a script, what was set of the thing's first component, such
    as a model's file. Every other component is one closed line, "Sprite, 4 set", with its own "…" once it is open.
    The foot of the card, always in view, has "All 32 values" at the left, which opens everything, and "Add a
    component" at the right.
* **Outline**, a card of 264 at the left, 16 from both edges, by O or the pill. On top the filter, then as many rows as
  there are, at most down to 24 above the pill. Choosing something keeps it open. Escape or O closes it. ⌘F opens it with
  the keyboard in the filter. It stands before the card in the order of Tab.
* **Add** opens above its button in the pill, the **scenes** above the scene's name, both as a pick list.
* Several things selected: one card with what they share, beside their common outline.

## Panels at the sides

For long working days, when the outline and the values should always be in the same place. A beginner meets it only in
one line of a menu and one small pin.

* The outline has a pin at the right end of its filter row, the card one before its "…". Both are muted, and their
  tooltip says "Keep at the side".
* A pinned panel touches its edge of the window from top to bottom with `LOOK_SIDE` and a hairline, no shadow and no
  corners: the outline at the left, 264 (200 to 400), the card at the right, 304 (280 to 480), each with a divider. The
  scene, and with it the pill, gets the room between them, so nothing is covered any more.
* The pinned card doesn't move, fade or change its height. With nothing chosen it says "Choose something to see its
  values." and "Start with Fox". While playing both stay as they are.
* The pin of a pinned panel is in the accent's colour, "Let it float again". A pinned outline doesn't close by Escape; O
  puts the keyboard into it.
* Dragging the card's header to within 24 points of the right edge shows a line of 2 points there in the accent's
  colour, and letting go pins it. Dragging the header of the pinned card away from the edge by more than 24 lets it
  float under the hand.
* Both choices are kept for the next time. In a window under 900 they wait: the card is a sheet, the outline floats.
* Pinning takes 200 ms for the width of the scene, whose stretch in view stays the same. With reduced motion at once.

## Playing and problems

* While the game runs the card stays where it is and shows running values.
* A changed value says so under its own field: "Tried 3.4 m, Discard, Keep". Changes the open card doesn't show gather
  in **one bar** above the pill, one line each. From three on it folds to "3 changes", Keep all, Discard all, and opens
  on click.
* A problem with a thing shows **at the thing**: a sign of 18 on a disc of 24 in the colour of problems, on the upper
  right corner of the thing's bounds, half outside them. It is there while editing and while paused, not while the game
  runs. Several problems of one thing are one sign with the number beside it. Its tooltip is the sentence. A click
  chooses the thing, whose card has the problem with its ways out on top.
* A sign keeps 4 points from the view's edges as long as its thing is in view, and lies over marks and outlines. More
  than 20 in view are only counted in the pill, or the scene would disappear behind them.
* Problems are counted in the pill. The number and F8 go to the next one: a thing is chosen and brought into view. What
  has no thing, such as a script that can't be read, is said **over the pill**, 8 above it and as wide as the bar of
  tried values: the sentence, what to do, the fix, and "Open fox.luau". It goes with Escape, with choosing something and
  when it is solved. Going to a problem never starts another program; only "Open …" does.
* A new problem opens nothing. The number in the pill turns to the colour of problems until it was looked at.

## Motion

Cards fade in over 120 ms while moving 8 points away from the thing they belong to, and leave by fading only. While you
drag the thing, its card fades out, and returns to its place when you let go. The view pans in 200 ms. The pill never
moves. A thing that waits for its place follows the pointer without easing.

## Theme

Warm dark by default. Surfaces #211F28 and #2E2B37, text #EFEAE2, accent #F5C07A, filled #E9A34A. Light: #FFFFFF and
#F0EEE9, text #221D17, accent #8A4B00, filled #F0A63C. Changed is a cool blue-green (#86D3DE, #00606C), because the
usual amber is the accent here. Comfortable density. Floating surfaces: `RADIUS_M`, one shadow, hairline edge.

## Sizes

* 1280 × 720: the same, at most one card and the outline fit beside each other.
* From 1900 wide, cards keep their size and the scene gains.
* 900 × 700: the outline (264) and the card (304) still fit beside each other with 48 to spare.
* **Under 900 wide the card is a sheet** at the bottom: as wide as the window, `LOOK_SIDE` with a hairline on top and
  corners of `RADIUS_M` above, as high as its values and at most 45 % of the window. The pill stands 8 above it. Its
  header has a chevron instead of the pin: closed, the sheet is only the header of 32, and stays closed for the next
  thing until it is opened. From 640 wide the sections stand in two columns. While a thing is dragged the sheet closes
  to its header and opens again.

## What it pays with

* At rest nothing shows what is in the scene except the scene. Tiny, hidden and unseen things need the outline.
* The card's place changes with the selection, so the hand can't learn where "Speed" is.
* Comparing two things means switching between them.
