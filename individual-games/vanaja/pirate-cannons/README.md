# Pirate Cannons

Pirate Cannons is a Gorillas-style game on our team engine. Your ship and a
computer-controlled ship take turns firing cannonballs at each other across a
sea, over a rocky island.

## How to play

- Pick an opponent on the start screen:

  | Level | The computer | Wind | Room to dodge | Kraken |
  | --- | --- | --- | --- | --- |
  | Easy | Aims widely and stays shaky | Calm | Most | No |
  | Normal | Gets close after a few misses | Tricky | Some | Yes |
  | Hard | Barely misses after a few shots | Strong | Least | Yes |

  Win a match and the start screen offers the next level up.
- On your turn, set the cannon's angle and power, pick your ammo, then fire.
  The wind changes every turn and pushes the cannonball sideways. The arrows
  at the top right show its direction and strength.
- Ammo:
  - **Round:** a normal shot.
  - **Heavy:** does 2 damage but falls faster, 2 per round.
  - **Skipper:** bounces once off the water, so it can reach further.
- When the computer fires, steer your ship with `A` and `D` while its ball is
  in the air. It aimed at where you were, so moving can dodge the shot. The
  sail meter limits how far you can go each turn.
- The island, a flock of gulls and, on Normal and Hard, two kraken tentacles
  rising and sinking beside the island are in the way. A gull that is hit
  flies off until the next round.
- Three damage sinks a ship. Sink the other ship to win the round; the first
  to win 2 rounds wins the match. Rounds take turns on who fires first.
- The computer misses by a margin that shrinks after each of its misses, so it
  gets closer the longer a round lasts.
- Twice per match you can fire a chain shot, a cannonball that splits into
  three as it starts to come down.

## Build and run

From the repository root:

```bash
cmake -S . -B build
cmake --build build --target pirate-cannons pirate-cannons-tests -j 4
./build/pirate-cannons
./build/pirate-cannons-tests
```

`--seed N` repeats the same wind and computer aim.

## Controls

| Key | Action |
| --- | --- |
| `Up` / `Down`, then `Space` | Choose a level on the start screen |
| `Up` / `Down` | Raise or lower the cannon |
| `Left` / `Right` | Less or more power |
| `1` / `2` / `3` | Round, heavy or skipper ammo |
| `Space` | Fire |
| `A` / `D` | Steer your ship while the computer's ball is in the air |
| `Left` + `Right` + `Space`, pressed together | Fire a chain shot (twice per match) |
| `P` | Pause or resume |
| `F3` | Show or hide the pool counter |
| `R` | Back to the start screen after the match |
| `F1` | Switch between proportional and constant window scaling |
| `Esc` | Quit |

## Milestone 5 requirements

| Requirement | Where it is met |
| --- | --- |
| Section 1: memory pool | Every object in a match comes from one pooled `World` of 96 slots (`World world_{objectCapacity}` in `PirateCannonsMatch.hpp`). Ships, the island, gulls and cannonballs always fit; splinters, splashes and feathers use `tryCreate()` and are skipped near the limit. `F3` shows the pool's use and the skipped count |
| Section 2: input chord | `Left` + `Right` + `Space` is registered with `engine.registerChord`. Alone, `Left` and `Right` change the power and `Space` fires; pressed together (all within 0.2 s) they fire the chain shot |
| Section 4: another game that is not a platformer | Gorillas: two ships in turn-based artillery, with wind, moving obstacles, three ammo types, dodging and a computer opponent at three levels |

## Engine features used

- `World`, `GameObject` and components: `Transform`, `Motion` and `Gravity`
  for the cannonballs (a heavy ball has a stronger `Gravity`), a `Behavior`
  that applies the wind, `Motion` to steer your ship, `PathMover` for the
  gulls (two straight paths and two circles) and the kraken tentacles,
  `Collider` and `Renderable`.
- Collision, death and spawn events: a cannonball's `CollisionEvent` damages a
  ship, a sunk ship raises a `DeathEvent`, and the next round is a
  `SpawnEvent` raised with a delay on game time, so it waits while the game is
  paused.
- Input events and chords, the game timeline for pause, and `renderWorld()`.

The lifetime component for cosmetic objects, the pool reserve check, frame
pacing, the drawing helpers and the `F3` pool counter come from `../common/`,
which both Milestone 5 games share.

The gameplay and the computer's aim are in `PirateCannons::Match` and
`PirateCannonsRules`, which have no SDL code, so the tests run without a
window.
