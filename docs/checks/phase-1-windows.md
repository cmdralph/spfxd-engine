# Phase 1 on a Windows PC

About 15 minutes, once. GitHub's Windows machines run every test, but they have no graphics card, no screen anybody
looks at and nobody who types. This is what only a person at a real PC can see.

Everything starts from a command prompt in the folder that holds `bin` and `examples`. Write down what differs from
the text; a photo of the screen helps.

**1. The game, on both graphics APIs (4 minutes)**

```
bin\lantern.exe examples\lantern --graphics=vulkan
bin\lantern.exe examples\lantern --graphics=opengl
```

* Both open a window and look the same: dusk, hills, a fox with a lantern, a stone well, an arch and a gate.
* Run with the arrow keys and jump with Space. The picture moves evenly, without tearing or stutter.
* Drag the window's edge, maximise it, minimise it and bring it back. The picture always fits and never stays black.
* If a controller is at hand: plug it in while the game runs. The stick runs, the bottom button jumps.

**2. A change while it runs (2 minutes)**

* Leave the game open. In `examples\lantern\scripts\fox.luau`, change the default of `jump_height` and save. The next
  jump is different, without a restart.
* Write a mistake, such as `selff`, and save. A message names the file and the line, and the game keeps running.
  Take it back.

**3. The editor (4 minutes)**

```
bin\editor.exe examples\lantern
```

* Ctrl+1, Ctrl+2 and Ctrl+3 show the three arrangements. Text is sharp in each, also with Windows set to 150 %.
* Click the fox, drag it, press Ctrl+Z. Press Ctrl+R to play, jump, change "Jump height", jump again, Ctrl+R to stop.
* Move the window to a second screen with another scale, if there is one. Text stays sharp and nothing jumps.

**4. Typing (3 minutes)**

* Open the filter of the outline (Ctrl+2 shows it). With a German or French keyboard, type an accent key and then
  `e`: one letter appears, not two.
* With the Japanese input method, if it is installed: type `nihongo`, press Space, then Enter. The underlined text
  stands in the field and the list of suggestions right below it.

**5. Files (2 minutes)**

* Save with Ctrl+S, close the editor and open it again. The change is there.
* `bin\spfx.exe --project=examples\lantern check` gives exactly one warning: `sprite.colour` in the signpost.

There is no export on Windows yet: `spfx export` makes macOS apps only, and on Windows it says why it can't.
