# The first scene

What `spfx new` makes, and so the first thing anybody sees of the engine. It should look chosen, not left over, and
invite one move: take the square and drag it. A white square in the middle of black looks like a missing picture.

| Name | What | Values |
|---|---|---|
| Camera | orthographic, 10 m high, at 0, 0, 10 | background `#3E4A61` |
| Ground | a sprite without a picture, 100 x 4 m, at 0, -4, 0 | `#5F7186` |
| Square | a sprite without a picture, 2 x 2 m, at 0, -1, 0 | `#F2A65A` |

* The square stands on the ground, so there is an up and a down and moving it means something. It is the only warm
  colour. The ground is wider than any window.
* No sun. Suns don't light 2D layers, so it would be a thing that does nothing. A light comes with the first model.
* The background is neither white nor black, so it suits a light and a dark editor around it.

A scene added later has only the camera, with the same values. Nobody wants to delete a square from every level. The
editor says in one line that the scene is empty and offers to add something.
