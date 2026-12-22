# Lantern Hollow

A fox carries the only warm light through a cold dusk.

Whatever weakens that sentence goes: no moon, no torches, no warm sky. Orange and yellow belong to the fox, the
lantern and the coins, and to nothing else. Everything is smooth, flat shapes with two tones and no outlines.
Depth comes from haze: the further away, the closer to the colour of the sky.

## Pictures

128 pixels are one metre, `sky` and `hills` have 64. Smooth filtering, not sharp pixels.

| File | Pixels | In the world | Notes |
|---|---|---|---|
| `art/fox.png` | 8 cells of 192 x 192 | 1.5 x 1.5 m | 0, 1 stand (2 a second); 2 to 5 run (12 a second); 6 up; 7 falling. Paws on the lower edge |
| `art/coin.png` | 4 cells of 64 x 64 | 0.5 x 0.5 m | A turn, 8 a second. Ignores lights, because it matters to the player |
| `art/glow.png` | 256 x 256 | 2 x 2 m | Behind the fox, around the lantern. Ignores lights |
| `art/ground.png` | 512 x 512 | 4 x 4 m | Repeats sideways. In front of the fox and the models |
| `art/ledge.png` | 384 x 120 | 3 x 0.94 m | |
| `art/tree.png` | 256 x 512 | 2 x 4 m | Behind everything one can touch |
| `art/sign.png` | 128 x 128 | 1 x 1 m | Points right |
| `art/stone.png` | 256 x 256 | 2 x 2 m | Repeats both ways. The models carry their own copy |
| `art/sky.png` | 1792 x 896 | 28 x 14 m | Stays with the camera, its middle 0.4 m above the middle of the view. Ignores lights |
| `art/hills.png` | 2048 x 384 | 32 x 6 m | Repeats sideways, foot 1.3 m below the ground line, moves at a fifth of the camera. Ignores lights |

On `ground` and `ledge` the fox walks 24 pixels (0.19 m) below the upper edge, so the blades stand in front of its paws.

## Models

Metres, front towards +z, the middle of the foot at the origin.

| File | Size | Notes |
|---|---|---|
| `models/arch.glb` | 3.8 x 4.1 x 1 m | Opening 2 x 3 m. Turned by about 20 degrees, so that a second side shows |
| `models/gate.glb` | 1.9 x 2.9 x 0.2 m | Stands in the arch and turns with it. Opens by sinking 3 m into the ground, behind the ground picture |
| `models/well.glb` | 2 x 2.5 x 2 m | Turned by about 30 degrees |

Every block has cut edges. They light up one after the other as the lantern walks past, and that is the moment the
whole scene is made for.

## Light and camera

* Ambient light in 2D `#74769E`, on models `#595E82`. Both are cold, and dark enough for the lantern to matter.
* The lantern is two point lights in the same place, both `#FFCE8F`: a near one with energy 1.9 that reaches 3 m, and a
  far one with 0.9 that reaches 8 m. The engine's lights hardly fade near their middle, so a single one looks like a
  disc. Only the near one flickers; otherwise the whole meadow pulses.
* They sit on the flame, 0.44 m in front of the fox's middle and 0.4 m above its paws, and **1.1 m towards the camera**.
  Without that they light no front of anything.
* What to look for: the fox keeps its orange and doesn't turn yellow, the grass under it is the brightest green in the
  picture (about `#9CBF80`, and `#4E6756` 4 m away), and the arch is dark at 8 m and warm at 2.
* The scene looks the same standing still and running: the energy saved in the light equals the script's brightness.
* The view is 9 m high. The ground line lies 2.6 m below its middle.

`make.py` draws all of it again. The two lights are calculated from the engine's own formula to match a picture from a
stand-in, and haven't been seen in the engine yet.
