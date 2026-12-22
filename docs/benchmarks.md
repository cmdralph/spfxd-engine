# Benchmarks

`./dev bench` builds the programs in `bench/` in release and runs them; `./dev bench spawn` runs one. Each says how
busy the machine was, prints the middle of its rounds with the best and worst, and fails above a limit.

## Measured

Machine for every row: MacBook Air, Apple M5 (10 cores), 16 GB, macOS 27.3. Date: 22 December 2026.

**The machine was busy with other builds the whole time, with a load of 26 to 45. All times are upper bounds.** Each
was run twice with `./dev bench`; both middles are given, then the best single round. Sizes and memory do not
depend on the load much.

| Promise | Program | Measured | Best round | Verdict |
|---|---|---|---|---|
| 50,000 entities: writes 0.5 ms a tick | `move50k` | 2.4 and 5.9 ms | 1.1 ms | misses |
| 50,000 entities: world matrices 0.5 ms a tick | `move50k` | 2.1 and 3.3 ms | 1.2 ms | misses |
| 50,000 entities: blending 0.5 ms a frame | `move50k` | 2.2 and 4.9 ms | 1.2 ms | misses |
| 10,000 units: the world's share under 0.3 ms a tick | `move50k` | 0.86 and 0.93 ms | 0.54 ms | misses |
| Instantiate a prefab of 100 entities under 20 µs | `spawn` | 16.2 and 12.6 µs | 11.8 µs | keeps |
| 10,000 scripted objects, one tick in 2 ms | `script10k` | 1.66 ms | 1.59 ms | keeps |
| Interface of 2,000 boxes in 1 ms | `ui_boxes` | 0.92 to 1.6 ms | 0.89 ms | keeps in some runs, busy machine (load 38 to 46) |
| Empty game 15 MB on disk | `empty_game` | 7.18 MB | | keeps |
| Empty game 80 MB of memory | `empty_game` | 61 MB (hidden window, nothing moves) | | keeps |
| Empty game 5 MB compressed on the web | | not measured | | |

With no promise, so only for comparison:

| What | Measured |
|---|---|
| Settling the last tick's movement, 50,000 entities (on top of the writes) | 1.0 and 1.1 ms; best 0.4 ms |
| Instantiate 100 bare entities (transforms only) | 6.0 and 4.5 µs |
| Despawn 100 entities with sprites, then the tick that frees them | 6.5 and 5.5 µs, then 2.4 and 1.8 µs |
| The same empty game with one sprite always moving: memory | 92 MB |
| First frame with a 3D object, 1920 × 1080, 4 samples (`meshes`) | Metal 8.8 ms, OpenGL 9.5 ms; the frame before 0.5 and 0.7 ms, the fifth 1.2 and 2.7 ms |
| Empty game: start to first picture drawn | 0.8 and 1.8 s |
| The same on the first launch of a new export | 6.3 and 3.3 s |
| Copying a finished 1920 × 1080 picture to the window, showing included (`window`) | 0.30 ms on Metal, 0.55 ms on OpenGL, at a load of 25 |
| Empty game: processor time while nothing changes | 2.4 % and 2.2 % of one core, about 92 wake-ups a second |

A development build (`./dev build bench_move50k`, then `build/dev/bin/bench_move50k`) notes who wrote each transform.
It wrote 50,000 in 1.8 ms (best 1.3 ms) at a load of 35 to 43, within the 2 ms of `modules/world.md`. That module's
per-field history and write check are not built, so their 1 ms has nothing to measure.

`empty_game` draws into a 1280 × 720 texture, one pixel per point. A visible window was not measured: its own
buffers add memory, more on a sharp screen. Only macOS is measured at all.

## Why the misses miss

Found with `sample`, `footprint` and a log of the Metal allocations. The fixes named are estimates, not tried.

**Moving entities.** A pass costs 22 to 26 ns an entity even in the best round; the promise allows 10. A tick and
its frame walk every entity's record and pose (about 200 bytes of pose) four times: settling, writing, matrices,
blending. Writing goes mostly into `begin_write`, then finding the entity and checking the value. Matrices and
blending go mostly into building each local matrix (`local_matrix`, `drawn_local`), which normalises a quaternion
every time, and then into multiplying and checking it (`compose`). The two changes that would help most:

1. Run settling, matrices and blending on the job system, split by root. They are the larger part, and the M5 has
   four fast cores. The world has no access to the jobs today, so this changes an interface.
2. Move a whole page at once, as `modules/world.md` already proposes, so that a write does not look up, check and
   sign every entity by itself.

## Memory

The empty game took 101 MB on Metal, of which 62 MB were blocks that Metal's driver holds. The cause was the copying
in every frame: the game streamed the 112 bytes of its two sprites, and while frames copy anything the driver keeps
a second pool. A bare Metal program goes from 46 to 70 MB with one copy of 256 bytes a frame. The number of command
buffers in flight and the order of the passes make no difference. The pool goes away a few seconds after the last
copy.

So a frame that streams the same bytes as the one before now copies nothing, streams start small, and upload memory
goes back once loading is over. That keeps the promise for an empty game, where nothing moves. **A game in which
anything moves still pays for the pool**, about 30 MB on Metal; the table above shows both.

The known next step is to draw straight from the upload memory on Metal, where the graphics card reads the same
memory anyway. An experiment, before the smaller upload buffers, took the game from 99 to 66 MB, and it would hold
with movement too. It needs a public way in SDL to bind an upload buffer as a vertex buffer, which SDL doesn't have.
Asking SDL for one comes before patching it, because a patch costs something at every update.

The targets of the 3D world (116 MB at 1920 × 1080 with 4 samples) exist only while something 3D is in view, and for
60 frames after. The first object pays for making them: its frame still fits into one picture at 60 a second here,
but a game that already needs more than about 8 ms a frame will drop one.

## Processor time when idle

It has no promise for games, but it is not nothing: the app takes any entity for movement,
so it draws 60 times a second although no picture differs.
