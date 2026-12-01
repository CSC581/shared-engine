# Garden Defense

Garden Defense is a single-player Space Invaders game on our team engine.
Rows of pests march toward a vegetable garden, and you spray them with a
watering can before they reach the fence.

## How to play

- Pick a level on the start screen. The start screen also explains the rules.

  | Level | Pests | Seeds | Lives | Drops in the air |
  | --- | --- | --- | --- | --- |
  | Easy | Slow, speed up a little | Few and slow | 5 | 5 |
  | Normal | Steady | Some | 3 | 4 |
  | Hard | Fast, speed up a lot | Many and fast | 3 | 3 |

  Win and the start screen offers the next level up.
- The pests march sideways, step down at each edge and speed up as their
  numbers drop. If one reaches the fence, the game is over.
- Hold Space to keep spraying water drops. Beetles (top row) are worth 40
  points, caterpillars 30, and aphids 20 and 10.
- The lowest pest in each column drops orange seeds. A seed that hits the can
  costs a life: the screen edges flash red and "OUCH" appears. The can comes
  back after a second and blinks while it is protected.
- Press Left and Right together to open an umbrella over the can. For 2
  seconds its canopy stops any seed that falls on it ("BLOCKED!"); it does not
  stop the pests. It then recharges (1.5 s on Easy, 3 s on Normal, 5 s on
  Hard); the bar under the can fills and turns green when it is ready. The
  game says so if you try too early, or if Left and Right were pressed too far
  apart.
- A ladybug crosses the top of the screen every 20 to 30 seconds. Spraying
  it is worth 150 points.
- Clear the first wave and a second one arrives, starting lower and marching
  faster. Clear both to save the garden.

## Build and run

From the repository root:

```bash
cmake -S . -B build
cmake --build build --target garden-defense garden-defense-tests -j 4
./build/garden-defense
./build/garden-defense-tests
```

`--seed N` repeats the same seed drops and ladybug timings.

## Controls

| Key | Action |
| --- | --- |
| `Left` / `Right` or `A` / `D` | Move the can |
| `Up` / `Down`, then `Space` | Choose a level on the start screen |
| `Space` (hold) | Keep spraying water drops |
| `Left` + `Right` (or `A` + `D`), pressed together | Open the umbrella |
| `P` | Pause or resume |
| `F3` | Show or hide the pool counter |
| `R` | Back to the start screen after a win or a loss |
| `F1` | Switch between proportional and constant window scaling |
| `Esc` | Quit |

## Milestone 5 requirements

| Requirement | Where it is met |
| --- | --- |
| Section 1: memory pool | Every object in a match comes from one pooled `World` of 160 slots (`World world_{objectCapacity}` in `GardenDefenseMatch.hpp`). Gameplay objects always fit; splats and petals use `tryCreate()` and are skipped near the limit. `F3` shows the pool's use and the skipped count |
| Section 2: input chord | `Left` + `Right` (and `A` + `D`) are registered with `engine.registerChord`. Alone, each key moves the can; together they would cancel out, so the chord opens the umbrella instead. The chord is registered with a 300 ms window, so the engine only reports it when both keys go down within 0.3 s of each other and turning around does not open it |
| Section 3: a second game that is not a platformer | One level of Space Invaders with a second wave and three difficulty levels: rows of pests that move across and down, and a can that moves and fires |

## Engine features used

- `World`, `GameObject` and components: `Transform`, `Motion`, `Gravity`
  (splats and petals), `PathMover` (the ladybug), `Collider` and `Renderable`.
- Collision, death and spawn events: the World raises `CollisionEvent`s, which
  become `DeathEvent`s and `SpawnEvent`s. Respawns and the next wave are
  `SpawnEvent`s raised with a delay on game time, so they wait while the game
  is paused.
- Input events and chords, the game timeline for pause, and `renderWorld()`.

The lifetime component for cosmetic objects, the pool reserve check, frame
pacing, the drawing helpers and the `F3` pool counter come from `../common/`,
which both Milestone 5 games share.

The gameplay is in `GardenDefense::Match`, which has no SDL code, so the tests
run without a window.
