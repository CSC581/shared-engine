# Shared Engine, Milestone 5: Memory Management, Input Chords and New Games

**Team:** Harsha Vardhan Puvvadi, Seojin Kim, Vanaja Agarwal · **CSC 581**  
**Github Link:** https://github.com/CSC581/shared-engine/tree/milestone-5

This is our C++17 game engine. It uses SDL3 for the window, input and drawing, and ZeroMQ for networking. Each game keeps its own rules, and any networking goes through the engine. There are tests for each module. This README only covers Milestone 5. Events and replay were done in Milestone 4 and are described in the [Milestone 4 README](https://github.com/CSC581/shared-engine/tree/milestone-4); the object model, networking and network formats were done in Milestone 3 and are described in the [Milestone 3 README](https://github.com/CSC581/shared-engine/tree/milestone-3).

```bash
git submodule update --init --recursive
cmake -S . -B build && cmake --build build -j 4 -- -k   # -k: keep going past the unported golf game
ctest --test-dir build --output-on-failure -E 'multiplayer-tests'
```

## What each part asked for and how we did it

| Part | Milestone Requirements                                                                                                                                                                                                 | What we built                                                                                                                                                                                                                                                                                                                                                                                                                                 |
| ---- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 1    | A custom memory allocator in the engine: a pool allocator for some type of object, where the game designer chooses the object type and how many objects it holds, with that memory reserved up front. New games use it | `PoolAllocator<T>` reserves room for a chosen number of objects of any type when it is created, builds an object in a free slot when asked and takes the slot back when the object is destroyed. `World(capacity)` keeps its `GameObject`s in such a pool, while `World()` keeps the ordinary heap, so the Milestone 3 and 4 games did not change. A full pool never falls back to the heap: `tryCreate()` returns null and `create()` throws |
| 2    | Input chords or key sequences, built on the input events, raising an event that does something different from the keys alone. Every key in the chord must already do something on its own                              | The engine's chord events from Milestone 4 gained an optional press window: `registerChord(name, keys, windowMs)` only reports the chord when all its keys went down within that many real milliseconds of each other, so holding one key and pressing another later is not the chord. Each game adds chords made of keys it already uses                                                                                                     |
| 3, 4 | Two more games on the engine that are not 2D platformers, playable, with a diff against our first game                                                                                                                 | Each of us built two games, each keeping its objects in a pooled `World`: Frostbrew Duel and Neon Siege (Harsha), Ladybug Dodge and Endless Stairs (Seojin), and Garden Defense and Pirate Cannons (Vanaja). Each game's README lists its controls and how it uses the engine; each write-up has the diff                                                                                                                                     |

### How to see each part

The commands assume the build step above has been run.

| Part | Harsha: Frostbrew Duel, Neon Siege                                                                                                                   | Seojin: Ladybug Dodge, Endless Stairs                                                                                                                     | Vanaja: Garden Defense, Pirate Cannons                                                                                                                                                                                 |
| ---- | ---------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 1    | Neon Siege's HUD shows `OBJECTS n / 237`; Frostbrew Duel keeps penguins, flasks and effects in `World(128)`                                          | Each HUD shows `pool n / 64` (Ladybug Dodge) and `pool n / 30` (Endless Stairs)                                                                           | `F3` in either game shows the pool (160 and 256 slots) and how many effects were skipped near the limit                                                                                                                |
| 2    | Neon Siege: `A` + `D` or `Left` + `Right`, pressed within 100 ms, raise a shield. Frostbrew Duel: holding `Up` + `Down` shows the start of the throw | Ladybug Dodge: `W` + `D`, `W` + `A`, `S` + `D` and `S` + `A` move diagonally. Endless Stairs: `A` + `Space` and `D` + `Space` turn and climb in one press | Garden Defense: `Left` + `Right` pressed together open an umbrella against seeds. Pirate Cannons: `Left` + `Right` + `Space` fire a chain shot that splits in three                                                    |
| 3, 4 | `./build/frostbrew-duel`, a two-player potion artillery duel on a snowfield that craters; `./build/neon-siege`, a wave shooter with a boss           | `./build/ladybug-dodge`, dodge the enemies and fire beams with a power-up; `./build/endless-stairs`, an endless stair climb                               | `./build/garden-defense`, Space Invaders with pests marching on a garden; `./build/pirate-cannons`, Gorillas-style artillery between pirate ships over rocks that blast apart, against the computer or a second player |

The engine's own demos also show each part: `./build/memory-demo` for 1, where Space spawns 20 objects, F fills the 200-slot pool and R clears it; and `./build/events-demo` for 2, where Shift + J raises a chord event.

## Files for this milestone

```text
1 Memory management
├── include/PoolAllocator.hpp               src/PoolAllocator.cpp   the typed pool and its shared storage
├── include/World.hpp                       src/World.cpp           World(capacity), tryCreate(), the pool-aware deleter
├── sandbox/MemoryDemo.cpp                                          memory-demo
├── tests/PoolAllocatorTests.cpp                                    slots, alignment, full pools, bad pointers
├── tests/WorldMemoryTests.cpp                                      pooled worlds, reuse, deferred destruction
└── tests/MemoryIntegrationTests.cpp                                rendering, replay and networking on a pooled world
2 Input chords
├── include/Input.hpp                       src/Input.cpp           press times and the chord window
├── include/Engine.hpp                      src/Engine.cpp          registerChord(name, keys, windowMs)
└── tests/EventIntegrationTests.cpp                                 chords inside and outside the window
3, 4 Games
├── individual-games/harsha/frostbrew-duel/, neon-siege/
├── individual-games/skim253/ladybug-dodge/, endless-stairs/
└── individual-games/vanaja/garden-defense/, pirate-cannons/, common/
```

## API reference

### Pool allocation (`PoolAllocator.hpp`, `World.hpp`)

| Function                       | Meaning                                                                                                                                                                                                          |
| ------------------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `World world(capacity)`        | A world with exactly `capacity` `GameObject` slots, reserved now. `World()` keeps using the heap                                                                                                                 |
| `world.tryCreate(tag)`         | An inactive object in a free slot, or null when the pool is full                                                                                                                                                 |
| `world.create(tag)`            | The same, returned by reference; throws `std::bad_alloc` when the pool is full                                                                                                                                   |
| `world.destroy(id)`            | Queues the object for removal. It keeps its slot until `flushDestroyed()`                                                                                                                                        |
| `world.flushDestroyed()`       | Destroys the queued objects and their components and frees their slots. `world.update()` calls it at the end of every frame                                                                                      |
| `world.objectCapacity()`       | The number of slots, or 0 for a heap world                                                                                                                                                                       |
| `world.objects().size()`       | The slots in use, counting inactive objects and objects waiting to be removed                                                                                                                                    |
| `PoolAllocator<T> pool(count)` | A pool for any type `T`, on its own. `pool.create(args...)` builds a `T` in a free slot, or returns null when full; `pool.destroy(pointer)` destroys it and frees the slot; `size()` and `capacity()` count them |

```cpp
World world(256); // exactly 256 GameObject slots
if (GameObject* bullet = world.tryCreate("bullet")) {
    bullet->add<Transform>(100.0F, 100.0F, 8.0F, 8.0F);
    bullet->add<Motion>(200.0F, 0.0F);
    bullet->setActive(true);
}
```

| Rule           | Behavior                                                                                                                                |
| -------------- | --------------------------------------------------------------------------------------------------------------------------------------- |
| Pool full      | No heap fallback and no growth. A game decides what to skip                                                                             |
| Capacity       | Must be positive; one too large to address throws `std::length_error`                                                                   |
| Bad pointers   | `PoolAllocator::destroy()` rejects null, foreign, misaligned and already-freed pointers with `std::invalid_argument`                    |
| Threads        | Creating and destroying belong to the thread that owns the pool. `World::destroy()` is still safe from any thread, since it only queues |
| What is pooled | The `GameObject`s themselves. Their components, tags and containers still use the heap                                                  |

Only the part of the pool that depends on the type is in the header; the storage it shares lives in `src/PoolAllocator.cpp`, in the `engine-memory` library, which `engine` and `engine-geometry` link for you.

**Reference:** Course Memory lecture (pool allocation, alignment).

### Chords (`Engine.hpp`, `Input.hpp`)

| Function                                         | Meaning                                                                                                                                                                                                                                        |
| ------------------------------------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `engine.registerChord(name, keys, windowMs = 0)` | Raises an `InputEvent` with `kind = "chord"`, `name` and `state = "pressed"` when every key is held, and `"released"` when one is let go. With `windowMs` above 0, the keys must also go down within that many real milliseconds of each other |

A chord is reported after the key events of the same frame, so a handler for the chord can already see which keys were pressed. A game listens for chords the same way as for keys, through `Events::Input`. Two chords that share a key need different names, because each one reports its own press and release.

## Design decisions

- **Pooling is chosen per world.** `World(capacity)` uses a pool and `World()` the heap, so every earlier game kept working unchanged and each new game picks its own size.
- **The pool holds game objects, not components.** Game objects are what games create and destroy most often, and the object model did not have to change. Components still use the heap.
- **A full pool says so instead of growing.** `tryCreate()` returns null, so the game chooses what to drop. Each of our games sizes its pool for its busiest moment and skips a spawn that does not fit; the games with effects, such as splats and particles, keep room for gameplay objects and skip the effects first.
- **Slots come back at the end of the frame.** Destroying stays deferred, as in Milestone 3, so a reference stays valid for the rest of the frame, and objects waiting to be removed still count against the pool.
- **The pool's storage code is shared by every type.** Only creating and destroying the object itself depend on its type, so only that part is a template in the header.
- **The chord window is optional and in real time.** A window of 0 keeps the Milestone 4 behavior, so earlier chords did not change. Timing in real milliseconds means pausing or slowing the game does not change how quickly keys must be pressed together.
- **A chord pressed too slowly is not reported at all,** neither its press nor its release, so every release a game sees follows a press.

**Known limitations:** a pool cannot grow, so its size must be chosen for the busiest moment. The pool cannot tell an old pointer from a new object after a slot is reused. Components, tags and containers still allocate on the heap, so frames are not allocation-free. Chords are keys held together; key sequences are not supported. The collision pass still compares every pair of colliders, so a game with many pooled objects, such as Pirate Cannons' rock blocks, pays for each of them every frame. The golf game is still on the Milestone 2 object model and does not build, so the build uses `-k`.

<div style="page-break-before: always"></div>

## Appendix: how the pieces fit

**A. A game object's slot in a pooled world (1).** `World(N)` reserves all N slots at once. `create()` or `tryCreate()` builds a game object in a free slot; when none is free, `tryCreate()` returns null and `create()` throws. `destroy()` only queues the object, which keeps its slot until `flushDestroyed()` at the end of the frame destroys it and frees the slot for the next object.

![Pool slot flow](docs/pool-flow.svg)

<sub> **Disclaimer:** The team designed and wrote code, but also used LLMs such as Claude Sonnet 5.5 and ChatGPT 5.6 Terra to help restructure the code and refactor the components when in need.</sub>
