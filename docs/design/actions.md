# What a person can do on the scene screen

One list for Canvas, Workbench and Pages. The code has the same list once, in `look/actions.c`. It feeds the menus, the
keys, the tooltips and the test that goes through it in all three arrangements, and another test compares it with the
tables below. Common rules are in `../design.md`, and where each arrangement puts things is in `canvas.md`, `bench.md`
and `pages.md`.

## 1. The list

"Not now" is what a person reads when it isn't possible: as the tooltip of a disabled control or menu item, and in the
notice line (section 3) when a key asked for it. Where nothing stands there, it is always possible. **"Stop the game
first."** goes before every other reason, and the actions marked ▶ also work while the game runs.

### Playing and the project

| Id | Words | macOS | Elsewhere | Not now |
|---|---|---|---|---|
| `play` ▶ | Play, Stop | ⌘R | Ctrl+R | |
| `pause` ▶ | Pause, Go on | F6 | F6 | Nothing is playing. |
| `step` ▶ | One step | F7 | F7 | Nothing is playing. |
| `undo` | Undo: Move Fox | ⌘Z | Ctrl+Z | There is nothing to take back. |
| `redo` | Redo: Move Fox | ⇧⌘Z | Ctrl+Y, Ctrl+Shift+Z | There is nothing to do again. |
| `save` ▶ | Save | ⌘S | Ctrl+S | Everything is saved. |
| `revert` | Go back to the saved version | | | This scene is as it was saved. / It was never saved, so there is nothing to go back to. |
| `scenes` | Another scene… | ⌘O | Ctrl+O | |
| `open-scene` | its name | | | |

### What is chosen

| Id | Words | macOS | Elsewhere | Not now |
|---|---|---|---|---|
| `rename` | Rename | F2 | F2 | Choose something first. / Rename them one by one. |
| `cut` | Cut | ⌘X | Ctrl+X | Choose something first. |
| `copy` | Copy | ⌘C | Ctrl+C | Choose something first. |
| `paste` | Paste | ⌘V | Ctrl+V | Nothing was copied yet. |
| `duplicate` | Duplicate | ⌘D | Ctrl+D | Choose something first. |
| `delete` | Delete | ⌫, ⌦ | Backspace, Delete | Choose something first. |
| `switch` | Switch off, Switch on | H | H | Choose something first. |
| `up` | Move up | ⌥↑ | Alt+Up | It is the first one. |
| `down` | Move down | ⌥↓ | Alt+Down | It is the last one. |
| `into` | Put into Coins | ⌥→ | Alt+Right | Nothing stands above it to put it into. |
| `out` | Take out of Coins | ⌥← | Alt+Left | It lies in nothing. |
| `nudge` | Move it a little | arrows, ⇧ ten times | the same | Choose something first. / The surroundings are everywhere. |
| `all` | Choose everything | ⌘A | Ctrl+A | The scene is empty. |
| `none` | Choose nothing | Esc | Esc | Nothing is chosen. |
| `choose` ▶ | its name | click | click | |

### Adding, and what a thing is made of

| Id | Words | macOS | Elsewhere | Not now |
|---|---|---|---|---|
| `add` | Add something… | A | A | |
| `add-inside` | Add inside Fox… | ⇧A | Shift+A | Choose something first. / Choose only one thing to add to. |
| `add-part` | Add a component… | C | C | Choose something first. / It has every component there is. |
| `remove-part` | Remove Sprite | | | Everything has a place, so this stays. |
| `open-file` ▶ | Open player.luau | E | E | Choose something first. / It has no script. |
| `reset` ▶ | Reset Jump height | ⌘U | Ctrl+U | It has its default already. |

### Looking

| Id | Words | macOS | Elsewhere | Not now |
|---|---|---|---|---|
| `frame` | Bring Fox into view, Show everything | F | F | The scene is empty. / The surroundings are everywhere. |
| `home` | Show what the game sees | ⇧F | Shift+F | |
| `grid` | Grid | G | G | |
| `snap` | Snap to steps | ⇧G | Shift+G | |
| `snap-size` | Size of a step | | | |
| `mode` | 3D view | D | D | |
| `closer` | Closer | ⌘+ | Ctrl++ | |
| `further` | Further away | ⌘- | Ctrl+- | |
| `full-size` | Full size | ⌘0 | Ctrl+0 | |
| `outline` | The list of things | O | O | |
| `find` | Find a thing | ⌘F | Ctrl+F | |
| `menu` | Everything you can do | ⌃↩, ⇧F10, Menu | Menu, Shift+F10 | |
| `way` ▶ | Arrangement: Canvas, Workbench, Pages | ⌘1, ⌘2, ⌘3 | Ctrl+1, Ctrl+2, Ctrl+3 | |
| `pin-outline` ▶ | Keep the outline at the side | | | There is no room for it in a window this narrow. / There is no room for it beside the card. Make the window wider. / Nothing floats here. The panels are at the side already. |
| `pin-card` ▶ | Keep the card at the side | | | There is no room for it in a window this narrow. / Nothing floats here. The panels are at the side already. |

### Problems and tried values

| Id | Words | macOS | Elsewhere | Not now |
|---|---|---|---|---|
| `problem` ▶ | Next problem | F8 | F8 | There are no problems. |
| `go` ▶ | Show Signpost, Open player.luau | | | |
| `fix` | what the fix does | | | |
| `keep` ▶ | Keep | | | the reason the session gives |
| `discard` ▶ | Discard | | | |
| `restore` ▶ | Go back to the saved value | | | |
| `keep-all` ▶ | Keep all | | | Nothing was tried. |
| `discard-all` ▶ | Discard all | | | Nothing was tried. |

Two ways back from a tried value, with the same meaning in all three arrangements:

* **Discard** goes back to what the value was right before the change, which is what "Was 3.4 m" beside it says. "Discard
  all" does that for each of them. After Stop it forgets the tried value. Where a button doesn't say so already, its
  tooltip is "Back to 3.4 m".
* **Go back to the saved value** goes to what the scene has. It is offered only where that is something else, which is
  when the game itself had changed the value before the person did: the Fox ran from -6 to 3.4 and was then moved. It
  stands in the menu of the value, and in the Workbench the click on the Saved column does it too. It has no key, since
  Keep and Discard have none, and no button in Canvas and Pages, where it would say almost the same as Discard and be
  needed rarely.
* With several things chosen, one value is said only if it is true for every one of them, and "—" otherwise. Each number
  of a place, a size or a turn counts for itself. A thing whose value wasn't changed counts with the one it has. The words are then "Keep the tried values", "Back to what each
  of them had" and "Go back to the saved values", and each thing gets its own.

Rules for keys:

* A plain letter belongs to a field and to the running game before it is a shortcut. A list of things that has the
  keyboard leaves letters alone: ⌘F finds a name, and a letter that sometimes chose a thing and sometimes did something
  would be learned by nobody.
* While the game runs only the keys marked ▶ are the editor's. Every other key, also with Ctrl, goes to the game.
* An open menu or list has every key without ⌘ or Ctrl to itself. Nothing behind it moves or goes.
* With nothing chosen, the arrow keys move the keyboard's focus and say nothing.
* **⌘U** takes the value that has the keyboard back to its default, so there is no further stop for Tab beside every
  value. Anywhere else it means nothing, neither in a name that is being typed nor in the game. What was being typed into
  the value counts first, so that undo brings it back. It is about everything that is chosen, and while the game runs it
  is a tried value like any other. Not ⇧⌘R: whoever misses ⇧ while tuning would stop the game.
* Drop-downs, fields and dividers have their usual keys, which no shortcut takes away.
* A shortcut is written as the system writes it, in the menu beside the words and at the end of a tooltip.

**Turned down:** a command palette (a second list of the same things, and nothing here is more than one menu away),
single letters for each kind of thing to add (nobody remembers them), a question at the start or before going back to
the saved version (nothing is lost, so there is nothing to decide), Enter for renaming as in Finder (it brings into
view what is chosen in a list), and a question before deleting (it undoes in one step).

## 2. Menus

Three menus, the same in every arrangement. A menu is never the only way to something that is done often.

**The menu of a thing**, or of several. It opens on a secondary click on the thing in the scene or in a list, with the
Menu key, and from "…" beside the thing's name. The thing under the click is chosen first, unless it is chosen already:
then the menu is about everything chosen.

```
Open player.luau          E      only if it has a script or a sheet, one line for each, at most four
Add a component…          C
Add inside Fox…           ⇧A
────
Cut                       ⌘X
Copy                      ⌘C
Paste                     ⌘V
Duplicate                 ⌘D
────
Rename                    F2
Switch off                H
Order                     ▸      Move up, Move down, Put into Coins, Take out of Coins
Bring Fox into view       F
────
Delete                    ⌫
```

**The menu of the scene.** It opens on a secondary click where nothing lights up under the pointer, with the Menu key
when nothing is chosen, and from "…" in the bar of each arrangement. What is chosen stays chosen.

```
Add something…            A
Paste                     ⌘V     to where the click was
Choose everything         ⌘A
Find a thing              ⌘F
────
Undo: Move Fox            ⌘Z
Redo                      ⇧⌘Z
────
Show everything           F      "Bring Fox into view" if something is chosen
Show what the game sees   ⇧F
Grid                      G      with a check mark, like the next two
Snap to steps             ⇧G
Size of a step            ▸      0.1 m, 0.25 m, 0.5 m, 1 m, 2 m, 5 m, a check mark at the one it is; switches steps on
3D view                   D
Zoom                      ▸      Closer, Further away, Full size
────
Another scene…            ⌘O
Save                      ⌘S
Go back to the saved version
────
Arrangement               ▸      Canvas, Workbench, Pages, a check mark at the one that shows
Keep the outline at the side     Only in Canvas: nothing else has panels that float.
Keep the card at the side        A check mark while they are to stay there, also while there is no room.
```

**The menu of a value**, on a secondary click anywhere in its line, and with the Menu key while the keyboard is in it. It
is the same in all three arrangements:

```
Reset Jump height            ⌘U  Dimmed while the value has its default.
────                             The rest only while the value is a tried one.
Keep                             Dimmed with the reason where it can't be kept.
Discard
Go back to the saved value       Only where Discard leads somewhere else.
```

Almost always nothing is tried, and three dimmed lines would then hide the one that can be used. So these come and go,
below the line that is always there.

**The menu of a component**, from "…" at the end of its name's row: "Open player.luau" for a script or a sheet, and
"Remove Sprite". The place of a thing has no such menu.

Details:

* Every line stays where it is. What can't be done now is dimmed, can still be reached with the arrow keys, and says why
  in its tooltip. Only "Open …" is left out, because a thing without a script has nothing to open, and what
  is about a tried value while there is none.
* A right button that is pressed and moved pans or turns the view. The menu opens when it is let go within 4 points of
  where it was pressed. In lists it opens on the press.
* On macOS, Ctrl and a click is a secondary click, from the press to the release. A running game gets it as it is.
* It opens at the pointer after a secondary click, below the button for "…", and below the thing for a key.
* "…" at the end of a line says that a list or a click in the scene comes next.
* Names in a menu line are cut after 24 characters. Where the line would end with "…" as well, one of them is enough.

## 3. The notice line

One quiet sentence at the lower middle of the scene, for what a person couldn't know otherwise: why a key or a drop did
nothing, what a switched-on thing still waits for, and how to take back something large that may lie out of sight. It
never asks anything and never reports a success that can be seen.

* Floating surface, `TEXT_M`, one line, 32 high, `SPACE_M` at both sides, at most as wide as the scene minus 2 × 16.
  Where a sentence is longer than that, it goes on in a second line and is never cut: what to do comes last in it.
  16 above the lower edge of the scene; in Canvas 8 above the pill, or above the bar of tried values if that is open.
* Fades in over 120 ms, stays 4 s, fades out over 120 ms. A new one takes its place at once. The next successful action,
  Escape, or playing takes it away. The pointer goes through it.
* Its box has the sentence as its name, so a screen reader finds it.
* **At the start**, if something isn't saved from last time: "Your changes from last time are here. They aren't saved
  yet." It stays 8 s and also while a person already works, because whoever forgot them should read it once. Playing
  takes it away. After that the dot beside the scene's name says it, as always.
* **Changes that come in by themselves** look as if nobody had made them, so they are said the same way: "The other
  window's unsaved changes are here. Look them over, then save." and "A file is back, and with it your unsaved
  changes to it. Look them over, then save."

## 4. Renaming in place

* F2, "Rename" in the menu, or a click on the name where it leads the card, the table or the page. In a list, F2 and the
  menu rename in the row itself, and a click still only chooses.
* The name turns into a field in the same place, with the same left edge, text size and row height, and everything in it
  is selected. Its width is that of the row, at most 320.
* Enter or a click elsewhere takes the new name. Escape goes back to the old one. If the keyboard was in the list, it
  is there again afterwards.
* An empty name changes nothing. A name with a slash is refused: "A name can't have a slash in it, so it is still Fox."
  Two things may have the same name.
* The name at the head shows that it can be changed: the pointer turns into the text shape and the name gets the edge
  of a field.
* A thing without a name shows its kind, muted. The field then starts empty.
* Undo says "Undo: Rename Fox".

## 5. Adding a thing

1. **The list.** It opens above or below the + of the arrangement, 260 wide, at most 14 rows. First the kinds (Empty,
   Sprite, Light, Sun, Camera), then the project's pictures and models, each with its picture (16 high, kept in shape)
   or the icon of its kind. From 13 entries on there is a filter field on top, which has the keyboard at once. Arrow
   keys move through the list, and Enter takes the first match, or the row the keyboard is on.
2. **The place.** The list closes and the thing follows the pointer over the scene: its picture at 60 % with the
   dashed outline, or the mark of its kind if it has no size. It snaps as it will land. The pointer is a cross. The
   notice line says "Click where stone.png goes. Enter puts it in the middle. Esc stops.", or with a parent "Click
   where stone.png goes. It will lie in Coins." and stays until it is over.
3. **A click** adds it there and chooses it. With ⇧ held, the next one is ready at once, for whoever builds a wall.
   Enter adds it in the middle of the view, so that it also works without a pointer. Escape, a secondary click, choosing
   something in a list, and playing end it without adding anything.

* **Dragging** a row out of the list into the scene does both at once: the list disappears as soon as the pointer leaves
  it, letting go in the scene adds the thing there, and letting go anywhere else or Escape adds nothing.
* Panning and zooming work while a place is looked for.
* "Add inside Fox…" is the same list with "Goes into Fox" as a muted line on top.
* After adding, the name isn't opened for renaming: most things keep the name of their picture.
* No images or models in the project: the list ends after the kinds with "Put pictures and models into the project's
  folder, and they are listed here." as a muted line.

## 6. Components

* Every component has its name's row: the name, for a script also the script icon and the word "script", and at the
  right end "…" (24 square, muted, the text's colour when pointed at). A script or a sheet has "open" (the icon of
  opening elsewhere) before that, because opening it is what people do most.
* Under the last component stands "Add a component", a quiet button with a plus (in Pages the link "another component" in
  its last paragraph, and no button). Its list looks like that for adding
  things: the kinds with their icon, then the project's scripts and sheets. The tooltip of a row is what the component
  does. Choosing one adds it to everything chosen, opens its section and scrolls it into view.
* Removing happens at once and undoes in one step.
* "Open" starts the person's own editor. If that fails, the problem says so with the way out, as every problem does.

## 7. On and off

"Switch off" takes a thing and everything in it out of the game without deleting it.

* **In lists**: a crossed eye at the right end of the row and a muted name. What is off only because it lies in something
  that is off has the muted name and no eye. The eye is a button: a click switches the thing on again, "Switch on Fox".
  A thing that is on shows nothing there, so a column of eyes doesn't stand beside every name. The click is about that
  one thing and leaves what is chosen as it is.
* **At the thing's name** (card, table, page): the word "Off" after the name, as a quiet button with the crossed eye.
  Off through a parent it is only text: "Off, because Coins is off".
* **In the scene** it isn't drawn. A small crossed eye, half as strong as the marks of lights and cameras, stands where
  its middle would be; one for a whole group. A click on it chooses the thing. While it is chosen, or pointed at in a
  list, a dashed outline shows how large it would be. It can be moved like any other.
* Switching something on below something that is off works, and the notice line says "Fox is on, but Coins, which it lies
  in, is still off."
* Several chosen, some on and some off: the action is "Switch off", and it brings all to the same state.
* Things that the running game switched off look the same.

## 8. Order

* **Dragging in a list** moves everything chosen. A line in the accent's colour shows between which rows it will land, a
  filled row that it goes into that one. A closed row opens after 600 ms, and the list scrolls at its edges. Escape
  gives up. Where it can't go, there is no line and the pointer says no. If it isn't obvious why, the notice line says
  it while the hand is still over that place, not only when it lets go.
* **By keys**: ⌥↑ and ⌥↓ among its neighbours, ⌥→ into the one above it, ⌥← out, right behind what it lay in. The row
  stays chosen and in view, and what it went into opens. Several with others between them stand together afterwards.
* A thing keeps its place in the world. It is one step to undo, also for several things.
* Several things that lie in different places can be dragged, not moved by key: "They lie in different places. Drag them
  instead."
* While a list is filtered nothing can be moved: "Clear the filter first, to see where it goes."
* **Copy and paste** keep a thing with everything in it. Pasting by key puts the copy a little beside the original,
  pasting from the scene's menu puts it where the click was. The copy is chosen. Pasting works in another scene of the
  project too.

## 9. Scenes and saving

* The name of the scene is a quiet button. Its list shows every scene of the project by file name, with the folder after
  it, muted, where two have the same name. The open one has a check mark, and one with changes that aren't saved has
  "not saved" at its end. Below a line stands "Save" with its shortcut.
* Another scene opens at once, without a question: nothing is lost, and unsaved changes stay in the project until they
  are saved. It opens as it was left: chosen things aren't chosen any more, the view shows what the game's camera sees.
* "Save" saves the whole project, because a change can touch several files.
* **"Go back to the saved version"** stands right under "Save", in the list of scenes and in the menu of the scene. It
  is about the open scene only. It has no key, because it is rare, and asks nothing, because it is one step that can be
  undone. The notice line says so: "dusk is as it was saved. Undo brings your changes back."
* Closing the editor asks nothing either. What isn't saved is there again at the next start, still unsaved.
* Unsaved shows as a small dot after the scene's name, with "Changed and not saved yet" as its tooltip, and as
  "(unsaved)" in the window's title. The Workbench has room for the word instead of the dot.
* A single scene: the list still opens and shows it, so that "Save" is always in the same place.

## 10. Snapping and the grid

* The magnet switches snapping on and off. While it is on, the size of a step stands beside it as a number: drag or type,
  0.01 to 100 m, 1 m at first. The arrangement keeps the room for it, so nothing moves when it appears.
* ⌘ (Ctrl elsewhere) held during a drag turns it round for as long as it is held.
* While something is dragged or placed and snaps, the lines of its steps show in the scene, as the grid does, also if
  the grid is off. They go when the hand lets go. Steps that are closer than 8 points on the screen aren't drawn.
* The arrow keys move by one step while snapping is on, and by one pixel of the scene otherwise.

## 11. The axes of a 3D view

At the lower left of the scene, 16 from both edges, 48 square: three lines of 18 points from one middle, in the colours
of the axes with the dark edge of everything drawn over the scene, and X, Y and Z at their ends in `TEXT_S`. What points
away from the eye is drawn first and at 45 %. It only shows: turning the view is the right button's job. In a flat view
there is none, because X is always right and Y always up.

## 12. An empty scene, a full one, long names, small and large windows

* **Nothing in the scene**: in the middle of it, on a floating surface, "Nothing is in this scene yet." and the main
  button "Add something". The lists say "Nothing here yet." where the first name would stand. The first added thing takes both
  away.
* **5,000 things**: the lists build only the rows in view, and go through all things only when the scene changed.
  Scrolling, choosing and tuning cost the same as in a small scene.
* **80 characters**: a name is cut at its end with "…" and has all of it in its tooltip. The page's title wraps, at most
  three lines, and its tooltip has the name only if that cut it. Buttons at the right end of a row never move or shrink.
* **900 × 700** and **2560 × 1440**: each arrangement says what gives way, and what gets the room.
* **High contrast**: chosen rows, the place of a drop and values in sentences have an edge, not only a fill. The dashed
  outline is 2 points wide.
* **Reduced motion**: nothing moves to its place, short fades stay.
* **The keyboard alone** reaches everything: Tab goes through the scene's panels in the order they are listed in each
  file, a list is one stop with arrow keys inside, the Menu key opens the menu of what is chosen, and Escape goes one
  step back: field, menu, placing, open panel, choice.
