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
  exactly in the middle of the scene, because both halves are equally wide (268 while editing; 156 while playing, where
  Pause and Step count to the right one).
  * Left half, from the left: the outline (icon), the scene's name (opens the scenes; at most 104, the dot of unsaved
    changes behind it), + (adds), undo, redo.
  * Right half, from the left: the problems (sign and number, only if there are any), then at the right end the magnet,
    grid, zoom, "…" (the menu of the scene). The magnet's step is there only while it snaps, and stands in front of it,
    so that a second click still hits the magnet. Where the bar is too narrow for it, "Size of a step" in the menu "…"
    has the usual ones.
  * Playing: "Playing a copy 0:12" | Stop, Pause, Step | the problems. The time is that of the game, from an hour on
    `1:02:03`, in `TEXT_M` with digits of equal width. Paused it has tenths, `0:12.4`, because then it is stepped. It is
    muted and needs no label: it runs.
  * Where the scene is less than 664 wide, both halves are 152 and leave out what the menu "…" has as well: the scene's
    name, magnet and zoom. What stays is outline, +, undo, redo | problems, grid, "…", and the scenes hang from "…".
* **Card**, 304 wide, as high as its content, at most the window minus the pill. It opens clear of the outline of the
  thing it is about, with 12 points between them: where it stands above the thing it ends early and its values scroll,
  also when a tried value adds a line. Only a thing that leaves no room beside it, a hand that drags the card or moves
  the view, and a thing that grows can bring the two together. Values that go on end at a hairline, in the middle of a
  row and never faded: a pale row looks like one that can't be changed. "All 32 values" and "Add a component" stay in
  view under them. Its ground doesn't answer to the pointer.
  * **Where it opens**: beside the thing, above it or in a corner, wherever it hides least. Each thing counts by how
    much of it would vanish, the chosen one and the last jump most, backdrops not at all. A small one, up to 64 each
    way, counts twice as soon as the card touches it: a coin that the card cuts into looks like a mistake. A strip of
    scene under 500 beside the card counts against a place, because a card there cuts the picture in two. So a small
    window has the card in its calm corners and a large one near the thing. Between equal places the nearest wins. At
    the lower edge it grows upwards, until it is 12 below its thing. Of several chosen things it covers none while a
    corner is free. The line that a tried value would add is room it would like to have, and hides nothing yet.
  * **The place is chosen once.** The card stays there while the same thing is chosen, while values change and
    while the game runs, because a hand goes back to where a thing was. Dragging its header moves it, and it opens there
    from then on, until a double click on the header sends it back. In a smaller window it is shown as far in as it has
    to be, and back at its place once there is room again. Where the outline opens over it, the card steps aside until
    the outline closes. When play starts the outline closes as well, but nothing moves then: the card goes back once the
    game has stopped, so it doesn't lie over the jump that was just tuned. For something chosen in a game the card looks
    once more after the stop, and moves if it lies over it in the editor's own view.
  * Its ground takes the pointer: a click on it neither chooses nor lets go of anything in the scene.
  * Header, 32 high: kind icon, name (a click renames it), "Off" if it is, "…" for its menu. The rest of the header
    moves the card.
  * First the position, then the script's fields. Without a script, what was set of the thing's first component, such
    as a model's file. Every other component is one closed line, "Sprite, 4 set", with its own "…" once it is open.
    Surroundings with nothing in them are everywhere, so their card begins with their light, whether it was set or not.
    Their place is in "All 5 values", last and with its name.
    The foot of the card, always in view, has "All 32 values" at the left, which opens everything, and "Add a
    component" at the right.
* **Outline**, a card of 264 at the left, 16 from both edges, by O or the pill. On top the filter, then as many rows as
  there are, at most down to 24 above the pill. Choosing something keeps it open. Escape or O closes it. ⌘F opens it with
  the keyboard in the filter. It stands before the card in the order of Tab. Choosing a thing in the outline brings it
  into view without zooming (`../design.md`, section 4), and the card comes once the view has arrived, or it could lie
  over the thing.
* **F** and a double click bring what is chosen close, into the part of the scene that the open outline and the card leave
  free. A card that was dragged stays, and the thing gets the larger side of it. Any other goes to a free place if it
  would lie over the thing. Where less than 280 of the scene would be left, or what is chosen doesn't get narrow enough, as
  the ground in a small window, it takes the side of the card too. With depth, pictures in layers and models lie apart on
  the screen, and F shows both. Where there is no room for both, as from behind, or only from so far away that neither
  would be 40 points large, it shows the larger kind.
* **Another arrangement** shows a thing that F brought close as its own F would, and anything else as the same stretch
  of the scene. Each keeps its view until somebody moves the view in one of them, so going back changes nothing, unless
  what is chosen was chosen or moved since and that view shows less of it. Chosen again counts too.
  * The view follows one thing: what is chosen and in view, or else the one who is played. "In view" is half of it, or
    as much of it as fills an eighth of the scene. The one who is played comes first beside something more than twice as
    large as the scene, like the ground, beside a group that lies far apart, and beside surroundings, which have no
    place. A click on the soil at the lower edge doesn't lead there either.
  * What it follows stays in view, as much of it as before, also where a narrower scene would cut it off. For two
    points and a hundredth of its size that are missing at an edge nothing moves.
  * What was in view as a whole and would be too high for the scene gets smaller, with its middle where it was. With
    depth, several chosen things that no longer fit get smaller together, from no further away than F would show them.
    Where nothing shows all of it, the view that loses least is taken, but none from closer. Of several things without
    room together at least the one chosen last is there, also beside larger ones. With depth nothing steps back more than half as far again as
    it has to only to keep its middle where it was, and not at all for a last corner of what was cut off before.
  * Where none of several chosen things was in view, all of them come as a whole, unless they are too far apart for any
    view, or the one chosen last would be a speck in it: under 40 points large, and less than half as large as without
    the others. Then the view shows at least that one. With depth they come from the old distance, or from the least
    step back that has room for all of them, and never from closer than somebody was. What has no size, as a model
    scaled to nothing, is never the one that this is about while there is something else.
    The search ends where the last one gets too small, so thousands of chosen things don't hold up the change.
  * The same stretch is that of the view that somebody last chose to see. Where one arrangement had to step back, the next
    doesn't have to.
  * What was chosen or moved since somebody last moved the view, and is out of view or only a trace at the edge, comes
    into view, also if a game was in between or a value kept from it did the moving. It comes to the nearest place that
    is free, and is not brought close. Putting a thing into a group doesn't move it.
  * Only a person's choice counts: a rectangle once it is let go or something else begins, but not one that ends with
    Escape, and not that a step back, a game or another window took away one of several things. What a game took is back
    once it stops, as if it had been there all the time.
  * What counts is the view that somebody left while editing, or had just asked for: a movement that isn't over or a
    panel that still slides makes no difference.
  * A scene that has another width by now, as in a smaller window, gets its view anew, and one of another height only if
    F brought the thing close. A screen with another scale changes nothing.
  * The size of the window makes nothing larger or smaller, also where a narrow one takes a pinned panel away. Only the
    sheet of a narrow window can move the view, and make several things smaller that have no room above it. Once the
    window is wide again the view is what it was, and what was out of view still comes into the next arrangement.
  * Canvas keeps a view of its own for each set of pinned panels, by the same rules.
  * The first frame is right already, and only the card fades in. One that wasn't dragged gets its place by the new
    view, and if no place is clear, it goes where it hides least. The same after D, if the card lies over something
    chosen then. In a narrow window what is chosen stands above the
    sheet.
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
* At least 440 of the scene stay between two pinned panels, enough for the pill. Where that leaves less than 200 for
  the outline, the card stays pinned and the outline waits, because the card is what the work is about. An outline
  that isn't pinned yet has its pin disabled there, with the reason.
* Pinning takes 200 ms for the width of the scene, whose stretch in view stays the same. With reduced motion at once.
  What is chosen and was in view stays in view, in one even movement with the panel. When the panel goes again, the view
  is exactly what it was, unless that would lose what was chosen since.
* A bar that comes with what was just chosen, such as that of the tried values, lifts the thing above itself.

## Playing and problems

* While the game runs the card stays where it is and shows running values.
* A changed value says so under its own field: "Was 2.5 m, Keep, Discard", and after Stop "Tried 3.4 m, Keep, Discard".
  With several things chosen that don't agree it is "Was —" and "Tried —". Changes the open card doesn't show gather
  in **one bar** of 440 above the pill, `SPACE_S` apart, "Reach of High coin 0.9 > 2". Only what belongs to the one
  thing that is chosen goes without its name. Where the numbers don't fit beside the name, as those of a place seldom do,
  they stand right below it, so that a name is cut only if a whole line is too short for it. Numbers that are too long
  even for a line of their own have all of them in the tooltip. From three on it folds to "3 values tried", Discard all,
  Keep all, and opens on click. Then it has every one of them, also those the card shows, so that "Keep all" means the
  number beside it.
* A problem with a thing shows **at the thing**: a sign of 18 on a disc of 24 in the colour of problems, at the
  upper right of the thing: its middle on the oval that fills the thing's bounds, halfway between top and right. Pictures
  are most often empty at their corners (a glow, a tree, a fox), and a sign there hangs in the air and seems to belong to
  what is behind it. A thing under 48 or so has it at the corner of its bounds, or the sign would cover it: across and
  down it keeps 24 from the middle, if the thing is that large. It is there while editing and while paused, not while the
  game runs or something waits for its place. Several problems of one thing are one sign with the number beside it.
  Its tooltip is the sentence, "And 2 more." behind it. A click chooses the thing, whose card has the problem with its
  ways out on top. Tab passes by the signs, because nobody can foresee where it would stop: F8 is the way there by
  keyboard.
* **Two signs in one place**: a thing that shows nothing itself has the place of what is in it, as Lantern has Flame's.
  Where a sign would lie on another with more than half of itself (both corners less than 12 apart, across and down),
  it goes 4 below it, and further down until it is free. Where the view ends below, it goes up from its corner instead.
  Below, because it stays at the edge of its thing and a number beside a sign needs no room there. The order is that of
  the outline, so the parent is on top and no sign changes its place when another problem comes. Signs that overlap by
  less stay where they are: each can still be seen and clicked, and they don't jump while the view zooms.
* A sign keeps 4 points from the view's edges as long as its thing is in view, and lies over marks and outlines, under
  every panel. More than 20 in view are only counted in the pill, or the scene would disappear behind them.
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
* **Under 900 wide the card is a sheet** at the bottom: as wide as the window, with a straight edge and a hairline on
  top, as high as its values and at most 45 % of the window. The pill stands 8 above it. Its header has a chevron
  instead of the pin: closed, the sheet is only its header, and stays closed for the next thing until it is opened.
  From 640 wide the sections stand in two columns. While a thing is dragged the sheet closes to its header and opens
  again.
  * What was just chosen may lie where the sheet opens. Then the view moves once, so that all of it stands above the
    sheet and the pill. Of what is too large for that room, as the soil, no more comes up than counts as in view, so that
    what stands on it is still there. The same goes for what was carried there, and for what was chosen while the sheet was
    closed or a game was there: it comes out when the sheet opens or the game has stopped. Whoever moves the view has the
    last word: it stays where the hand left it.
  * While playing only the header is there until the sheet is asked for, because a game is played in the whole window.

## What it pays with

* At rest nothing shows what is in the scene except the scene. Tiny, hidden and unseen things need the outline.
* The card's place changes with the selection, so the hand can't learn where "Speed" is.
* Comparing two things means switching between them.
