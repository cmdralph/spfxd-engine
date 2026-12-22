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
| Interface of 2,000 boxes in 1 ms | `ui_boxes` | 1.4 to 2.0 ms | 0.99 ms | misses in the middle, busy machine |
| Empty game 15 MB on disk | `empty_game` | 7.18 MB | | keeps |
| Empty game 80 MB of memory | `empty_game` | 101 MB (hidden window) | | misses |
| Empty game 5 MB compressed on the web | | not measured | | |

With no promise, so only for comparison:

| What | Measured |
|---|---|
| Settling the last tick's movement, 50,000 entities (on top of the writes) | 1.0 and 1.1 ms; best 0.4 ms |
| Instantiate 100 bare entities (transforms only) | 6.0 and 4.5 µs |
| Despawn 100 entities with sprites, then the tick that frees them | 6.5 and 5.5 µs, then 2.4 and 1.8 µs |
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

**Memory.** Of 101 MB, about 62 MB are 31 blocks of 2 MB that the Metal driver holds. A bare Metal program that only
clears one picture of this size already takes 44 MB, with 15 such blocks. The same game with `--graphics=opengl`
takes 74 MB, within the promise. The engine itself asks Metal for about 10 MB of buffers and 4 MB of textures. The
two changes that would help most:

1. Find what makes the driver hold 16 blocks more than the bare program, up to 32 MB. The first suspects are the
   command buffers in flight and the passes of a frame.
2. Give back the upload buffers (4 MB and 2 MB) once loading is over.

**Processor time when idle** has no promise for games, but it is not nothing: the app takes any entity for movement,
so it draws 60 times a second although no picture differs.
