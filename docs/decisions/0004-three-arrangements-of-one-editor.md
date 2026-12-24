# The editor keeps three arrangements

**Decision.** Canvas, Workbench and Pages all stay, and a person can switch between them at any moment. A new
installation opens in Canvas. They are three ways to lay out one editor, not three editors.

**Why.** Each is best at something the others give up: seeing and trying the game, speed in large scenes, and
understanding what a value does. They already share the session, the shortcuts and the components, so a switch shows the
same moment.

**How it stays affordable.**
* What a person can do lives in `programs/editor/session/` and in shared components of `programs/editor/look/`. An
  arrangement decides only where things are and how much of them is in view.
* Everything that can be done in one can be done in all three, with the same shortcut and the same words. A test goes
  through the list of actions in each.
* A later panel (a sheet, a script, the files) is built once and gets a place in each arrangement.
* The order is always Canvas, Workbench, Pages. If time runs short, the last one waits; none gets a half-finished panel.

**Cost.** Each panel needs three places, three rounds of looking and pictures of all three in light and dark. Pages
needs a written sentence for every value.
