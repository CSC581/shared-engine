# Pirate Cannons

Pirate Cannons is a turn-based artillery game on our team engine, in the
style of Gorillas. Two pirate ships take turns firing cannonballs over a rocky
island. Every shot that hits the rocks blasts a hole in them, and one hit
sinks a ship.

## How to play

- On the start screen, pick 1 player against the computer (Easy, Normal or
  Hard) or 2 players taking turns on one keyboard. Against the computer, a
  win offers the next level up.
- On your turn, set the cannon's angle and power, then fire. The wind changes
  every turn and pushes the cannonball sideways. The arrows at the top right
  show its direction and strength.
- The rocks between the ships are made of blocks. A cannonball that hits them
  blows out the blocks around it, so you can blast a way through. Every round
  has a new set of rocks.
- A cannonball that lands on a ship, or blows up right beside one, sinks it.
  That is a point to the other side, even if you sank yourself. The first to
  3 points wins the match. Rounds take turns on who fires first.
- While a cannonball is coming at you, steer your ship out of its way with
  `A` and `D`. The sail meter limits how far you can go each turn.
- Gulls fly over the rocks and can get in the way. A gull that is hit flies
  off until the next round.
- Against the computer: it misses by a margin that shrinks after each of its
  misses, so it gets closer the longer a round lasts. On harder levels it
  starts closer, the wind is stronger and you have less room to dodge.
- Twice per match, each side can fire a chain shot: a cannonball that splits
  into three as it starts to come down.

## Build and run

From the repository root:

```bash
cmake -S . -B build
cmake --build build --target pirate-cannons pirate-cannons-tests -j 4
./build/pirate-cannons
./build/pirate-cannons-tests
```

`--seed N` repeats the same rocks, wind and computer aim.

## Controls

| Key | Action |
| --- | --- |
| `Up` / `Down`, then `Space` | Choose 1 or 2 players on the start screen |
| `Up` / `Down` | Raise or lower the cannon |
| `Left` / `Right` | Less or more power |
| `Space` | Fire |
| `Left` + `Right` + `Space`, pressed together | Fire a chain shot (twice per match) |
| `A` / `D` | Steer your ship while a cannonball is coming at you |
| `P` | Pause or resume |
| `F3` | Show or hide the pool counter |
| `R` | Back to the start screen after the match |
| `F1` | Switch between proportional and constant window scaling |
| `Esc` | Quit |

With two players, whoever's turn it is aims and fires with the arrows and
`Space`, and the other player dodges with `A` and `D`.

## Milestone 5 requirements

| Requirement | Where it is met |
| --- | --- |
| Section 1: memory pool | Every object in a match comes from one pooled `World` of 256 slots (`World world_{objectCapacity}` in `PirateCannonsMatch.hpp`), including one object per rock block. Gameplay objects always fit; splinters, splashes and rock chips use `tryCreate()` and are skipped near the limit. `F3` shows the pool's use and the skipped count |
| Section 2: input chord | `Left` + `Right` + `Space` is registered with `engine.registerChord`. Alone, `Left` and `Right` change the power and `Space` fires; pressed together they fire the chain shot. The chord is registered with a 200 ms window, so the engine only reports it when all three keys go down within 0.2 s of each other |
| Section 4: another game that is not a platformer | Gorillas-style artillery: turn-based angle and power with wind, terrain that shots blast apart, one hit to sink a ship and first to 3 points, for 1 player against the computer or 2 players |

## Engine features used

- `World`, `GameObject` and components: `Transform`, `Motion` and `Gravity`
  for the cannonballs, a `Behavior` that applies the wind, `Motion` to steer
  the ships, `PathMover` for the gulls (two straight paths and two circles),
  `Collider` and `Renderable`.
- Collision, death and spawn events: a cannonball's `CollisionEvent` blasts
  the rocks and can sink a ship, a sunk ship raises a `DeathEvent`, and the
  next round is a `SpawnEvent` raised with a delay on game time, so it waits
  while the game is paused.
- Input events and chords, the game timeline for pause, and `renderWorld()`.

The lifetime component for cosmetic objects, the pool reserve checks, frame
pacing, the drawing helpers and the `F3` pool counter come from `../common/`,
which both Milestone 5 games share.

The gameplay, the rock terrain and the computer's aim are in
`PirateCannons::Match` and `PirateCannonsRules`, which have no SDL code, so
the tests run without a window.
