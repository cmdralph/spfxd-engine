# Lantern Hollow

A fox with a lantern, at dusk: run, jump, pick up coins, and open the gate with three of them. It is the engine's
first whole project, small enough to read in one sitting.

## Play it

From the top of the repository, with the plain C program in `examples/lantern_c`:

```
./dev build example_lantern && build/dev/bin/lantern examples/lantern
```

| | Keyboard | Controller |
|---|---|---|
| Run | arrows, or A and D | D-pad, or left stick |
| Jump (hold for higher) | Space, W or up | bottom button |
| Quit | Escape | |

Save a file under `scripts/` while it runs and the running game takes the change. The numbers that shape how it
feels are the fields at the top of `scripts/fox.luau` and `scripts/camera.luau`, each with its unit and range.

## Check and export it

```
./dev build program_spfx && build/dev/bin/spfx --project=examples/lantern check
./dev build program_player program_spfx && build/dev/bin/spfx --project=examples/lantern export build/lantern-app
```

The second makes `build/lantern-app/Lantern Hollow.app`, on a Mac.

## What is where

| | |
|---|---|
| `scenes/dusk.scene.toml` | the one scene |
| `scripts/fox.luau` | running, jumping, standing on things |
| `scripts/camera.luau`, `parallax.luau` | the view, and the hills that move more slowly than the ground |
| `scripts/lantern.luau` | the flicker |
| `sheets/coin.sheet.toml`, `gate.sheet.toml` | collecting and the gate, as event sheets |
| `art/`, `models/` | pictures and models made for this project |

The signpost has a setting spelled `sprite.colour`, on purpose: it is a small mistake to find and fix.

## The C program

`examples/lantern_c` uses only the public headers. It links the tools library (`spfx_tools`) as well as the
engine, because opening a project folder means importing its files. A finished game ships them already packed
and needs only the engine: that is what the exported app is.
