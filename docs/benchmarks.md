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

On 23 December 2026 everything ran once more at a load of 11 to 20. Where a row gives a third figure or names that
day, it is from this run. Nothing had become slower.

| Promise | Program | Measured | Best round | Verdict |
|---|---|---|---|---|
| 50,000 entities: writes 0.5 ms a tick | `move50k` | 0.40, 0.22 and 0.25 ms; 16 cycles each | 0.21 ms | keeps |
| 50,000 entities: world matrices 0.5 ms a tick | `move50k` | 0.35, 0.19 and 0.22 ms; 14 cycles each | 0.19 ms | keeps |
| 50,000 entities: blending 0.5 ms a frame | `move50k` | 0.36, 0.19 and 0.22 ms; 14 cycles each | 0.19 ms | keeps |
| 10,000 units: the world's share under 0.3 ms a tick | `move50k` | 0.19, 0.09 and 0.11 ms; 31 cycles each | 0.09 ms | keeps |
| Instantiate a prefab of 100 entities under 20 µs | `spawn` | 19.0, 7.2 and 12.6 µs | 6.8 µs | keeps |
| 10,000 scripted objects, one tick in 2 ms | `script10k` | 1.66 and, on the 23rd, 0.66 ms | 0.64 ms | keeps |
| Interface of 2,000 boxes in 1 ms | `ui_boxes` | 0.92 to 1.6 ms at a load of 38 to 46; 0.50 ms on the 23rd | 0.47 ms | keeps |
| A saved script runs within 100 ms | `reload` | 50 ms, the first one after opening the project 51 ms | 49 ms | keeps |
| 50,000 lit sprites, 60 pictures a second | `sprites` | Metal 6.3 to 10.2 ms, OpenGL 5.5 to 10.2 ms | 5.4 ms | keeps |
| 3D at 1920 × 1080, 60 pictures a second | `meshes` | Metal 3.9 and, with 4 samples, 6.8 ms; OpenGL 4.0 and 8.0 ms | 3.8 ms | keeps |
| Empty game 15 MB on disk | `empty_game` | 7.18 MB | | keeps |
| Empty game 80 MB of memory | `empty_game` | 61 MB (hidden window, nothing moves) | | keeps |
| Empty game 5 MB compressed on the web | | not measured | | |

With no promise, so only for comparison:

| What | Measured |
|---|---|
| Settling the last tick's movement, 50,000 entities (on top of the writes) | 0.09 and 0.05 ms; 4 cycles each |
| Instantiate 100 bare entities (transforms only) | 6.9 and 2.8 µs |
| Despawn 100 entities with sprites, then the tick that frees them | 7.6 and 3.0 µs, then 3.0 and 1.1 µs |
| The same empty game with one sprite always moving: memory | 92 MB |
| First frame with a 3D object, 1920 × 1080, 4 samples (`meshes`) | Metal 8.8 ms, OpenGL 9.5 ms; the frame before 0.5 and 0.7 ms, the fifth 1.2 and 2.7 ms |
| Empty game: start to first picture drawn | 0.8 and 1.8 s; 0.37 s on the 23rd |
| The same on the first launch of a new export | 6.3 and 3.3 s |
| Copying a finished 1920 × 1080 picture to the window, showing included (`window`) | 0.30 ms on Metal, 0.55 ms on OpenGL, at a load of 25 |
| Empty game: processor time while nothing changes | 2.4 % and 2.2 % of one core, about 92 wake-ups a second |

3D at 3840 × 2160 with 4 samples takes 10.4 ms on Metal, which macOS uses, but 18 to 28 ms on OpenGL, so there it
misses 60 pictures a second.

The editor has no promised speed. With 5,000 pictures in a scene and all of them chosen, what the screen asks in
every update takes 4.3 ms at a load of 12 (`crowd`). It took 88 ms until the 23rd, because each question worked out
the lasting ID of each thing again, and moving the pointer stuttered. In a development build an update is 7 ms while
the pointer moves, choosing everything takes 0.07 s, and dragging all 5,000 still takes about 50 ms a picture: each
new position is written into the scene's text and read back.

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

**This holds for entities that only change place.** One that turns still costs about 75 cycles for its matrix and 67
for blending, as before, because its sines, cosines and square roots are calculated anew. For 50,000 at 3.6 GHz that
comes to 1.0 and 0.9 ms, twice the 0.5 of the promise. A slow core needs 25 to 27 cycles for each pass of an entity
that only moves.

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
