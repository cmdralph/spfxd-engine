# Benchmarks

`./dev bench` builds the programs in `bench/` in release and runs them; `./dev bench spawn` runs one. Each says how
busy the machine was, prints the middle of its rounds with the best and worst, and fails above a limit.

## Measured

Machine for every row: MacBook Air, Apple M5 (10 cores), 16 GB, macOS 27.3. Date: 22 December 2026.

**The machine was busy with other builds the whole time, with a load of 26 to 45. All times are upper bounds.** Each
was run twice with `./dev bench`; both middles are given, then the best single round. Sizes and memory do not
depend on the load much. `move50k` and `spawn` ran later, at loads of 30 and 13. `move50k` judges by the cycles of
the rounds that stayed on a fast core, which differ by a few percent from run to run, and turns them into time at
the clock reached: 2.0 GHz in the first run and 3.6 GHz in the second.

| Promise | Program | Measured | Best round | Verdict |
|---|---|---|---|---|
| 50,000 entities: writes 0.5 ms a tick | `move50k` | 0.40 and 0.22 ms; 16 cycles each | 0.21 ms | keeps |
| 50,000 entities: world matrices 0.5 ms a tick | `move50k` | 0.35 and 0.19 ms; 14 cycles each | 0.19 ms | keeps |
| 50,000 entities: blending 0.5 ms a frame | `move50k` | 0.36 and 0.19 ms; 14 cycles each | 0.19 ms | keeps |
| 10,000 units: the world's share under 0.3 ms a tick | `move50k` | 0.19 and 0.09 ms; 31 cycles each | 0.09 ms | keeps |
| Instantiate a prefab of 100 entities under 20 µs | `spawn` | 19.0 and 7.2 µs | 6.8 µs | keeps |
| 10,000 scripted objects, one tick in 2 ms | `script10k` | 1.66 ms | 1.59 ms | keeps |
| Interface of 2,000 boxes in 1 ms | `ui_boxes` | 1.4 to 2.0 ms | 0.99 ms | misses in the middle, busy machine |
| Empty game 15 MB on disk | `empty_game` | 7.18 MB | | keeps |
| Empty game 80 MB of memory | `empty_game` | 101 MB (hidden window) | | misses |
| Empty game 5 MB compressed on the web | | not measured | | |

With no promise, so only for comparison:

| What | Measured |
|---|---|
| Settling the last tick's movement, 50,000 entities (on top of the writes) | 0.09 and 0.05 ms; 4 cycles each |
| Instantiate 100 bare entities (transforms only) | 6.9 and 2.8 µs |
| Despawn 100 entities with sprites, then the tick that frees them | 7.6 and 3.0 µs, then 3.0 and 1.1 µs |
| Empty game: start to first picture drawn | 0.8 and 1.8 s |
| The same on the first launch of a new export | 6.3 and 3.3 s |
| Copying a finished 1920 × 1080 picture to the window, showing included (`window`) | 0.30 ms on Metal, 0.55 ms on OpenGL, at a load of 25 |
| Empty game: processor time while nothing changes | 2.4 % and 2.2 % of one core, about 92 wake-ups a second |

A development build (`./dev build bench_move50k`, then `build/dev/bin/bench_move50k`) notes who wrote each transform.
It wrote 50,000 in 1.0 ms at 1.9 GHz (40 cycles each), within the 2 ms of `modules/world.md`. That module's
per-field history and write check are not built, so their 1 ms has nothing to measure.

`empty_game` draws into a 1280 × 720 texture, one pixel per point. A visible window was not measured: its own
buffers add memory, more on a sharp screen. Only macOS is measured at all.

## What made moving cheap

Before, writes, matrices and blending cost 45 to 46 cycles an entity each and settling 16, on the same fast cores.
Most of it went into work for things that had not changed: normalising a rotation nobody wrote, multiplying
whole matrices, copying poses, and comparing copies on the stack, where the processor waits for each one to be
written. `modules/world.md`, section 21, says what is kept instead. Neither the job system nor a new function was
needed.

This holds for entities that only change place. One that turns still costs about 75 cycles for its matrix and 67 for
blending, as before, because its sines, cosines and square roots are worked out anew: worked out for
50,000 at 3.6 GHz, 1.0 and 0.9 ms. A slow core needs about twice the cycles, 25 to 27 for each pass of an entity that only moves.

## Why the misses miss

Found with `sample`, `footprint` and a log of the Metal allocations. The fixes named are estimates, not tried.

**Memory.** Of 101 MB, about 62 MB are 31 blocks of 2 MB that the Metal driver holds. A bare Metal program that only
clears one picture of this size already takes 44 MB, with 15 such blocks. The same game with `--graphics=opengl`
takes 74 MB, within the promise. The engine itself asks Metal for about 10 MB of buffers and 4 MB of textures. The
two changes that would help most:

1. Find what makes the driver hold 16 blocks more than the bare program, up to 32 MB. The first suspects are the
   command buffers in flight and the passes of a frame.
2. Give back the upload buffers (4 MB and 2 MB) once loading is over.

**Processor time when idle** has no promise for games, but it is not nothing: the app takes any entity for movement,
so it draws 60 times a second although no picture differs.
