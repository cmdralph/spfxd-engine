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
| `art/ground.png` | 512 x 1792 | 4 x 14 m | Repeats sideways, 15 of them from 22 m left of the origin to 38 m right of it. In front of the fox and the models |
| `art/ledge.png` | 384 x 120 | 3 x 0.94 m | |
| `art/tree.png` | 256 x 512 | 2 x 4 m | Behind everything one can touch |
| `art/sign.png` | 128 x 128 | 1 x 1 m | Points right |
| `art/stone.png` | 256 x 256 | 2 x 2 m | Repeats both ways. The models carry their own copy |
| `art/sky.png` | 3472 x 1344 | 62 x 24 m | Stays with the camera, its middle 3.1 m above the middle of the view and 9 m to the right of it. Ignores lights |
| `art/hills.png` | 3968 x 384 | 62 x 6 m | Repeats after 32 m, foot 1.3 m below the ground line, moves at a fifth of the camera. Ignores lights |

On `ground` and `ledge` the fox walks 24 pixels (0.19 m) below the upper edge, so the blades stand in front of its paws.

## Models

Metres, front towards +z, the middle of the foot at the origin.

| File | Size | Notes |
|---|---|---|
| `models/arch.glb` | 3.8 x 4.1 x 1 m | Opening 2 x 3 m. Turned by -20 degrees about Y. At +20 the left pillar stays black |
| `models/gate.glb` | 1.9 x 2.9 x 0.2 m | Stands in the arch and turns with it. Opens by sinking 3 m into the ground, behind the ground picture |
| `models/well.glb` | 2 x 2.5 x 2 m | Turned by -30 degrees about Y |

Every block has cut edges. They light up one after the other as the lantern walks past, and that is the moment the
whole scene is made for.

## Light and camera

* Ambient light in 2D `#74769E`, on models `#595E82`. Both are cold, and dark enough for the lantern to matter.
* The lantern is one point light, `#FFCE8F`. It sits on the flame, 0.44 m in front of the fox's middle and 0.4 m above
  its paws, and **1.1 m towards the camera**. Without that it lights no front of anything. Its energy is 2.8 and it
  reaches 8 m, chosen beside three fall-offs drawn by the engine.
* What to look for: the fox keeps its orange and doesn't turn yellow, the grass under it is the brightest green in the
  picture (about `#9CBF80`, `#7A996D` at 1.6 m and `#4E6756` at 4 m), and the arch is dark at 8 m and warm at 2.
* The scene looks the same standing still and running: the energy saved in the light equals the script's brightness.
* The view is 9 m high. The ground line lies 2.6 m below its middle.
* It ends where the level ends, but never lets the fox further than 4 m from its middle, or the fox would run out of a
  window that is hardly wider than high. The invisible walls stand 10.5 m left and 26.5 m right of the origin, so that a
  view 32 m wide (32:9) still shows neither end of the ground.
* In the editor one can look further than the game's camera does. The ground lies from 22 m left of the origin to 38 m
  right of it, and sky and hills reach 2 m further at the left: whatever is chosen in the level stands before both.

`make.py` draws all of it again, `ground`, `sky` and `hills` in the size they had before they were carried on: `ground`
went on downwards, `sky` upwards, and `hills` by a quarter at each end, so that no window shows where the level ends.
`carry_on.py` then took `sky` and `hills` on, at least to both ends of the ground, without touching what was there. The colours to
look for come from a stand-in for the engine.
